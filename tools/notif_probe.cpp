// Asks Windows what an unpackaged exe can do with UserNotificationListener, which
// is what a Control Center notification list would be built on.
//
// It exists because the answer decides the design: if access is granted without
// package identity, the list is a plain WinRT read; if not, the app needs a sparse
// package first. Nothing here needs a window, a GPU or the bar:
//
//   notif_probe     package identity, access status, then the current toasts
#include <windows.h>

#include <appmodel.h>

#include <cstdio>

#include <winrt/Windows.ApplicationModel.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.UI.Notifications.Management.h>
#include <winrt/Windows.UI.Notifications.h>

namespace {

namespace wun = winrt::Windows::UI::Notifications;

const char* StatusText(wun::Management::UserNotificationListenerAccessStatus status) {
    switch (status) {
    case wun::Management::UserNotificationListenerAccessStatus::Allowed:
        return "Allowed";
    case wun::Management::UserNotificationListenerAccessStatus::Denied:
        return "Denied";
    case wun::Management::UserNotificationListenerAccessStatus::Unspecified:
        break;
    }
    return "Unspecified";
}

} // namespace

int wmain() {
    winrt::init_apartment(winrt::apartment_type::multi_threaded);

    // Windows reports a process without package identity with this exact code.
    UINT32 length = 0;
    const LONG identity = GetCurrentPackageFullName(&length, nullptr);
    std::printf("package identity: %s (code %ld)\n",
                identity == APPMODEL_ERROR_NO_PACKAGE ? "none, unpackaged" : "present",
                static_cast<long>(identity));

    try {
        const auto listener = wun::Management::UserNotificationListener::Current();
        auto status = listener.GetAccessStatus();
        std::printf("access status: %s\n", StatusText(status));

        if (status == wun::Management::UserNotificationListenerAccessStatus::Unspecified) {
            status = listener.RequestAccessAsync().get();
            std::printf("after RequestAccessAsync: %s\n", StatusText(status));
        }

        if (status != wun::Management::UserNotificationListenerAccessStatus::Allowed) {
            std::printf("result: no access, so no notification list from this process\n");
            return 2;
        }

        const auto toasts = listener.GetNotificationsAsync(wun::NotificationKinds::Toast).get();
        std::printf("toasts in the notification centre: %u\n", toasts.Size());
        for (const auto& toast : toasts) {
            // The first text element is the title; it tells two sends from one toast
            // listed twice.
            winrt::hstring title;
            const auto binding = toast.Notification().Visual().GetBinding(
                wun::KnownNotificationBindings::ToastGeneric());
            if (binding) {
                for (const auto& element : binding.GetTextElements()) {
                    title = element.Text();
                    break;
                }
            }
            std::printf("  id %u  app: %ls  title: %ls\n", toast.Id(),
                        toast.AppInfo().DisplayInfo().DisplayName().c_str(), title.c_str());
        }
        std::printf("result: access works from this process\n");
        return 0;
    } catch (const winrt::hresult_error& error) {
        std::printf("WinRT error 0x%08lX: %ls\n", static_cast<unsigned long>(error.code().value),
                    error.message().c_str());
        std::printf("result: the call failed, so no notification list from this process\n");
        return 1;
    }
}
