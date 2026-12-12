#include "DiskCounters.h"

#include <pdhmsg.h>
#include <winternl.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <cwchar>

namespace spindlr {

namespace {

constexpr wchar_t kReadPath[]  = L"\\PhysicalDisk(*)\\Disk Read Bytes/sec";
constexpr wchar_t kWritePath[] = L"\\PhysicalDisk(*)\\Disk Write Bytes/sec";
constexpr size_t kMaxPdhBytes = 4 * 1024 * 1024;
constexpr size_t kMaxProcessBytes = 64 * 1024 * 1024;

// On x64 Windows 10/11 the process extension follows the thread array.
// Only use its disk-specific prefix. The normal process I/O fields also
// include sockets and other devices. Treat unfamiliar layouts as unavailable.
struct DiskTotals {
    uint64_t read, written, reads, writes, flushes;
};

bool CaptureProcesses(std::vector<BYTE>& buffer, ULONG& used) {
    using QueryFn = NTSTATUS (NTAPI*)(SYSTEM_INFORMATION_CLASS, PVOID, ULONG, PULONG);
    static const auto query = std::bit_cast<QueryFn>(
        GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtQuerySystemInformation"));
    if (!query) return false;
    if (buffer.empty()) buffer.resize(1024 * 1024);
    for (int attempt = 0; attempt < 4; ++attempt) {
        const auto status = query(SystemProcessInformation, buffer.data(),
                                  static_cast<ULONG>(buffer.size()), &used);
        if (status == 0) return used > 0 && used <= buffer.size();
        constexpr ULONG kLengthMismatch = 0xC0000004;
        if (static_cast<ULONG>(status) != kLengthMismatch || used <= buffer.size() ||
            used > kMaxProcessBytes) return false;
        buffer.resize((std::min)(kMaxProcessBytes, static_cast<size_t>(used) + 256 * 1024));
    }
    return false;
}

} // namespace

void RateHistory::Add(RateSample sample) {
    if (sample.end <= sample.start) return;
    if (!samples_.empty() && samples_.back().end != sample.start) Clear();
    const auto cutoff = sample.end - kSpan;
    while (!samples_.empty() && (samples_.front().end <= cutoff || samples_.size() >= kCapacity)) {
        samples_.pop_front();
    }
    samples_.push_back(sample);
    samples_.front().start = (std::max)(samples_.front().start, cutoff);
}

DiskCounters::~DiskCounters() {
    CloseQuery();
}

void DiskCounters::CloseQuery() {
    if (query_) PdhCloseQuery(query_);
    query_ = nullptr;
    diskRead_ = diskWrite_ = nullptr;
}

void DiskCounters::Invalidate() {
    disks_.clear();
    history_.Clear();
    previous_.clear();
    processes_.clear();
    processesAvailable_ = false;
}

bool DiskCounters::Initialize() {
    CloseQuery();
    Invalidate();
    failures_ = 0;
    if (PdhOpenQueryW(nullptr, 0, &query_) != ERROR_SUCCESS) return false;
    if (PdhAddEnglishCounterW(query_, kReadPath, 0, &diskRead_) != ERROR_SUCCESS ||
        PdhAddEnglishCounterW(query_, kWritePath, 0, &diskWrite_) != ERROR_SUCCESS ||
        PdhCollectQueryData(query_) != ERROR_SUCCESS) {
        CloseQuery();
        return false;
    }
    lastCollection_ = std::chrono::steady_clock::now();
    ReadProcesses(0.0); // Independent baseline. Process data is optional.
    return true;
}

bool DiskCounters::ReadProcesses(double elapsedSeconds) {
    static_assert(sizeof(void*) == 8, "The process disk layout requires x64");
    ULONG used = 0;
    current_.clear();
    processes_.clear();
    if (!CaptureProcesses(processBuf_, used)) return false;

    bool anyCounters = false;
    for (size_t pos = 0; ; ) {
        const BYTE* record = processBuf_.data() + pos;
        const size_t remaining = used - pos;
        if (remaining < sizeof(SYSTEM_PROCESS_INFORMATION)) return false;
        const auto& p = *reinterpret_cast<const SYSTEM_PROCESS_INFORMATION*>(record);
        const size_t length = p.NextEntryOffset ? p.NextEntryOffset : remaining;
        const size_t offset = sizeof(p) + sizeof(SYSTEM_THREAD_INFORMATION) * p.NumberOfThreads;
        if (length > remaining || length < offset + sizeof(DiskTotals) ||
            p.NextEntryOffset % alignof(SYSTEM_PROCESS_INFORMATION) != 0) return false;

        if (p.UniqueProcessId && p.ImageName.Length) {
            const auto nameOffset = reinterpret_cast<uintptr_t>(p.ImageName.Buffer) -
                                    reinterpret_cast<uintptr_t>(record);
            if (nameOffset < offset + sizeof(DiskTotals) || nameOffset > length ||
                nameOffset % sizeof(wchar_t) || p.ImageName.Length % sizeof(wchar_t) ||
                p.ImageName.Length > length - nameOffset) return false;

            DiskTotals disk{};
            std::memcpy(&disk, record + offset, sizeof(disk));
            if ((disk.read && !disk.reads) || (disk.written && !disk.writes)) return false;
            anyCounters |= disk.read != 0 || disk.written != 0;
            const DWORD pid = HandleToULong(p.UniqueProcessId);
            // Creation time in the x64 process header distinguishes reused PIDs.
            uint64_t created = 0;
            std::memcpy(&created, record + 0x20, sizeof(created));
            current_.push_back({pid, created, disk.read, disk.written});

            const auto old = std::lower_bound(previous_.begin(), previous_.end(), pid,
                [](const ProcessTotals& t, DWORD id) { return t.pid < id; });
            if (elapsedSeconds > 0 && old != previous_.end() && old->pid == pid &&
                old->created == created && disk.read >= old->read && disk.written >= old->written &&
                (disk.read != old->read || disk.written != old->written)) {
                processes_.push_back({
                    std::wstring(p.ImageName.Buffer, p.ImageName.Length / sizeof(wchar_t)), pid,
                    static_cast<double>(disk.read - old->read) / elapsedSeconds,
                    static_cast<double>(disk.written - old->written) / elapsedSeconds
                });
            }
        }
        if (!p.NextEntryOffset) break;
        pos += length;
    }

    if (!anyCounters) return false;
    std::sort(current_.begin(), current_.end(),
              [](const auto& a, const auto& b) { return a.pid < b.pid; });
    std::sort(processes_.begin(), processes_.end(), [](const auto& a, const auto& b) {
        return a.totalBytesPerSec() > b.totalBytesPerSec();
    });
    previous_.swap(current_);
    return true;
}

bool DiskCounters::ReadDisks(PDH_HCOUNTER counter, bool reading, double& total) {
    DWORD count = 0;
    DWORD size = static_cast<DWORD>(pdhBuf_.size());
    auto* items = reinterpret_cast<PDH_FMT_COUNTERVALUE_ITEM_W*>(pdhBuf_.data());
    constexpr DWORD format = PDH_FMT_DOUBLE | PDH_FMT_NOCAP100;
    auto status = PdhGetFormattedCounterArrayW(counter, format, &size, &count, items);
    if (status == PDH_MORE_DATA || status == PDH_INVALID_ARGUMENT) {
        // A short nonempty buffer does not reliably return the required size.
        size = 0;
        if (PdhGetFormattedCounterArrayW(counter, format, &size, &count, nullptr) != PDH_MORE_DATA ||
            !size || size > kMaxPdhBytes) return false;
        pdhBuf_.resize((std::min)(kMaxPdhBytes, static_cast<size_t>(size) + 4096));
        size = static_cast<DWORD>(pdhBuf_.size());
        items = reinterpret_cast<PDH_FMT_COUNTERVALUE_ITEM_W*>(pdhBuf_.data());
        status = PdhGetFormattedCounterArrayW(counter, format, &size, &count, items);
    }
    if (status != ERROR_SUCCESS || count < 2 || count > pdhBuf_.size() / sizeof(*items)) return false;

    bool hasTotal = false;
    for (DWORD i = 0; i < count; ++i) {
        const auto& value = items[i].FmtValue;
        const auto* name = items[i].szName;
        if ((value.CStatus != PDH_CSTATUS_VALID_DATA && value.CStatus != PDH_CSTATUS_NEW_DATA) ||
            !std::isfinite(value.doubleValue) || value.doubleValue < 0 || !name || !*name) return false;

        if (_wcsicmp(name, L"_Total") == 0) {
            if (hasTotal) return false;
            hasTotal = true;
            total += value.doubleValue;
        } else if (reading) {
            disks_.push_back({name, value.doubleValue, -1.0});
        } else {
            auto it = std::find_if(disks_.begin(), disks_.end(),
                [name](const DiskSample& d) { return d.instance == name; });
            if (it == disks_.end() || it->writeBytesPerSec >= 0) return false;
            it->writeBytesPerSec = value.doubleValue;
        }
    }
    return hasTotal && disks_.size() + 1 == count;
}

bool DiskCounters::Sample(int intervalMs) {
    if (!query_) return false;
    const auto start = lastCollection_;
    const bool collected = PdhCollectQueryData(query_) == ERROR_SUCCESS;
    const auto end = std::chrono::steady_clock::now();
    const auto gapLimit = std::chrono::milliseconds(2 * std::clamp(intervalMs, 250, 10000) + 250);
    // A failed collection breaks the baseline. The next successful
    // collection only primes the counters, so no rate spans that gap.
    lastCollection_ = collected ? end : SampleTime{};

    disks_.clear();
    double total = 0;
    if (!collected || start == SampleTime{} || end <= start || end - start > gapLimit ||
        !ReadDisks(diskRead_, true, total) || !ReadDisks(diskWrite_, false, total)) {
        Invalidate();
        if (++failures_ >= 3) Initialize();
        return false;
    }
    failures_ = 0;
    std::sort(disks_.begin(), disks_.end(), [](const DiskSample& a, const DiskSample& b) {
        return a.instance < b.instance;
    });
    history_.Add({start, end, total});
    const bool hadBaseline = !previous_.empty();
    if (!ReadProcesses(std::chrono::duration<double>(end - start).count())) {
        previous_.clear();
        processes_.clear();
    }
    processesAvailable_ = hadBaseline && !previous_.empty();
    return true;
}

} // namespace spindlr
