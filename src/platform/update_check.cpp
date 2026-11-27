#include "platform/update_check.h"

#include <windows.h>
#include <shellapi.h>

#include <chrono>

#include "bruma_version.h"
#include "core/log.h"
#include "core/version.h"
#include "platform/http.h"

namespace bruma::platform {

namespace {

constexpr wchar_t kHost[] = L"api.github.com";
constexpr wchar_t kLatest[] = L"/repos/DavidRaveloU/Bruma/releases/latest";
constexpr wchar_t kAgent[] = L"Bruma/" BRUMA_VERSION_W;
constexpr size_t kMaxReply = 512 * 1024;

constexpr auto kFirstDelay = std::chrono::seconds(90);
constexpr auto kInterval = std::chrono::hours(6);
// After a failure (no network, GitHub's rate limit) the next try comes sooner than six hours.
constexpr auto kRetry = std::chrono::minutes(30);

} // namespace

void UpdateChecker::Start() {
    std::lock_guard<std::mutex> guard(lock_);
    if (thread_.joinable()) return;
    stop_ = false;
    thread_ = std::thread([this] { Run(); });
}

void UpdateChecker::Stop() {
    {
        std::lock_guard<std::mutex> guard(lock_);
        stop_ = true;
    }
    wake_.notify_all();
    if (thread_.joinable()) thread_.join();
}

void UpdateChecker::CheckNow() {
    {
        std::lock_guard<std::mutex> guard(lock_);
        now_ = true;
    }
    wake_.notify_all();
}

UpdateStatus UpdateChecker::Status() const {
    std::lock_guard<std::mutex> guard(lock_);
    return status_;
}

// One request. False when the answer cannot be relied on (so the caller retries sooner).
bool UpdateChecker::Fetch(UpdateStatus& out) {
    const HttpReply reply = HttpGet(kHost, kLatest, kAgent, kMaxReply);
    if (reply.status == 404) { // no release published yet: nothing to update to
        out.checked = true;
        return true;
    }
    if (!reply.ok()) {
        core::Log(L"updates: the release could not be read (status %d)", reply.status);
        return false;
    }
    core::ReleaseInfo release;
    out.checked = true;
    if (!core::ParseRelease(reply.body, release)) return true; // a draft, a prerelease, no zip
    out.available = core::IsUpdate(BRUMA_VERSION, release.tag);
    if (out.available) out.release = std::move(release);
    return true;
}

void UpdateChecker::Run() {
    auto wait = kFirstDelay;
    for (;;) {
        {
            std::unique_lock<std::mutex> guard(lock_);
            wake_.wait_for(guard, wait, [this] { return stop_ || now_; });
            if (stop_) return;
            now_ = false;
        }
        UpdateStatus found;
        const bool ok = Fetch(found);
        {
            std::lock_guard<std::mutex> guard(lock_);
            if (ok) status_ = found;
        }
        if (ok && found.available) {
            core::Log(L"updates: %hs is available (running %hs)", found.release.tag.c_str(), BRUMA_VERSION);
        }
        wait = ok ? std::chrono::duration_cast<std::chrono::seconds>(kInterval)
                  : std::chrono::duration_cast<std::chrono::seconds>(kRetry);
    }
}

bool LaunchUpdater() {
    wchar_t path[MAX_PATH];
    const DWORD n = GetModuleFileNameW(nullptr, path, MAX_PATH);
    if (n == 0 || n >= MAX_PATH) return false;
    std::wstring folder(path, n);
    const size_t slash = folder.find_last_of(L'\\');
    if (slash == std::wstring::npos) return false;
    folder.resize(slash);
    const std::wstring setup = folder + L"\\BrumaSetup.exe";
    if (GetFileAttributesW(setup.c_str()) == INVALID_FILE_ATTRIBUTES) return false;
    const HINSTANCE result = ShellExecuteW(nullptr, L"open", setup.c_str(), L"--update", folder.c_str(), SW_SHOWNORMAL);
    return reinterpret_cast<INT_PTR>(result) > 32;
}

} // namespace bruma::platform
