#include "DiskCounters.h"

#include <pdh.h>
#include <pdhmsg.h>

#include <algorithm>
#include <cwchar>
#include <unordered_map>

#pragma comment(lib, "pdh.lib")

namespace spindlr {

namespace {

// Counter paths. The "Process V2" set was added in Windows 10 1709.
// Instance names there are formatted as "processname:pid", which lets us
// extract the PID without needing a separate "ID Process" counter.
constexpr wchar_t kPathProcReadBytes[]  = L"\\Process V2(*)\\IO Read Bytes/sec";
constexpr wchar_t kPathProcWriteBytes[] = L"\\Process V2(*)\\IO Write Bytes/sec";
constexpr wchar_t kPathDiskReadBytes[]  = L"\\PhysicalDisk(*)\\Disk Read Bytes/sec";
constexpr wchar_t kPathDiskWriteBytes[] = L"\\PhysicalDisk(*)\\Disk Write Bytes/sec";

// Split "processname:pid" -> ("processname", pid).
// Returns (instance, 0) if the instance has no ":pid" suffix.
std::pair<std::wstring, unsigned int> SplitProcessInstance(const std::wstring& instance) {
    const size_t colon = instance.rfind(L':');
    if (colon == std::wstring::npos) return { instance, 0 };

    unsigned int pid = 0;
    const wchar_t* digits = instance.c_str() + colon + 1;
    while (*digits >= L'0' && *digits <= L'9') {
        pid = pid * 10 + static_cast<unsigned int>(*digits - L'0');
        ++digits;
    }
    return { instance.substr(0, colon), pid };
}

bool IEquals(const std::wstring& a, const wchar_t* b) {
    return _wcsicmp(a.c_str(), b) == 0;
}

} // namespace

DiskCounters::DiskCounters() {
    history_.reserve(kHistoryCapacity);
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
        procPid_   = nullptr;
        diskRead_  = nullptr;
        diskWrite_ = nullptr;
    }
    initialized_ = false;
}

bool DiskCounters::Initialize() {
    CloseQuery();

    if (PdhOpenQueryW(nullptr, 0, &query_) != ERROR_SUCCESS) {
        return false;
    }

    auto add = [this](const wchar_t* path, PDH_HCOUNTER& out) -> bool {
        return PdhAddCounterW(query_, path, 0, &out) == ERROR_SUCCESS;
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

bool DiskCounters::ReadCounterArray(
    PDH_HCOUNTER counter,
    std::vector<std::pair<std::wstring, double>>& out) const
{
    out.clear();
    if (!counter) return false;

    DWORD bufferSize = 0;
    DWORD itemCount  = 0;
    PDH_STATUS status = PdhGetFormattedCounterArrayW(
        counter, PDH_FMT_DOUBLE | PDH_FMT_NOCAP100,
        &bufferSize, &itemCount, nullptr);

    if (status != PDH_MORE_DATA) {
        return false;
    }

    std::vector<BYTE> buffer(bufferSize);
    auto* items = reinterpret_cast<PDH_FMT_COUNTERVALUE_ITEM_W*>(buffer.data());

    status = PdhGetFormattedCounterArrayW(
        counter, PDH_FMT_DOUBLE | PDH_FMT_NOCAP100,
        &bufferSize, &itemCount, items);

    if (status != ERROR_SUCCESS) {
        return false;
    }

    out.reserve(itemCount);
    for (DWORD i = 0; i < itemCount; ++i) {
        if (items[i].FmtValue.CStatus != PDH_CSTATUS_VALID_DATA &&
            items[i].FmtValue.CStatus != PDH_CSTATUS_NEW_DATA) {
            continue;
        }
        const double v = items[i].FmtValue.doubleValue;
        if (v < 0.0) continue; // PDH can momentarily produce negatives; skip.
        out.emplace_back(items[i].szName ? items[i].szName : L"", v);
    }
    return true;
}

void DiskCounters::Sample() {
    if (!initialized_ || !query_) return;

    if (PdhCollectQueryData(query_) != ERROR_SUCCESS) {
        return;
    }

    // --- Per-process I/O ---
    std::vector<std::pair<std::wstring, double>> procReads;
    std::vector<std::pair<std::wstring, double>> procWrites;
    ReadCounterArray(procRead_,  procReads);
    ReadCounterArray(procWrite_, procWrites);

    // Combine reads + writes by instance name (processname:pid).
    std::unordered_map<std::wstring, ProcessSample> byInstance;
    byInstance.reserve(procReads.size() + procWrites.size());

    auto upsert = [&](const std::pair<std::wstring, double>& kv, bool isRead) {
        // Skip the synthetic aggregates and the idle process.
        if (kv.first.empty()) return;
        if (IEquals(kv.first, L"_Total"))      return;
        if (IEquals(kv.first, L"Idle"))        return;
        // Process V2 idle instance is sometimes "Idle:0".
        auto split = SplitProcessInstance(kv.first);
        if (IEquals(split.first, L"Idle"))     return;

        auto& s = byInstance[kv.first];
        if (s.name.empty()) {
            s.name = split.first;
            s.pid  = split.second;
        }
        if (isRead) s.readBytesPerSec  = kv.second;
        else        s.writeBytesPerSec = kv.second;
    };

    for (const auto& kv : procReads)  upsert(kv, true);
    for (const auto& kv : procWrites) upsert(kv, false);

    processes_.clear();
    processes_.reserve(byInstance.size());
    for (auto& [_, s] : byInstance) {
        if (s.totalBytesPerSec() > 0.0) {
            processes_.push_back(std::move(s));
        }
    }
    std::sort(processes_.begin(), processes_.end(),
              [](const ProcessSample& a, const ProcessSample& b) {
                  return a.totalBytesPerSec() > b.totalBytesPerSec();
              });

    // --- Per-disk I/O + system total ---
    std::vector<std::pair<std::wstring, double>> diskReads;
    std::vector<std::pair<std::wstring, double>> diskWrites;
    ReadCounterArray(diskRead_,  diskReads);
    ReadCounterArray(diskWrite_, diskWrites);

    std::unordered_map<std::wstring, DiskSample> byDisk;
    byDisk.reserve(diskReads.size() + diskWrites.size());

    double total = 0.0;
    for (const auto& kv : diskReads) {
        if (IEquals(kv.first, L"_Total")) {
            total += kv.second;
            continue;
        }
        auto& d = byDisk[kv.first];
        if (d.instance.empty()) d.instance = kv.first;
        d.readBytesPerSec = kv.second;
    }
    for (const auto& kv : diskWrites) {
        if (IEquals(kv.first, L"_Total")) {
            total += kv.second;
            continue;
        }
        auto& d = byDisk[kv.first];
        if (d.instance.empty()) d.instance = kv.first;
        d.writeBytesPerSec = kv.second;
    }

    disks_.clear();
    disks_.reserve(byDisk.size());
    for (auto& [_, d] : byDisk) disks_.push_back(std::move(d));
    std::sort(disks_.begin(), disks_.end(),
              [](const DiskSample& a, const DiskSample& b) {
                  return a.instance < b.instance;
              });

    systemTotal_ = total;

    // --- Ring buffer ---
    if (history_.size() == kHistoryCapacity) {
        history_.erase(history_.begin());
    }
    history_.push_back(systemTotal_);
}

std::vector<ProcessSample> DiskCounters::TopProcesses(size_t n) const {
    if (n >= processes_.size()) return processes_;
    return std::vector<ProcessSample>(processes_.begin(), processes_.begin() + n);
}

} // namespace spindlr
