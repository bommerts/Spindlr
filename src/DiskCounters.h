#pragma once

// PDH-based disk and per-process I/O sampler.
//
// Uses the "Process V2" counter set (Windows 10 1709+) which uniquely
// identifies processes by PID, avoiding the legacy Process(name) ambiguity
// when multiple processes share a name.
//
// Sampling model:
//   - Initialize() opens a PDH query and adds wildcard counters.
//     The first sample is consumed as the baseline (rate counters need two).
//   - Sample() collects a tick and updates the system-total ring buffer.
//   - TopProcesses(), PerDiskTotals(), SystemTotalBytesPerSec(), and
//     History() expose the most recent snapshot. They are cheap and
//     can be called from the UI thread between Sample() ticks.
//
// All methods are intended to be called from a single thread (the UI thread).

#include <windows.h>
#include <pdh.h>

#include <string>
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

class DiskCounters {
public:
    DiskCounters();
    ~DiskCounters();

    DiskCounters(const DiskCounters&) = delete;
    DiskCounters& operator=(const DiskCounters&) = delete;

    // Open the PDH query, register counters, and consume the baseline sample.
    bool Initialize();

    // Collect one PDH sample and refresh cached snapshots.
    void Sample();

    // Snapshots from the most recent Sample() call.
    std::vector<ProcessSample> TopProcesses(size_t n) const;
    std::vector<DiskSample>    PerDiskTotals() const { return disks_; }
    double                     SystemTotalBytesPerSec() const { return systemTotal_; }

    // 60-sample ring buffer of system-total B/s (oldest -> newest).
    const std::vector<double>& History() const { return history_; }

private:
    void CloseQuery();

    // Pull a wildcard counter into a (instance-name -> value) list.
    bool ReadCounterArray(PDH_HCOUNTER counter,
                          std::vector<std::pair<std::wstring, double>>& out) const;

    PDH_HQUERY   query_     = nullptr;
    PDH_HCOUNTER procRead_  = nullptr;
    PDH_HCOUNTER procWrite_ = nullptr;
    PDH_HCOUNTER procPid_   = nullptr;
    PDH_HCOUNTER diskRead_  = nullptr;
    PDH_HCOUNTER diskWrite_ = nullptr;

    std::vector<ProcessSample> processes_;
    std::vector<DiskSample>    disks_;
    double                     systemTotal_ = 0.0;

    std::vector<double>        history_;
    static constexpr size_t    kHistoryCapacity = 60;

    bool initialized_ = false;
};

} // namespace spindlr
