#include "platform/update_check.h"

#include <windows.h>
#include <shellapi.h>

#include <chrono>
#include <ctime>

#include "bruma_version.h"
#include "core/log.h"
#include "core/version.h"
#include "platform/package_fetch.h"

namespace bruma::platform {

namespace {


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

void UpdateChecker::SetAutomatic(bool on) {
    {
        std::lock_guard<std::mutex> guard(lock_);
        if (automatic_ == on) return;
        automatic_ = on;
        if (on && !status_.checked) now_ = true; // just switched on and never looked: look now
    }
    wake_.notify_all();
}

void UpdateChecker::CheckNow() {
    {
        std::lock_guard<std::mutex> guard(lock_);
        if (status_.checking) return; // one request at a time
        now_ = true;
        status_.checking = true;
        ++status_.revision;
    }
    wake_.notify_all();
}

UpdateStatus UpdateChecker::Status() const {
    std::lock_guard<std::mutex> guard(lock_);
    return status_;
}

// One request. False when the answer cannot be relied on (so the caller retries sooner).
bool UpdateChecker::Fetch(UpdateStatus& out) {
    core::ReleaseInfo release;
    int status = 0;
    const bool found = FetchLatestRelease(release, &status);
    // A 404 is "no release yet", and a 200 that is not usable is a draft, a prerelease or one
    // without a zip: both are answers. No answer, a rate limit or a server error are not.
    if (!found && status != 200 && status != 404) {
        core::Log(L"updates: the release could not be read (status %d)", status);
        return false;
    }
    out.checked = true;
    if (found && core::IsUpdate(BRUMA_VERSION, release.tag)) {
        out.available = true;
        out.release = std::move(release);
    }
    return true;
}

void UpdateChecker::Run() {
    auto wait = kFirstDelay;
    for (;;) {
        {
            std::unique_lock<std::mutex> guard(lock_);
            wake_.wait_for(guard, wait, [this] { return stop_ || now_; });
            if (stop_) return;
            const bool asked = now_;
            now_ = false;
            if (!asked && !automatic_) {
                wait = std::chrono::duration_cast<std::chrono::seconds>(kInterval); // off: only a manual check looks
                continue;
            }
            status_.checking = true;
            ++status_.revision;
        }
        UpdateStatus found;
        const bool ok = Fetch(found);
        {
            std::lock_guard<std::mutex> guard(lock_);
            const unsigned revision = status_.revision + 1;
            if (ok) {
                status_ = found;
                status_.checkedAt = static_cast<long long>(std::time(nullptr));
            } else {
                status_.failed = true; // what was known before stays
            }
            status_.checking = false;
            status_.revision = revision;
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
