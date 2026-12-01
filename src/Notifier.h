#pragma once

// Watches DiskCounters for sustained high I/O and fires balloon notifications.

#include <chrono>
#include <deque>
#include <functional>
#include <string>

namespace spindlr {

class DiskCounters;
class TrayIcon;
struct Settings;

class Notifier {
public:
    using NotifyFn = std::function<void(const std::wstring& title, const std::wstring& body)>;

    Notifier(DiskCounters& counters, TrayIcon& tray, const Settings& settings);

    // Injectable overload for unit testing without a live tray or PDH query.
    Notifier(const Settings& settings, NotifyFn notifyFn);

    // Called every slow tick; decides whether to fire a notification.
    void Tick();

    // Evaluate an explicit sample rate and optional top process name.
    bool Evaluate(double totalBps, const std::wstring& topProcessName,
                  std::chrono::steady_clock::time_point now);

    // Clear the rolling history window (e.g. when disabled or reset).
    void Reset();

private:
    static constexpr size_t kMaxWindowSamples = 2400; // hard upper bound on memory

    DiskCounters*   counters_ = nullptr;
    const Settings& settings_;
    NotifyFn        notifyFn_;
    std::deque<double> window_;
    std::chrono::steady_clock::time_point lastNotification_{};
    bool hasNotified_ = false;
};

} // namespace spindlr
