#include "Notifier.h"

#include "Config.h"
#include "DiskCounters.h"
#include "TrayIcon.h"

#include <algorithm>
#include <cwchar>

namespace spindlr {

Notifier::Notifier(DiskCounters& counters, TrayIcon& tray, const Settings& settings)
    : counters_(counters), tray_(tray), settings_(settings) {}

void Notifier::Tick() {
    if (!settings_.notifyEnabled) return;
    if (settings_.notifyDurationSec <= 0) return;

    const double total = counters_.SystemTotalBytesPerSec();
    window_.push_back(total);
    while (static_cast<int>(window_.size()) > settings_.notifyDurationSec) {
        window_.pop_front();
    }

    // Need a full window before evaluating.
    if (static_cast<int>(window_.size()) < settings_.notifyDurationSec) return;

    double sum = 0.0;
    for (double v : window_) sum += v;
    const double avg = sum / window_.size();

    if (avg < settings_.notifyThresholdBps) return;

    // Cooldown.
    using clock = std::chrono::steady_clock;
    const auto now = clock::now();
    if (lastNotification_.time_since_epoch().count() != 0) {
        const auto elapsed =
            std::chrono::duration_cast<std::chrono::seconds>(now - lastNotification_).count();
        if (elapsed < settings_.notifyCooldownSec) return;
    }

    // Identify the worst offender from the most recent process snapshot.
    std::wstring offender;
    auto top = counters_.TopProcesses(1);
    if (!top.empty()) offender = top[0].name;

    const double avgMB = avg / (1024.0 * 1024.0);
    wchar_t body[256];
    if (!offender.empty()) {
        swprintf_s(body,
                   L"Sustained disk I/O: %.1f MB/s over %d s\nTop process: %ls",
                   avgMB, settings_.notifyDurationSec, offender.c_str());
    } else {
        swprintf_s(body,
                   L"Sustained disk I/O: %.1f MB/s over %d s",
                   avgMB, settings_.notifyDurationSec);
    }

    tray_.ShowBalloon(L"Spindlr — high disk activity", body);
    lastNotification_ = now;
}

} // namespace spindlr
