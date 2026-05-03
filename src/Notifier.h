#pragma once

// Watches DiskCounters for sustained high I/O and fires balloon notifications.
// Implementation deferred to Phase 5.

#include <chrono>

namespace spindlr {

class DiskCounters;
class TrayIcon;
struct Settings;

class Notifier {
public:
    Notifier(DiskCounters& counters, TrayIcon& tray, const Settings& settings);

    // Called every slow tick; decides whether to fire a notification.
    void Tick();

private:
    DiskCounters&   counters_;
    TrayIcon&       tray_;
    const Settings& settings_;
    std::chrono::steady_clock::time_point lastNotification_{};
};

} // namespace spindlr
