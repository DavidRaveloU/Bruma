#include "platform/fs_watch.h"

#include <windows.h>

#include <memory>

namespace bruma::platform {

bool DirWatcher::Watch(const std::wstring& path, std::function<void()> onChange, unsigned settleMs) {
    Stop();
    HANDLE dir = CreateFileW(path.c_str(), FILE_LIST_DIRECTORY, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                             nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OVERLAPPED, nullptr);
    if (dir == INVALID_HANDLE_VALUE) return false;
    HANDLE stop = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    HANDLE io = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!stop || !io) {
        CloseHandle(dir);
        if (stop) CloseHandle(stop);
        if (io) CloseHandle(io);
        return false;
    }
    stop_ = stop;

    thread_ = std::thread([dir, stop, io, settleMs, onChange = std::move(onChange)] {
        alignas(DWORD) char buffer[16 * 1024];
        constexpr DWORD kFilter = FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_DIR_NAME |
                                  FILE_NOTIFY_CHANGE_ATTRIBUTES | FILE_NOTIFY_CHANGE_SIZE | FILE_NOTIFY_CHANGE_LAST_WRITE;
        bool pending = false; // a change was seen and the settle time has not passed yet
        for (;;) {
            OVERLAPPED ov{};
            ov.hEvent = io;
            ResetEvent(io);
            DWORD bytes = 0;
            if (!ReadDirectoryChangesW(dir, buffer, sizeof(buffer), FALSE, kFilter, &bytes, &ov, nullptr)) {
                if (pending) onChange(); // the folder went away: let the listing find out
                break;
            }
            const HANDLE waits[2] = {stop, io};
            for (;;) {
                const DWORD r = WaitForMultipleObjects(2, waits, FALSE, pending ? settleMs : INFINITE);
                if (r == WAIT_OBJECT_0) { // asked to stop
                    CancelIoEx(dir, &ov);
                    GetOverlappedResult(dir, &ov, &bytes, TRUE);
                    CloseHandle(dir);
                    CloseHandle(io);
                    return;
                }
                if (r == WAIT_TIMEOUT) { // quiet for settleMs: the burst is over
                    pending = false;
                    onChange();
                    continue;
                }
                break; // the read completed: a change (or an overflow, which also means "reload")
            }
            pending = true;
        }
        CloseHandle(dir);
        CloseHandle(io);
    });
    return true;
}

void DirWatcher::Stop() {
    if (!thread_.joinable()) return;
    SetEvent(static_cast<HANDLE>(stop_));
    thread_.join();
    CloseHandle(static_cast<HANDLE>(stop_));
    stop_ = nullptr;
}

} // namespace bruma::platform
