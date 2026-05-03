#pragma once

// PDH-based disk and per-process I/O sampler.
// Implementation deferred to Phase 2.

#include <string>
#include <vector>

namespace spindlr {

struct ProcessSample {
    std::wstring name;
    unsigned int pid       = 0;
    double readBytesPerSec  = 0.0;
    double writeBytesPerSec = 0.0;
    double totalBytesPerSec() const { return readBytesPerSec + writeBytesPerSec; }
};

struct DiskSample {
    std::wstring instance;       // e.g. "0 C:" or "_Total"
    double readBytesPerSec  = 0.0;
    double writeBytesPerSec = 0.0;
};

class DiskCounters {
public:
    DiskCounters();
    ~DiskCounters();

    DiskCounters(const DiskCounters&) = delete;
    DiskCounters& operator=(const DiskCounters&) = delete;

    bool Initialize();
    void Sample(); // Collect one sample tick.

    std::vector<ProcessSample> TopProcesses(size_t n) const;
    std::vector<DiskSample>    PerDiskTotals() const;
    double                     SystemTotalBytesPerSec() const;
    const std::vector<double>& History() const; // 60-sample ring buffer (B/s).

private:
    // Phase 2: PDH query handle, counter handles, ring buffer, etc.
};

} // namespace spindlr
