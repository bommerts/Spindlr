#include "Notifier.h"

#include "Config.h"
#include "DiskCounters.h"
#include "Format.h"
#include "TrayIcon.h"

#include <cmath>
#include <cwchar>

namespace spindlr {

Notifier::Notifier(DiskCounters& counters, TrayIcon& tray, const Settings& settings)
    : counters_(&counters),
      settings_(settings),
      notifyFn_([&tray](const std::wstring& title, const std::wstring& body) {
          return tray.ShowBalloon(title, body);
      }) {}

Notifier::Notifier(const Settings& settings, NotifyFn notifyFn)
    : settings_(settings),
      notifyFn_(std::move(notifyFn)) {}

void Notifier::Reset() {
    aboveSince_.reset();
}

void Notifier::Tick() {
    if (!counters_ || !counters_->HasSample()) {
        Reset();
        return;
    }
    static const std::wstring empty;
    const auto& procs = counters_->Processes();
    Evaluate(counters_->History().back(), procs.empty() ? empty : procs.front().name);
}

bool Notifier::Evaluate(const RateSample& sample, const std::wstring& topProcessName) {
    if (!settings_.notifyEnabled || settings_.notifyDurationSec <= 0 ||
        !std::isfinite(sample.rate) || sample.rate <= settings_.notifyThresholdBps ||
        sample.end <= sample.start) {
        Reset();
        return false;
    }
    // Every measured interval must exceed the threshold. Never bridge a gap.
    if (!aboveSince_ || lastEnd_ != sample.start) aboveSince_ = sample.start;
    lastEnd_ = sample.end;
    if (sample.end - *aboveSince_ < std::chrono::seconds(settings_.notifyDurationSec)) return false;
    if (lastNotification_ && sample.end - *lastNotification_ <
        std::chrono::seconds(settings_.notifyCooldownSec)) return false;

    std::wstring body = L"Disk activity has been above " + FormatRate(settings_.notifyThresholdBps) +
        L" for at least " + std::to_wstring(settings_.notifyDurationSec) +
        L" s.\nCurrent rate: " + FormatRate(sample.rate);
    if (!topProcessName.empty()) body += L"\nTop process now: " + topProcessName;
    if (!notifyFn_ || !notifyFn_(L"Spindlr - High disk activity", body)) return false;
    lastNotification_ = sample.end;
    return true;
}

} // namespace spindlr
