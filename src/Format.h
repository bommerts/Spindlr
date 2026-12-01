#pragma once

// Shared byte-rate formatting helpers.

#include <cmath>
#include <cwchar>
#include <string>

namespace spindlr {

// Format a bytes/sec rate into a caller-provided stack buffer (zero heap allocations).
inline void FormatRateBuf(double bps, wchar_t* buf, size_t count) {
    if (!buf || count == 0) return;
    if (!std::isfinite(bps) || bps <= 0.0) {
        swprintf_s(buf, count, L"0.00 B/s");
        return;
    }

    static constexpr double kKB = 1024.0;
    static constexpr double kMB = kKB * 1024.0;
    static constexpr double kGB = kMB * 1024.0;
    static constexpr double kTB = kGB * 1024.0;

    const wchar_t* unit = L"B/s";
    double v = bps;
    if (v >= kTB)      { v /= kTB; unit = L"TB/s"; }
    else if (v >= kGB) { v /= kGB; unit = L"GB/s"; }
    else if (v >= kMB) { v /= kMB; unit = L"MB/s"; }
    else if (v >= kKB) { v /= kKB; unit = L"KB/s"; }

    if (v >= 100.0)      swprintf_s(buf, count, L"%.0f %s", v, unit);
    else if (v >= 10.0)  swprintf_s(buf, count, L"%.1f %s", v, unit);
    else                 swprintf_s(buf, count, L"%.2f %s", v, unit);
}

inline std::wstring FormatRate(double bps) {
    wchar_t buf[64];
    FormatRateBuf(bps, buf, _countof(buf));
    return buf;
}

} // namespace spindlr
