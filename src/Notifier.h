#pragma once

// Watches DiskCounters for sustained high I/O and fires balloon notifications.

#include "DiskCounters.h"

#include <optional>
#include <functional>
#include <string>

namespace spindlr {

class TrayIcon;
struct Settings;

class Notifier {
public:
    using NotifyFn = std::function<bool(const std::wstring& title, const std::wstring& body)>;

    Notifier(DiskCounters& counters, TrayIcon& tray, const Settings& settings);

    // Injectable overload for unit testing without a live tray or PDH query.
    Notifier(const Settings& settings, NotifyFn notifyFn);

    // Called every slow tick; decides whether to fire a notification.
    void Tick();

    bool Evaluate(const RateSample& sample, const std::wstring& topProcessName);
    void Reset();

private:
    DiskCounters*   counters_ = nullptr;
    const Settings& settings_;
    NotifyFn        notifyFn_;
    std::optional<SampleTime> aboveSince_;
    SampleTime lastEnd_{};
    std::optional<SampleTime> lastNotification_;
};

} // namespace spindlr
