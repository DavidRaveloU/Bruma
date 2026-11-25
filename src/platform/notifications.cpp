#include "platform/notifications.h"

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <mutex>
#include <thread>

#include <winrt/Windows.ApplicationModel.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.UI.Notifications.Management.h>
#include <winrt/Windows.UI.Notifications.h>

#include "core/log.h"

namespace bruma::platform {

namespace wun = winrt::Windows::UI::Notifications;

namespace {

// A read costs ~10-25 ms and the toast waits on it, so this is the banner's latency.
constexpr DWORD kPassMs = 400;

NotificationAccess FromStatus(wun::Management::UserNotificationListenerAccessStatus status) {
    switch (status) {
    case wun::Management::UserNotificationListenerAccessStatus::Allowed:
        return NotificationAccess::Allowed;
    case wun::Management::UserNotificationListenerAccessStatus::Denied:
        return NotificationAccess::Denied;
    case wun::Management::UserNotificationListenerAccessStatus::Unspecified:
        break;
    }
    return NotificationAccess::Unknown;
}

// A toast's text is its generic binding's text elements: the first is the title,
// the rest the body.
core::NotificationEntry Read(const wun::UserNotification& toast) {
    core::NotificationEntry entry;
    entry.id = toast.Id();
    try {
        entry.time = winrt::clock::to_file_time(toast.CreationTime()).value;
    } catch (...) {
    }
    if (entry.time <= 0) {
        // Some apps send no time; the time we first saw it keeps it out of the
        // bottom of the list as if it were the oldest.
        FILETIME now{};
        GetSystemTimeAsFileTime(&now);
        entry.time = (static_cast<long long>(now.dwHighDateTime) << 32) | now.dwLowDateTime;
    }
    try {
        entry.app = toast.AppInfo().DisplayInfo().DisplayName().c_str();
    } catch (...) {
    }
    try {
        entry.aumid = toast.AppInfo().AppUserModelId().c_str();
    } catch (...) {
    }
    try {
        const auto binding = toast.Notification().Visual().GetBinding(
            wun::KnownNotificationBindings::ToastGeneric());
        if (binding) {
            bool first = true;
            for (const auto& element : binding.GetTextElements()) {
                const std::wstring text = element.Text().c_str();
                if (text.empty()) continue;
                if (first) {
                    entry.title = text;
                    first = false;
                } else {
                    if (!entry.body.empty()) entry.body += L" ";
                    entry.body += text;
                }
            }
        }
    } catch (...) {
    }
    return entry;
}

} // namespace

struct Notifications::Impl {
    mutable std::mutex mutex;
    std::vector<core::NotificationEntry> items;
    std::vector<unsigned> toDismiss;
    core::DismissedFilter dismissed;
    NotificationAccess access = NotificationAccess::Unknown;
    std::atomic<unsigned> revision{0};

    HANDLE stop = nullptr;
    std::thread worker;

    void Run() {
        winrt::init_apartment(winrt::apartment_type::multi_threaded);

        wun::Management::UserNotificationListener listener{nullptr};
        try {
            listener = wun::Management::UserNotificationListener::Current();
        } catch (const winrt::hresult_error& error) {
            core::Log(L"notifications: listener unavailable 0x%08lX",
                      static_cast<unsigned long>(error.code().value));
        }

        do {
            Pass(listener);
        } while (WaitForSingleObject(stop, kPassMs) == WAIT_TIMEOUT);

        winrt::uninit_apartment();
    }

    void Pass(const wun::Management::UserNotificationListener& listener) {
        std::vector<unsigned> removals;
        {
            std::lock_guard<std::mutex> lock(mutex);
            removals.swap(toDismiss);
        }

        NotificationAccess now = NotificationAccess::Unknown;
        std::vector<core::NotificationEntry> read;
        if (listener) {
            try {
                auto status = listener.GetAccessStatus();
                if (status == wun::Management::UserNotificationListenerAccessStatus::Unspecified) {
                    status = listener.RequestAccessAsync().get();
                }
                now = FromStatus(status);

                if (now == NotificationAccess::Allowed) {
                    // One by one: ClearNotifications() left the list intact when tried
                    // from this unpackaged process, RemoveNotification(id) works.
                    for (const unsigned id : removals) listener.RemoveNotification(id);
                    for (const auto& toast :
                         listener.GetNotificationsAsync(wun::NotificationKinds::Toast).get()) {
                        read.push_back(Read(toast));
                    }
                }
            } catch (const winrt::hresult_error& error) {
                core::Log(L"notifications: read failed 0x%08lX",
                          static_cast<unsigned long>(error.code().value));
            }
        }
        core::SortNewestFirst(read);

        std::lock_guard<std::mutex> lock(mutex);
        // Under the same lock Dismiss takes, so a dismissal either lands before this
        // and is filtered here, or after and is erased from what is published.
        dismissed.Apply(read);
        if (now == access && core::SameNotifications(read, items)) return;
        access = now;
        items = std::move(read);
        revision.fetch_add(1);
    }
};

Notifications::Notifications() : impl_(std::make_unique<Impl>()) {}

Notifications::~Notifications() { Shutdown(); }

bool Notifications::Init() {
    if (impl_->worker.joinable()) return true;
    impl_->stop = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!impl_->stop) return false;
    impl_->worker = std::thread([this] { impl_->Run(); });
    return true;
}

void Notifications::Shutdown() {
    if (!impl_->worker.joinable()) return;
    SetEvent(impl_->stop);
    impl_->worker.join();
    CloseHandle(impl_->stop);
    impl_->stop = nullptr;
}

unsigned Notifications::Revision() const { return impl_->revision.load(); }

NotificationAccess Notifications::Access() const {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    return impl_->access;
}

size_t Notifications::Count() const {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    return impl_->items.size();
}

std::vector<core::NotificationEntry> Notifications::Items() const {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    return impl_->items;
}

void Notifications::Dismiss(unsigned id) {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    impl_->toDismiss.push_back(id);
    impl_->dismissed.Add(id);
    // Gone from the panel at once; the worker removes it from Windows next pass.
    auto& items = impl_->items;
    items.erase(std::remove_if(items.begin(), items.end(),
                               [id](const core::NotificationEntry& e) { return e.id == id; }),
                items.end());
    impl_->revision.fetch_add(1);
}

void Notifications::DismissAll() {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    for (const core::NotificationEntry& entry : impl_->items) {
        impl_->toDismiss.push_back(entry.id);
        impl_->dismissed.Add(entry.id);
    }
    impl_->items.clear();
    impl_->revision.fetch_add(1);
}

} // namespace bruma::platform
