// Standalone disk sampling check. --verify-process also checks attribution
// against a short write-through operation in a disposable temp file.
#include "DiskCounters.h"
#include "Format.h"

#include <chrono>
#include <cstdio>
#include <string_view>
#include <thread>
#include <vector>

namespace {

constexpr DWORD kBytes = 4 * 1024 * 1024;

// Anonymous pipes contribute to ordinary process I/O counters but must
// not show up as disk reads or writes.
bool TransferInMemory() {
    HANDLE reader = nullptr, writer = nullptr;
    BYTE data[4096]{};
    if (!CreatePipe(&reader, &writer, nullptr, sizeof(data))) return false;
    DWORD transferred = 0;
    while (transferred < kBytes) {
        DWORD n = 0;
        if (!WriteFile(writer, data, sizeof(data), &n, nullptr) || n != sizeof(data) ||
            !ReadFile(reader, data, sizeof(data), &n, nullptr) || n != sizeof(data)) break;
        transferred += n;
    }
    CloseHandle(writer);
    CloseHandle(reader);
    return transferred == kBytes;
}

bool WriteTestFile() {
    wchar_t dir[MAX_PATH]{}, path[MAX_PATH]{};
    const DWORD length = GetTempPathW(MAX_PATH, dir);
    if (!length || length >= MAX_PATH || !GetTempFileNameW(dir, L"spd", 0, path)) return false;
    HANDLE file = CreateFileW(path, GENERIC_WRITE, 0, nullptr, OPEN_EXISTING,
                              FILE_FLAG_DELETE_ON_CLOSE | FILE_FLAG_WRITE_THROUGH, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        DeleteFileW(path);
        return false;
    }
    std::vector<BYTE> data(kBytes, 0x5a);
    DWORD written = 0;
    const bool ok = WriteFile(file, data.data(), kBytes, &written, nullptr) && written == kBytes
                    && FlushFileBuffers(file);
    CloseHandle(file);
    return ok;
}

} // namespace

int wmain(int argc, wchar_t** argv) {
    const bool verify = argc > 1 && std::wstring_view(argv[1]) == L"--verify-process";
    spindlr::DiskCounters counters;
    if (!counters.Initialize()) {
        std::wprintf(L"Disk initialization failed\n");
        return 1;
    }

    int valid = 0;
    double attributed = 0, duringPipe = 0;
    for (int tick = 1; tick <= 5; ++tick) {
        if (verify && tick == 2 && !TransferInMemory()) {
            std::wprintf(L"Could not complete the pipe transfer\n");
            return 1;
        }
        if (verify && tick == 3 && !WriteTestFile()) {
            std::wprintf(L"Could not write temporary test file\n");
            return 1;
        }
        std::this_thread::sleep_for(std::chrono::seconds(1));
        if (!counters.Sample() || !counters.HasSample() || counters.PerDiskTotals().empty()) {
            std::wprintf(L"Sample %d failed\n", tick);
            continue;
        }
        if (verify && !counters.ProcessesAvailable()) {
            std::wprintf(L"Process disk counters unavailable\n");
            return 1;
        }
        ++valid;
        const auto& point = counters.History().back();
        std::wprintf(L"Sample %d, %zu disks, %ls, process data %ls\n",
                     tick, counters.PerDiskTotals().size(), spindlr::FormatRate(point.rate).c_str(),
                     counters.ProcessesAvailable() ? L"available" : L"unavailable");
        for (const auto& process : counters.Processes()) {
            if (process.pid == GetCurrentProcessId()) {
                const auto seconds = std::chrono::duration<double>(point.end - point.start).count();
                if (tick == 2) duringPipe += process.totalBytesPerSec() * seconds;
                if (tick == 3) attributed += process.writeBytesPerSec * seconds;
            }
        }
    }
    if (verify) {
        std::wprintf(L"Disk I/O during pipe transfer: %.0f bytes, test file writes: %.0f bytes\n",
                     duringPipe, attributed);
    }
    // Allow small unrelated filesystem activity and floating point roundoff.
    return valid == 5 && (!verify || (duringPipe < kBytes && attributed + 1 >= kBytes)) ? 0 : 1;
}
