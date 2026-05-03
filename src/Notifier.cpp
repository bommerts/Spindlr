#include "Notifier.h"

#include "Config.h"
#include "DiskCounters.h"
#include "TrayIcon.h"

namespace spindlr {

Notifier::Notifier(DiskCounters& counters, TrayIcon& tray, const Settings& settings)
    : counters_(counters), tray_(tray), settings_(settings) {}

void Notifier::Tick() {
    // Phase 5: maintain rolling window, compare to threshold, respect cooldown,
    //          and call tray_.ShowBalloon(...) when triggered.
}

} // namespace spindlr
