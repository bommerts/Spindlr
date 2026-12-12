// Unit tests for Spindlr core logic (Format, sampling, Config, Notifier).

#include "Config.h"
#include "DiskCounters.h"
#include "Format.h"
#include "Notifier.h"
#include "TrayIcon.h"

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

void TestHistory() {
    using namespace std::chrono;
    for (int interval : {250, 500, 1000, 10000}) {
        spindlr::RateHistory history;
        auto t = spindlr::SampleTime{};
        for (int i = 0; i < 400; ++i) {
            const auto next = t + milliseconds(interval);
            history.Add({t, next, static_cast<double>(i)});
            t = next;
        }
        const auto& samples = history.Samples();
        EXPECT(samples.size() == static_cast<size_t>(60000 / interval));
        EXPECT(samples.front().start == t - seconds(60));
        EXPECT(samples.back().end == t);
        EXPECT(samples.back().rate == 399.0);
        history.Add({t, t + milliseconds(123), 1.0});
        EXPECT(samples.front().start == t + milliseconds(123) - seconds(60));
        history.Add({t + seconds(5), t + seconds(6), 2.0});
        EXPECT(samples.size() == 1);
    }
}

bool shellReady = false;
std::wstring restoredTip;
HICON restoredIcon = nullptr;
BOOL WINAPI FakeShell(DWORD action, PNOTIFYICONDATAW data) {
    if (!shellReady) return FALSE;
    if (action == NIM_ADD) {
        restoredTip = data->szTip;
        restoredIcon = data->hIcon;
    }
    return TRUE;
}

void TestTrayRecovery() {
    spindlr::TrayIcon tray(FakeShell);
    const auto owner = reinterpret_cast<HWND>(1);
    const auto idle = reinterpret_cast<HICON>(2);
    const auto active = reinterpret_cast<HICON>(3);
    shellReady = true;
    EXPECT(tray.Add(owner, idle, L"initial"));
    shellReady = false;
    EXPECT(!tray.Restore());
    EXPECT(!tray.SetTooltip(L"new rate"));
    EXPECT(!tray.SetIcon(active));
    shellReady = true;
    tray.RetryIfMissing(GetTickCount64() + 3500);
    EXPECT(restoredTip == L"new rate");
    EXPECT(restoredIcon == active);
}

void TestConfigRoundTripAndClamping() {
    wchar_t tempDir[MAX_PATH]{};
    DWORD n = GetTempPathW(_countof(tempDir), tempDir);
    wchar_t tempFile[MAX_PATH]{};
    if (!n || n >= MAX_PATH || !GetTempFileNameW(tempDir, L"spd", 0, tempFile)) {
        EXPECT(false);
        return;
    }
    const std::wstring iniPath(tempFile);
    EXPECT(DeleteFileW(tempFile));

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
        EXPECT(s.theme == spindlr::Theme::Dark);
    }

    // A failed replacement must leave the original settings readable.
    {
        spindlr::Config cfg(iniPath);
        HANDLE lock = CreateFileW(tempFile, GENERIC_READ, FILE_SHARE_READ, nullptr,
                                  OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        EXPECT(lock != INVALID_HANDLE_VALUE);
        if (lock != INVALID_HANDLE_VALUE) {
            EXPECT(!cfg.Save());
            CloseHandle(lock);
            EXPECT(cfg.Load());
            EXPECT(cfg.Get().notifyDurationSec == 25);
        }
        // A previous INI startup flag must never override Windows.
        EXPECT(WritePrivateProfileStringW(L"Spindlr", L"Autostart", L"1", tempFile));
        EXPECT(cfg.Save());
        EXPECT(GetPrivateProfileIntW(L"Spindlr", L"Autostart", 9, tempFile) == 9);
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
    using namespace std::chrono;
    spindlr::Settings settings;
    settings.notifyThresholdBps = 100;
    settings.notifyDurationSec = 3;
    settings.notifyCooldownSec = 10;
    int fired = 0;
    bool delivered = true;
    std::wstring lastBody;
    spindlr::Notifier notifier(settings, [&](const std::wstring&, const std::wstring& body) {
        lastBody = body;
        if (delivered) ++fired;
        return delivered;
    });
    auto sample = [&](int startMs, int endMs, double rate) {
        return notifier.Evaluate({spindlr::SampleTime(milliseconds(startMs)),
                                  spindlr::SampleTime(milliseconds(endMs)), rate}, L"backup.exe");
    };

    EXPECT(!sample(0, 1000, 10000)); // One spike is insufficient.
    EXPECT(!sample(1000, 2000, 0));
    EXPECT(!sample(2000, 3000, 100)); // Equality does not exceed the threshold.
    EXPECT(!sample(3000, 4200, 150));
    EXPECT(!sample(4200, 5999, 150));
    EXPECT(sample(5999, 6000, 150));
    EXPECT(fired == 1);
    EXPECT(lastBody.find(L"backup.exe") != std::wstring::npos);
    for (int t = 6000; t < 15000; t += 1000) EXPECT(!sample(t, t + 1000, 200));
    EXPECT(sample(15000, 16000, 200));
    EXPECT(fired == 2);

    // Gaps and explicit resets always require a fresh uninterrupted period.
    EXPECT(!sample(30000, 31000, 150));
    EXPECT(!sample(31000, 32000, 150));
    notifier.Reset();
    EXPECT(!sample(32000, 33000, 150));
    settings.notifyEnabled = false;
    EXPECT(!sample(33000, 34000, 150));
    settings.notifyEnabled = true;
    EXPECT(!sample(34000, 36000, 150));
    delivered = false;
    EXPECT(!sample(36000, 37000, 150));
    delivered = true;
    EXPECT(sample(37000, 38000, 150)); // Failed delivery did not start cooldown.

    settings.notifyThresholdBps = 0;
    settings.notifyCooldownSec = 0;
    EXPECT(!sample(38000, 41000, 0));
    EXPECT(sample(41000, 44000, 1));
    EXPECT(fired == 4);
}

} // namespace

int main() {
    TestFormatRate();
    TestHistory();
    TestTrayRecovery();
    TestConfigRoundTripAndClamping();
    TestNotifierWindowAndCooldown();

    if (g_failures == 0) {
        std::printf("All Spindlr unit tests passed.\n");
        return 0;
    }
    std::printf("%d test(s) failed.\n", g_failures);
    return 1;
}
