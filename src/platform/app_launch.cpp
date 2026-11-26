#include "platform/app_launch.h"

#include <windows.h>

#include <shellapi.h>

#include <shobjidl_core.h>
#include <wrl/client.h>

#include <thread>

#include "core/log.h"

namespace bruma::platform {

void OpenSettingsPage(const wchar_t* uri) {
    const auto result = reinterpret_cast<INT_PTR>(
        ShellExecuteW(nullptr, L"open", uri, nullptr, nullptr, SW_SHOWNORMAL));
    // ShellExecute reports success with a value above 32.
    if (result <= 32) core::Log(L"settings: could not open %ls (%d)", uri, static_cast<int>(result));
}

void ActivateApp(std::wstring aumid) {
    if (aumid.empty()) return;

    // The click that got us here is what earns the right to move another app to the
    // front; hand it on, or the app opens behind whatever was in use (or stays
    // minimised). It has to happen on this thread, which received the click.
    AllowSetForegroundWindow(static_cast<DWORD>(-1)); // ASFRW_ANY

    std::thread([aumid = std::move(aumid)] {
        if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) return;
        {
            Microsoft::WRL::ComPtr<IApplicationActivationManager> manager;
            HRESULT hr = CoCreateInstance(CLSID_ApplicationActivationManager, nullptr,
                                          CLSCTX_LOCAL_SERVER, IID_PPV_ARGS(&manager));
            if (SUCCEEDED(hr)) {
                DWORD pid = 0;
                hr = manager->ActivateApplication(aumid.c_str(), nullptr, AO_NOERRORUI, &pid);
            }
            if (FAILED(hr)) {
                // shortcut: apps whose id is not a registered AUMID (some unpackaged
                // ones) cannot be opened this way; they need their own launcher.
                core::Log(L"activate app: %ls failed 0x%08lX", aumid.c_str(),
                          static_cast<unsigned long>(hr));
            }
        }
        CoUninitialize();
    }).detach();
}

} // namespace bruma::platform
