#include "DiskCounters.h"

#include <pdh.h>
#include <pdhmsg.h>

#include <algorithm>
#include <cmath>
#include <cwchar>
#include <cwctype>
#include <limits>

#pragma comment(lib, "pdh.lib")

namespace spindlr {

namespace {

// English counter paths (safe on all Windows display languages via PdhAddEnglishCounterW).
// The "Process V2" counter set (Windows 10 1709+) formats instance names as
// "processname:pid", letting us extract the PID without an extra counter.
constexpr wchar_t kPathProcReadBytes[]  = L"\\Process V2(*)\\IO Read Bytes/sec";
constexpr wchar_t kPathProcWriteBytes[] = L"\\Process V2(*)\\IO Write Bytes/sec";
constexpr wchar_t kPathDiskReadBytes[]  = L"\\PhysicalDisk(*)\\Disk Read Bytes/sec";
constexpr wchar_t kPathDiskWriteBytes[] = L"\\PhysicalDisk(*)\\Disk Write Bytes/sec";

constexpr size_t kInitialPdhBufBytes = 32 * 1024;
constexpr int    kMaxConsecutiveFailures = 3;

bool IEquals(std::wstring_view a, std::wstring_view b) {
    if (a.size() != b.size()) return false;
    return _wcsnicmp(a.data(), b.data(), a.size()) == 0;
}

} // namespace

std::pair<std::wstring_view, unsigned int> SplitProcessInstance(std::wstring_view instance) {
    const size_t colon = instance.rfind(L':');
    if (colon == std::wstring_view::npos || colon + 1 >= instance.size()) {
        return { instance, 0 };
    }

    uint64_t pid = 0;
    for (size_t i = colon + 1; i < instance.size(); ++i) {
        const wchar_t ch = instance[i];
        if (ch < L'0' || ch > L'9') {
            return { instance, 0 };
        }
        pid = pid * 10 + static_cast<uint64_t>(ch - L'0');
        if (pid > (std::numeric_limits<unsigned int>::max)()) {
            return { instance, 0 };
        }
    }
    return { instance.substr(0, colon), static_cast<unsigned int>(pid) };
}

DiskCounters::DiskCounters() {
    history_.reserve(kHistoryCapacity);
    pdhBuf_.resize(kInitialPdhBufBytes);
    processes_.reserve(32);
    disks_.reserve(8);
    pidIndex_.reserve(32);
}

DiskCounters::~DiskCounters() {
    CloseQuery();
}

void DiskCounters::CloseQuery() {
    if (query_) {
        PdhCloseQuery(query_);
        query_     = nullptr;
        procRead_  = nullptr;
        procWrite_ = nullptr;
        diskRead_  = nullptr;
        diskWrite_ = nullptr;
    }
    initialized_ = false;
}

bool DiskCounters::Initialize() {
    CloseQuery();
    consecutiveFailures_ = 0;

    if (PdhOpenQueryW(nullptr, 0, &query_) != ERROR_SUCCESS) {
        return false;
    }

    auto add = [this](const wchar_t* path, PDH_HCOUNTER& out) -> bool {
        return PdhAddEnglishCounterW(query_, path, 0, &out) == ERROR_SUCCESS;
    };

    if (!add(kPathProcReadBytes,  procRead_)  ||
        !add(kPathProcWriteBytes, procWrite_) ||
        !add(kPathDiskReadBytes,  diskRead_)  ||
        !add(kPathDiskWriteBytes, diskWrite_)) {
        CloseQuery();
        return false;
    }

    // Rate counters need two samples to produce a value. Burn the first.
    if (PdhCollectQueryData(query_) != ERROR_SUCCESS) {
        CloseQuery();
        return false;
    }

    initialized_ = true;
    return true;
}

template <typename Fn>
bool DiskCounters::ForEachCounterValue(PDH_HCOUNTER counter, Fn&& fn) {
    if (!counter) return false;

    if (pdhBuf_.size() < kInitialPdhBufBytes) {
        pdhBuf_.resize(kInitialPdhBufBytes);
    }

    DWORD itemCount = 0;
    PDH_STATUS status = PDH_MORE_DATA;

    // Fast path: reuse persistent buffer so steady-state ticks succeed on call 1.
    // Retry up to 3 times if new processes spawn between sizing and read.
    for (int attempt = 0; attempt < 3; ++attempt) {
        DWORD bufferSize = static_cast<DWORD>(pdhBuf_.size());
        auto* items = reinterpret_cast<PDH_FMT_COUNTERVALUE_ITEM_W*>(pdhBuf_.data());

        status = PdhGetFormattedCounterArrayW(
            counter, PDH_FMT_DOUBLE | PDH_FMT_NOCAP100,
            &bufferSize, &itemCount, items);

        if (status == ERROR_SUCCESS) {
            break;
        }
        if (status == PDH_MORE_DATA && bufferSize > 0) {
            // Add headroom to avoid bouncing on slight process-count growth.
            pdhBuf_.resize(static_cast<size_t>(bufferSize) + 4096);
            continue;
        }
        return false;
    }

    if (status != ERROR_SUCCESS) {
        return false;
    }

    const auto* items = reinterpret_cast<const PDH_FMT_COUNTERVALUE_ITEM_W*>(pdhBuf_.data());
    for (DWORD i = 0; i < itemCount; ++i) {
        const DWORD cstatus = items[i].FmtValue.CStatus;
        if (cstatus != PDH_CSTATUS_VALID_DATA && cstatus != PDH_CSTATUS_NEW_DATA) {
            continue;
        }
        const double v = items[i].FmtValue.doubleValue;
        if (!std::isfinite(v) || v < 0.0) {
            continue; // PDH can momentarily produce negative or non-finite values.
        }
        if (!items[i].szName || items[i].szName[0] == L'\0') {
            continue;
        }
        fn(std::wstring_view(items[i].szName), v);
    }
    return true;
}

bool DiskCounters::Sample() {
    if (!initialized_ || !query_) return false;

    if (PdhCollectQueryData(query_) != ERROR_SUCCESS) {
        if (++consecutiveFailures_ >= kMaxConsecutiveFailures) {
            // Attempt to recover after sleep/resume or PDH counter refresh.
            Initialize();
        }
        return false;
    }
    consecutiveFailures_ = 0;

    // --- Per-process I/O ---
    // Skip zero-rate instances right away: on a typical desktop with 250+
    // processes, >90% have 0 B/s on any given second.
    processes_.clear();
    pidIndex_.clear();

    auto upsertProc = [this](std::wstring_view instance, double val, bool isRead) {
        if (val <= 0.0) return;
        if (IEquals(instance, L"_Total") || IEquals(instance, L"Idle")) return;

        const auto [baseName, pid] = SplitProcessInstance(instance);
        if (baseName.empty() || IEquals(baseName, L"Idle")) return;

        size_t idx = std::wstring_view::npos;
        if (pid != 0) {
            auto it = pidIndex_.find(pid);
            if (it != pidIndex_.end()) {
                idx = it->second;
            }
        } else {
            for (size_t i = 0; i < processes_.size(); ++i) {
                if (processes_[i].pid == 0 && processes_[i].name == baseName) {
                    idx = i;
                    break;
                }
            }
        }

        if (idx == std::wstring_view::npos) {
            idx = processes_.size();
            ProcessSample s;
            s.name.assign(baseName.data(), baseName.size());
            s.pid = pid;
            processes_.push_back(std::move(s));
            if (pid != 0) {
                pidIndex_.emplace(pid, idx);
            }
        }

        if (isRead) processes_[idx].readBytesPerSec  = val;
        else        processes_[idx].writeBytesPerSec = val;
    };

    ForEachCounterValue(procRead_,  [&](std::wstring_view name, double v) { upsertProc(name, v, true); });
    ForEachCounterValue(procWrite_, [&](std::wstring_view name, double v) { upsertProc(name, v, false); });

    std::sort(processes_.begin(), processes_.end(),
              [](const ProcessSample& a, const ProcessSample& b) {
                  return a.totalBytesPerSec() > b.totalBytesPerSec();
              });

    // --- Per-disk I/O + system total ---
    disks_.clear();
    double total = 0.0;

    auto upsertDisk = [this, &total](std::wstring_view instance, double val, bool isRead) {
        if (IEquals(instance, L"_Total")) {
            total += val;
            return;
        }
        DiskSample* found = nullptr;
        for (auto& d : disks_) {
            if (d.instance == instance) {
                found = &d;
                break;
            }
        }
        if (!found) {
            DiskSample d;
            d.instance.assign(instance.data(), instance.size());
            disks_.push_back(std::move(d));
            found = &disks_.back();
        }
        if (isRead) found->readBytesPerSec  = val;
        else        found->writeBytesPerSec = val;
    };

    ForEachCounterValue(diskRead_,  [&](std::wstring_view name, double v) { upsertDisk(name, v, true); });
    ForEachCounterValue(diskWrite_, [&](std::wstring_view name, double v) { upsertDisk(name, v, false); });

    std::sort(disks_.begin(), disks_.end(),
              [](const DiskSample& a, const DiskSample& b) {
                  return a.instance < b.instance;
              });

    systemTotal_ = total;
    ++generation_;

    // --- Bounded 60-sample history ---
    if (history_.size() == kHistoryCapacity) {
        history_.erase(history_.begin());
    }
    history_.push_back(systemTotal_);
    return true;
}

std::vector<ProcessSample> DiskCounters::TopProcesses(size_t n) const {
    if (n >= processes_.size()) return processes_;
    return std::vector<ProcessSample>(processes_.begin(), processes_.begin() + n);
}

} // namespace spindlr
