// Standalone smoke test for spindlr::DiskCounters.
// Builds as a separate console exe via the CMake `spindlr_pdhtest` target.
//
// Samples disk I/O for ~5 seconds and prints the system total plus the top 5
// processes each second. Cross-check against Task Manager's Disk column.

#include "DiskCounters.h"

#include <chrono>
#include <cstdio>
#include <thread>

static void PrintRate(double bps) {
    const wchar_t* unit = L"B/s";
    double v = bps;
    if (v >= 1024.0 * 1024.0) { v /= 1024.0 * 1024.0; unit = L"MB/s"; }
    else if (v >= 1024.0)     { v /= 1024.0;          unit = L"KB/s"; }
    std::wprintf(L"%7.2f %s", v, unit);
}

int wmain() {
    spindlr::DiskCounters c;
    if (!c.Initialize()) {
        std::wprintf(L"Initialize() failed\n");
        return 1;
    }

    for (int tick = 0; tick < 5; ++tick) {
        std::this_thread::sleep_for(std::chrono::seconds(1));
        c.Sample();

        std::wprintf(L"\n--- tick %d ---\n", tick + 1);
        std::wprintf(L"system total: ");
        PrintRate(c.SystemTotalBytesPerSec());
        std::wprintf(L"\n");

        for (const auto& d : c.PerDiskTotals()) {
            std::wprintf(L"  disk %-12ls  R=", d.instance.c_str());
            PrintRate(d.readBytesPerSec);
            std::wprintf(L"  W=");
            PrintRate(d.writeBytesPerSec);
            std::wprintf(L"\n");
        }

        const auto top = c.TopProcesses(5);
        if (top.empty()) {
            std::wprintf(L"  (no process I/O this tick)\n");
        } else {
            for (const auto& p : top) {
                std::wprintf(L"  %-32ls pid=%-6u total=", p.name.c_str(), p.pid);
                PrintRate(p.totalBytesPerSec());
                std::wprintf(L"\n");
            }
        }
    }
    return 0;
}
