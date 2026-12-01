#pragma once

// PDH-based disk and per-process I/O sampler.
//
// Uses the "Process V2" counter set (Windows 10 1709+) via English counter
// paths (PdhAddEnglishCounterW) so it works on all Windows display languages
// and uniquely identifies processes by PID.
//
// Sampling model:
//   - Initialize() opens a PDH query and adds wildcard counters.
//     The first sample is consumed as the baseline (rate counters need two).
//   - Sample() collects a tick and updates the system-total ring buffer.
//   - Processes(), TopProcesses(), PerDiskTotals(), SystemTotalBytesPerSec(),
//     and History() expose the most recent snapshot.
//
// All methods are intended to be called from a single thread (the UI thread).

#include <windows.h>
#include <pdh.h>

#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace spindlr {

struct ProcessSample {
    std::wstring name;
    unsigned int pid              = 0;
    double       readBytesPerSec  = 0.0;
    double       writeBytesPerSec = 0.0;
    double totalBytesPerSec() const { return readBytesPerSec + writeBytesPerSec; }
};

struct DiskSample {
    std::wstring instance;       // e.g. "0 C:" (excludes "_Total")
    double       readBytesPerSec  = 0.0;
    double       writeBytesPerSec = 0.0;
    double totalBytesPerSec() const { return readBytesPerSec + writeBytesPerSec; }
};

// Split "processname:pid" -> ("processname", pid).
// Returns (instance, 0) if the instance does not end with ":<digits>".
std::pair<std::wstring_view, unsigned int> SplitProcessInstance(std::wstring_view instance);

class DiskCounters {
public:
    static constexpr size_t kHistoryCapacity = 60;

    DiskCounters();
    ~DiskCounters();

    DiskCounters(const DiskCounters&) = delete;
    DiskCounters& operator=(const DiskCounters&) = delete;

    // Open the PDH query, register counters, and consume the baseline sample.
    bool Initialize();

    bool IsInitialized() const { return initialized_; }

    // Collect one PDH sample and refresh cached snapshots. Returns true on success.
    bool Sample();

    // Monotonic counter incremented on every successful Sample().
    uint64_t Generation() const { return generation_; }

    // Snapshots from the most recent Sample() call (zero-copy accessors).
    const std::vector<ProcessSample>& Processes() const     { return processes_; }
    const std::vector<DiskSample>&    PerDiskTotals() const { return disks_; }
    double                            SystemTotalBytesPerSec() const { return systemTotal_; }

    // Copy up to n top processes (convenience for callers that want a subset).
    std::vector<ProcessSample> TopProcesses(size_t n) const;

    // Bounded 60-sample history of system-total B/s (oldest -> newest).
    const std::vector<double>& History() const { return history_; }

private:
    void CloseQuery();

    template <typename Fn>
    bool ForEachCounterValue(PDH_HCOUNTER counter, Fn&& fn);

    PDH_HQUERY   query_     = nullptr;
    PDH_HCOUNTER procRead_  = nullptr;
    PDH_HCOUNTER procWrite_ = nullptr;
    PDH_HCOUNTER diskRead_  = nullptr;
    PDH_HCOUNTER diskWrite_ = nullptr;

    // Reusable scratch memory to avoid per-tick heap churn.
    std::vector<BYTE>                        pdhBuf_;
    std::unordered_map<unsigned int, size_t> pidIndex_;

    std::vector<ProcessSample> processes_;
    std::vector<DiskSample>    disks_;
    double                     systemTotal_ = 0.0;

    std::vector<double>        history_;
    uint64_t                   generation_          = 0;
    int                        consecutiveFailures_ = 0;
    bool                       initialized_         = false;
};

} // namespace spindlr
