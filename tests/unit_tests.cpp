// Unit tests for Spindlr core logic (Format, DiskCounters parsing, Config, Notifier).

#include "Config.h"
#include "DiskCounters.h"
#include "Format.h"
#include "Notifier.h"

#include <windows.h>

#include <chrono>
#include <cmath>
#include <cstdio>
#include <limits>
#include <string>
#include <vector>

namespace {

int g_failures = 0;

void Check(bool cond, const char* expr, int line) {
    if (!cond) {
        std::printf("FAIL [line %d]: %s\n", line, expr);
        ++g_failures;
    }
}

#define EXPECT(expr) Check((expr), #expr, __LINE__)

void TestFormatRate() {
    EXPECT(spindlr::FormatRate(0.0) == L"0.00 B/s");
    EXPECT(spindlr::FormatRate(-42.0) == L"0.00 B/s");
    EXPECT(spindlr::FormatRate(std::numeric_limits<double>::quiet_NaN()) == L"0.00 B/s");
    EXPECT(spindlr::FormatRate(std::numeric_limits<double>::infinity()) == L"0.00 B/s");

    EXPECT(spindlr::FormatRate(512.0) == L"512 B/s");
    EXPECT(spindlr::FormatRate(1536.0) == L"1.50 KB/s");
    EXPECT(spindlr::FormatRate(12.5 * 1024.0 * 1024.0) == L"12.5 MB/s");
    EXPECT(spindlr::FormatRate(2.25 * 1024.0 * 1024.0 * 1024.0) == L"2.25 GB/s");
    EXPECT(spindlr::FormatRate(1.5 * 1024.0 * 1024.0 * 1024.0 * 1024.0) == L"1.50 TB/s");
}

void TestSplitProcessInstance() {
    {
        auto [name, pid] = spindlr::SplitProcessInstance(L"chrome:12345");
        EXPECT(name == L"chrome");
        EXPECT(pid == 12345u);
    }
    {
        auto [name, pid] = spindlr::SplitProcessInstance(L"System:4");
        EXPECT(name == L"System");
        EXPECT(pid == 4u);
    }
    {
        auto [name, pid] = spindlr::SplitProcessInstance(L"NoPidHere");
        EXPECT(name == L"NoPidHere");
        EXPECT(pid == 0u);
    }
    {
        // Trailing colon with non-digits should not strip name.
        auto [name, pid] = spindlr::SplitProcessInstance(L"weird:abc");
        EXPECT(name == L"weird:abc");
        EXPECT(pid == 0u);
    }
    {
        // Trailing colon with empty PID should not strip name.
        auto [name, pid] = spindlr::SplitProcessInstance(L"weird:");
        EXPECT(name == L"weird:");
        EXPECT(pid == 0u);
    }
    {
        // Overflowing PID should fall back safely.
        auto [name, pid] = spindlr::SplitProcessInstance(L"big:99999999999999");
        EXPECT(name == L"big:99999999999999");
        EXPECT(pid == 0u);
    }
}

void TestConfigRoundTripAndClamping() {
    wchar_t tempDir[MAX_PATH]{};
    DWORD n = GetTempPathW(_countof(tempDir), tempDir);
    EXPECT(n > 0);
    std::wstring iniPath = std::wstring(tempDir) + L"spindlr_unit_test_config.ini";
    DeleteFileW(iniPath.c_str());

    // Save valid settings and reload.
    {
        spindlr::Config cfg(iniPath);
        auto& s = cfg.Get();
        s.flashEnabled       = false;
        s.flashThresholdBps  = 5.5 * 1024 * 1024;
        s.notifyEnabled      = true;
        s.notifyThresholdBps = 250.0 * 1024 * 1024;
        s.notifyDurationSec  = 25;
        s.notifyCooldownSec  = 120;
        s.sampleIntervalMs   = 500;
        s.autostart          = true;
        s.theme              = spindlr::Theme::Dark;
        EXPECT(cfg.Save());
    }
    {
        spindlr::Config cfg(iniPath);
        EXPECT(cfg.Load());
        const auto& s = cfg.Get();
        EXPECT(s.flashEnabled == false);
        EXPECT(std::fabs(s.flashThresholdBps - 5.5 * 1024 * 1024) < 1.0);
        EXPECT(s.notifyEnabled == true);
        EXPECT(std::fabs(s.notifyThresholdBps - 250.0 * 1024 * 1024) < 1.0);
        EXPECT(s.notifyDurationSec == 25);
        EXPECT(s.notifyCooldownSec == 120);
        EXPECT(s.sampleIntervalMs == 500);
        EXPECT(s.autostart == true);
        EXPECT(s.theme == spindlr::Theme::Dark);
    }

    // Write out-of-range and malformed INI values and verify clamping/fallbacks.
    WritePrivateProfileStringW(L"Spindlr", L"FlashThresholdBps", L"not-a-number", iniPath.c_str());
    WritePrivateProfileStringW(L"Spindlr", L"NotifyThresholdBps", L"-500", iniPath.c_str());
    WritePrivateProfileStringW(L"Spindlr", L"NotifyDurationSec", L"999999", iniPath.c_str());
    WritePrivateProfileStringW(L"Spindlr", L"NotifyCooldownSec", L"-10", iniPath.c_str());
    WritePrivateProfileStringW(L"Spindlr", L"SampleIntervalMs", L"10", iniPath.c_str());
    WritePrivateProfileStringW(L"Spindlr", L"Theme", L"99", iniPath.c_str());
    {
        spindlr::Config cfg(iniPath);
        EXPECT(cfg.Load());
        const auto& s = cfg.Get();
        EXPECT(s.flashThresholdBps == 0.0);       // default fallback preserved
        EXPECT(s.notifyThresholdBps == 0.0);      // clamped from -500
        EXPECT(s.notifyDurationSec == 600);       // clamped upper bound
        EXPECT(s.notifyCooldownSec == 0);         // clamped lower bound
        EXPECT(s.sampleIntervalMs == 250);        // clamped lower bound
        EXPECT(s.theme == spindlr::Theme::System);// clamped invalid enum
    }

    DeleteFileW(iniPath.c_str());
}

void TestNotifierWindowAndCooldown() {
    spindlr::Settings settings;
    settings.notifyEnabled      = true;
    settings.notifyThresholdBps = 100.0 * 1024 * 1024; // 100 MB/s
    settings.notifyDurationSec  = 3;
    settings.notifyCooldownSec  = 10;
    settings.sampleIntervalMs   = 1000;

    int firedCount = 0;
    std::wstring lastBody;
    spindlr::Notifier notifier(settings, [&](const std::wstring&, const std::wstring& body) {
        ++firedCount;
        lastBody = body;
    });

    using clock = std::chrono::steady_clock;
    auto t0 = clock::now();

    // Needs 3 samples before firing.
    EXPECT(!notifier.Evaluate(150.0 * 1024 * 1024, L"backup.exe", t0 + std::chrono::seconds(1)));
    EXPECT(!notifier.Evaluate(150.0 * 1024 * 1024, L"backup.exe", t0 + std::chrono::seconds(2)));
    EXPECT(notifier.Evaluate(150.0 * 1024 * 1024, L"backup.exe", t0 + std::chrono::seconds(3)));
    EXPECT(firedCount == 1);
    EXPECT(lastBody.find(L"backup.exe") != std::wstring::npos);

    // Within 10 s cooldown -> must not fire.
    EXPECT(!notifier.Evaluate(200.0 * 1024 * 1024, L"backup.exe", t0 + std::chrono::seconds(8)));
    EXPECT(firedCount == 1);

    // After cooldown expires -> fires again.
    EXPECT(notifier.Evaluate(200.0 * 1024 * 1024, L"backup.exe", t0 + std::chrono::seconds(14)));
    EXPECT(firedCount == 2);

    // Disabling clears stale history so re-enabling requires a fresh window.
    settings.notifyEnabled = false;
    EXPECT(!notifier.Evaluate(500.0 * 1024 * 1024, L"x.exe", t0 + std::chrono::seconds(30)));
    settings.notifyEnabled = true;
    EXPECT(!notifier.Evaluate(500.0 * 1024 * 1024, L"x.exe", t0 + std::chrono::seconds(31)));
    EXPECT(!notifier.Evaluate(500.0 * 1024 * 1024, L"x.exe", t0 + std::chrono::seconds(32)));
    EXPECT(notifier.Evaluate(500.0 * 1024 * 1024, L"x.exe", t0 + std::chrono::seconds(33)));
    EXPECT(firedCount == 3);
}

} // namespace

int main() {
    TestFormatRate();
    TestSplitProcessInstance();
    TestConfigRoundTripAndClamping();
    TestNotifierWindowAndCooldown();

    if (g_failures == 0) {
        std::printf("All Spindlr unit tests passed.\n");
        return 0;
    }
    std::printf("%d test(s) failed.\n", g_failures);
    return 1;
}
