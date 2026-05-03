#include "DiskCounters.h"

namespace spindlr {

DiskCounters::DiskCounters()  = default;
DiskCounters::~DiskCounters() = default;

bool DiskCounters::Initialize() {
    // Phase 2: open PDH query, add wildcard counters for Process V2 and PhysicalDisk.
    return true;
}

void DiskCounters::Sample() {
    // Phase 2: PdhCollectQueryData + PdhGetFormattedCounterArrayW.
}

std::vector<ProcessSample> DiskCounters::TopProcesses(size_t /*n*/) const {
    return {};
}

std::vector<DiskSample> DiskCounters::PerDiskTotals() const {
    return {};
}

double DiskCounters::SystemTotalBytesPerSec() const {
    return 0.0;
}

const std::vector<double>& DiskCounters::History() const {
    static const std::vector<double> empty;
    return empty;
}

} // namespace spindlr
