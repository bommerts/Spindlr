// Standalone smoke test for spindlr::DiskCounters.
// Builds as a separate console exe via the CMake `spindlr_pdhtest` target.
//
// Samples disk I/O for ~5 seconds and prints the system total plus the top 5
// processes each second. Cross-check against Task Manager's Disk column.

#include "DiskCounters.h"
#include "Format.h"

#include <chrono>
#include <cstdio>
#include <thread>

int wmain() {
    spindlr::DiskCounters c;
    if (!c.Initialize()) {
        std::wprintf(L"Initialize() failed\n");
        return 1;
    }

    for (int tick = 0; tick < 5; ++tick) {
        std::this_thread::sleep_for(std::chrono::seconds(1));
        if (!c.Sample()) {
            std::wprintf(L"tick %d: Sample() failed\n", tick + 1);
            continue;
        }

        std::wprintf(L"\n--- tick %d ---\n", tick + 1);
        std::wprintf(L"system total: %ls\n", spindlr::FormatRate(c.SystemTotalBytesPerSec()).c_str());

        for (const auto& d : c.PerDiskTotals()) {
            std::wprintf(L"  disk %-12ls  R=%-12ls  W=%-12ls\n",
                         d.instance.c_str(),
                         spindlr::FormatRate(d.readBytesPerSec).c_str(),
                         spindlr::FormatRate(d.writeBytesPerSec).c_str());
        }

        const auto top = c.TopProcesses(5);
        if (top.empty()) {
            std::wprintf(L"  (no process I/O this tick)\n");
        } else {
            for (const auto& p : top) {
                std::wprintf(L"  %-32ls pid=%-6u total=%ls\n",
                             p.name.c_str(), p.pid,
                             spindlr::FormatRate(p.totalBytesPerSec()).c_str());
            }
        }
    }
    return 0;
}
