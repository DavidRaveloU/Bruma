#include "platform/folder_handoff.h"

#include "platform/recycle_bin.h"

#include <shlobj.h>
#include <shobjidl.h>
#include <servprov.h>
#include <exdisp.h>
#include <wrl/client.h>

#include <atomic>
#include <mutex>
#include <set>
#include <thread>

#include "core/log.h"

namespace bruma::platform {

namespace {

using Microsoft::WRL::ComPtr;

constexpr wchar_t kExplorerClass[] = L"CabinetWClass";
constexpr DWORD kGiveUpMs = 3000; // a window that cannot be read by then stays Explorer's
constexpr DWORD kPollMs = 40;

std::atomic<ULONGLONG> gAllowUntil{0};

std::wstring ParsingName(IShellItem* item, SIGDN kind) {
    PWSTR text = nullptr;
    std::wstring out;
    if (SUCCEEDED(item->GetDisplayName(kind, &text)) && text) out = text;
    if (text) CoTaskMemFree(text);
    return out;
}

// The places that are not file system folders but that Files shows; "" for any other.
std::wstring KnownPlace(const std::wstring& parsingName) {
    if (_wcsicmp(parsingName.c_str(), L"::{20D04FE0-3AEA-1069-A2D8-08002B30309D}") == 0) return kThisPcView;
    if (_wcsicmp(parsingName.c_str(), L"::{645FF040-5081-101B-9F08-00AA002F954E}") == 0) return kRecycleBinView;
    return L"";
}

// The folder (and the first selected item) the Explorer window `target` shows. `found` says the window
// is registered with the shell yet; `fileSystem` that Files can show it: a real path or a known place.
void Read(HWND target, bool& found, bool& fileSystem, std::wstring& folder, std::wstring& selected) {
    found = fileSystem = false;
    folder.clear();
    selected.clear();
    ComPtr<IShellWindows> windows;
    if (FAILED(CoCreateInstance(CLSID_ShellWindows, nullptr, CLSCTX_ALL, IID_PPV_ARGS(&windows)))) return;
    long count = 0;
    windows->get_Count(&count);
    for (long i = 0; i < count; ++i) {
        VARIANT index;
        VariantInit(&index);
        index.vt = VT_I4;
        index.lVal = i;
        ComPtr<IDispatch> dispatch;
        if (FAILED(windows->Item(index, &dispatch)) || !dispatch) continue;
        ComPtr<IWebBrowser2> browser;
        if (FAILED(dispatch.As(&browser))) continue;
        SHANDLE_PTR handle = 0;
        if (FAILED(browser->get_HWND(&handle)) || reinterpret_cast<HWND>(handle) != target) continue;
        found = true;

        ComPtr<IServiceProvider> services;
        ComPtr<IShellBrowser> shellBrowser;
        ComPtr<IShellView> view;
        ComPtr<IFolderView2> folderView;
        if (FAILED(browser.As(&services)) || FAILED(services->QueryService(SID_STopLevelBrowser, IID_PPV_ARGS(&shellBrowser))) ||
            FAILED(shellBrowser->QueryActiveShellView(&view)) || FAILED(view.As(&folderView))) {
            return;
        }
        ComPtr<IPersistFolder2> persist;
        PIDLIST_ABSOLUTE pidl = nullptr;
        if (SUCCEEDED(folderView->GetFolder(IID_PPV_ARGS(&persist))) && SUCCEEDED(persist->GetCurFolder(&pidl)) && pidl) {
            ComPtr<IShellItem> item;
            if (SUCCEEDED(SHCreateItemFromIDList(pidl, IID_PPV_ARGS(&item)))) {
                folder = ParsingName(item.Get(), SIGDN_FILESYSPATH);
                if (folder.empty()) folder = KnownPlace(ParsingName(item.Get(), SIGDN_DESKTOPABSOLUTEPARSING));
                fileSystem = !folder.empty();
            }
            CoTaskMemFree(pidl);
        }
        ComPtr<IShellItemArray> chosen;
        if (fileSystem && folder.rfind(L"::", 0) != 0 && SUCCEEDED(folderView->Items(SVGIO_SELECTION, IID_PPV_ARGS(&chosen))) && chosen) {
            DWORD n = 0;
            ComPtr<IShellItem> first;
            if (SUCCEEDED(chosen->GetCount(&n)) && n > 0 && SUCCEEDED(chosen->GetItemAt(0, &first))) {
                selected = ParsingName(first.Get(), SIGDN_PARENTRELATIVEPARSING);
            }
        }
        return;
    }
}

void SetInvisible(HWND window, bool invisible) {
    LONG_PTR style = GetWindowLongPtrW(window, GWL_EXSTYLE);
    if (invisible) {
        SetWindowLongPtrW(window, GWL_EXSTYLE, style | WS_EX_LAYERED);
        SetLayeredWindowAttributes(window, 0, 0, LWA_ALPHA);
    } else {
        SetLayeredWindowAttributes(window, 0, 255, LWA_ALPHA);
        SetWindowLongPtrW(window, GWL_EXSTYLE, style & ~static_cast<LONG_PTR>(WS_EX_LAYERED));
        RedrawWindow(window, nullptr, nullptr, RDW_INVALIDATE | RDW_FRAME | RDW_ALLCHILDREN);
    }
}

} // namespace

struct FolderHandoff::Impl {
    HWINEVENTHOOK hook = nullptr;
};

namespace {
FolderHandler gHandler; // set while the hook is on; read by the hook (same thread as Start and Stop)
bool gOn = false;
std::mutex gPendingLock;
std::set<HWND> gPending; // hidden windows not yet handed over or given back: Stop shows them again

void Settle(HWND window) {
    std::lock_guard<std::mutex> lock(gPendingLock);
    gPending.erase(window);
}

// Runs for each new Explorer window: reads it until it is registered, then hands it over or gives it back.
void Work(HWND window, FolderHandler handler) {
    const bool com = SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
    const ULONGLONG start = GetTickCount64();
    bool handed = false;
    bool found = false, fileSystem = false;
    std::wstring folder, selected;
    while (GetTickCount64() - start < kGiveUpMs && IsWindow(window)) {
        Read(window, found, fileSystem, folder, selected);
        if (found) {
            if (!fileSystem) break; // Control Panel, Applications ...: Explorer keeps it
            Sleep(250);             // "select this file" arrives just after the folder: read it again
            bool again = false, same = false;
            std::wstring folder2, selected2;
            Read(window, again, same, folder2, selected2);
            if (again && same) {
                folder = folder2;
                selected = selected2;
            }
            handler(folder, selected);
            PostMessageW(window, WM_CLOSE, 0, 0);
            handed = true;
            break;
        }
        Sleep(kPollMs);
    }
    if (!handed && IsWindow(window)) SetInvisible(window, false);
    Settle(window);
    if (com) CoUninitialize();
}

void CALLBACK OnEvent(HWINEVENTHOOK, DWORD event, HWND window, LONG object, LONG child, DWORD, DWORD) {
    if (event != EVENT_OBJECT_CREATE || object != OBJID_WINDOW || child != CHILDID_SELF || !window || !gOn) return;
    wchar_t name[64] = {};
    GetClassNameW(window, name, 64);
    if (wcscmp(name, kExplorerClass) != 0 || GetAncestor(window, GA_ROOT) != window) return;
    if (GetTickCount64() < gAllowUntil.load() || (GetAsyncKeyState(VK_SHIFT) & 0x8000)) return;
    {
        std::lock_guard<std::mutex> lock(gPendingLock);
        gPending.insert(window);
    }
    SetInvisible(window, true);
    std::thread(Work, window, gHandler).detach();
}
} // namespace

FolderHandoff::FolderHandoff() : impl_(new Impl) {}

FolderHandoff::~FolderHandoff() {
    Stop();
    delete impl_;
}

bool FolderHandoff::Start(FolderHandler handler) {
    if (impl_->hook) return true;
    gHandler = std::move(handler);
    gOn = true;
    impl_->hook = SetWinEventHook(EVENT_OBJECT_CREATE, EVENT_OBJECT_CREATE, nullptr, OnEvent, 0, 0, WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
    if (!impl_->hook) {
        gOn = false;
        core::Log(L"folders: the window hook could not be set");
    }
    return impl_->hook != nullptr;
}

void FolderHandoff::Stop() {
    if (impl_->hook) UnhookWinEvent(impl_->hook);
    impl_->hook = nullptr;
    gOn = false;
    // Bruma is closing: a window still hidden waiting for its turn would stay invisible for good.
    std::lock_guard<std::mutex> lock(gPendingLock);
    for (HWND window : gPending) {
        if (IsWindow(window)) SetInvisible(window, false);
    }
    gPending.clear();
}

void AllowExplorerFor(unsigned milliseconds) { gAllowUntil.store(GetTickCount64() + milliseconds); }

} // namespace bruma::platform
