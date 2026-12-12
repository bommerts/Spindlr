#pragma once

#include <windows.h>
#include <pdh.h>

#include <chrono>
#include <cstdint>
#include <deque>
#include <string>
#include <vector>

namespace spindlr {

struct ProcessSample {
    std::wstring name;
    unsigned int pid = 0;
    double readBytesPerSec = 0.0;
    double writeBytesPerSec = 0.0;
    double totalBytesPerSec() const { return readBytesPerSec + writeBytesPerSec; }
};

struct DiskSample {
    std::wstring instance;
    double readBytesPerSec = 0.0;
    double writeBytesPerSec = 0.0;
    double totalBytesPerSec() const { return readBytesPerSec + writeBytesPerSec; }
};

using SampleTime = std::chrono::steady_clock::time_point;

struct RateSample {
    SampleTime start;
    SampleTime end;
    double rate;
};

class RateHistory {
public:
    static constexpr auto kSpan = std::chrono::seconds(60);
    // 250 ms minimum interval, plus room for timer jitter.
    static constexpr size_t kCapacity = 256;
    void Add(RateSample sample);
    void Clear() { samples_.clear(); }
    const std::deque<RateSample>& Samples() const { return samples_; }

private:
    std::deque<RateSample> samples_;
};

// All collection and access happens on the UI thread.
class DiskCounters {
public:
    DiskCounters() = default;
    ~DiskCounters();
    DiskCounters(const DiskCounters&) = delete;
    DiskCounters& operator=(const DiskCounters&) = delete;

    bool Initialize();
    bool IsInitialized() const { return query_ != nullptr; }
    bool Sample(int intervalMs = 1000);
    bool HasSample() const { return !History().empty(); }
    bool ProcessesAvailable() const { return processesAvailable_; }

    const std::vector<ProcessSample>& Processes() const { return processes_; }
    const std::vector<DiskSample>& PerDiskTotals() const { return disks_; }
    const std::deque<RateSample>& History() const { return history_.Samples(); }
    double SystemTotalBytesPerSec() const { return HasSample() ? History().back().rate : 0.0; }

private:
    struct ProcessTotals {
        DWORD pid;
        uint64_t created;
        uint64_t read;
        uint64_t written;
    };

    void CloseQuery();
    void Invalidate();
    bool ReadDisks(PDH_HCOUNTER counter, bool reading, double& total);
    bool ReadProcesses(double elapsedSeconds);

    PDH_HQUERY query_ = nullptr;
    PDH_HCOUNTER diskRead_ = nullptr;
    PDH_HCOUNTER diskWrite_ = nullptr;
    std::vector<BYTE> pdhBuf_;
    std::vector<BYTE> processBuf_;
    std::vector<ProcessTotals> previous_;
    std::vector<ProcessTotals> current_;
    std::vector<ProcessSample> processes_;
    std::vector<DiskSample> disks_;
    RateHistory history_;
    SampleTime lastCollection_{};
    int failures_ = 0;
    bool processesAvailable_ = false;
};

} // namespace spindlr
