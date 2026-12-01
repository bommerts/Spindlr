#include "Notifier.h"

#include "Config.h"
#include "DiskCounters.h"
#include "Format.h"
#include "TrayIcon.h"

#include <algorithm>
#include <cwchar>

namespace spindlr {

Notifier::Notifier(DiskCounters& counters, TrayIcon& tray, const Settings& settings)
    : counters_(&counters),
      settings_(settings),
      notifyFn_([&tray](const std::wstring& title, const std::wstring& body) {
          tray.ShowBalloon(title, body);
      }) {}

Notifier::Notifier(const Settings& settings, NotifyFn notifyFn)
    : settings_(settings),
      notifyFn_(std::move(notifyFn)) {}

void Notifier::Reset() {
    window_.clear();
}

void Notifier::Tick() {
    if (!counters_) return;
    static const std::wstring kEmpty;
    const auto& procs = counters_->Processes();
    const std::wstring& offender = procs.empty() ? kEmpty : procs[0].name;
    Evaluate(counters_->SystemTotalBytesPerSec(), offender, std::chrono::steady_clock::now());
}

bool Notifier::Evaluate(double totalBps, const std::wstring& topProcessName,
                        std::chrono::steady_clock::time_point now) {
    if (!settings_.notifyEnabled || settings_.notifyDurationSec <= 0) {
        if (!window_.empty()) window_.clear();
        return false;
    }

    const int intervalMs = std::clamp(settings_.sampleIntervalMs, 250, 10000);
    const size_t targetSamples = std::clamp<size_t>(
        static_cast<size_t>((settings_.notifyDurationSec * 1000 + intervalMs - 1) / intervalMs),
        1, kMaxWindowSamples);

    window_.push_back(totalBps);
    while (window_.size() > targetSamples) {
        window_.pop_front();
    }

    // Need a full window before evaluating.
    if (window_.size() < targetSamples) return false;

    double sum = 0.0;
    for (double v : window_) sum += v;
    const double avg = sum / static_cast<double>(window_.size());

    if (avg < settings_.notifyThresholdBps) return false;

    // Cooldown.
    if (hasNotified_) {
        const auto elapsed =
            std::chrono::duration_cast<std::chrono::seconds>(now - lastNotification_).count();
        if (elapsed < settings_.notifyCooldownSec) return false;
    }

    wchar_t rateBuf[64];
    FormatRateBuf(avg, rateBuf, _countof(rateBuf));

    wchar_t body[256];
    if (!topProcessName.empty()) {
        swprintf_s(body,
                   L"Sustained disk I/O: %ls over %d s\nTop process: %ls",
                   rateBuf, settings_.notifyDurationSec, topProcessName.c_str());
    } else {
        swprintf_s(body,
                   L"Sustained disk I/O: %ls over %d s",
                   rateBuf, settings_.notifyDurationSec);
    }

    if (notifyFn_) {
        notifyFn_(L"Spindlr - High disk activity", body);
    }
    lastNotification_ = now;
    hasNotified_      = true;
    return true;
}

} // namespace spindlr
