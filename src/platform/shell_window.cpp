#include "platform/shell_window.h"

#include "platform/focus.h"

#include <shlobj.h>
#include <exdisp.h>
#include <oleauto.h>
#include <wrl/client.h>

#include <cstring>

namespace bruma::platform {

using Microsoft::WRL::ComPtr;

namespace {

// A dispatch object that answers nothing: what the shell gets for a document it asks for and never uses.
struct Empty : IDispatch {
    LONG refs = 1;
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** out) override {
        if (id != IID_IUnknown && id != IID_IDispatch) {
            *out = nullptr;
            return E_NOINTERFACE;
        }
        *out = static_cast<IDispatch*>(this);
        AddRef();
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return InterlockedIncrement(&refs); }
    ULONG STDMETHODCALLTYPE Release() override {
        const LONG left = InterlockedDecrement(&refs);
        if (left == 0) delete this;
        return left;
    }
    HRESULT STDMETHODCALLTYPE GetTypeInfoCount(UINT* count) override {
        *count = 0;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetTypeInfo(UINT, LCID, ITypeInfo**) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE GetIDsOfNames(REFIID, LPOLESTR*, UINT, LCID, DISPID*) override { return DISP_E_UNKNOWNNAME; }
    HRESULT STDMETHODCALLTYPE Invoke(DISPID, REFIID, LCID, WORD, DISPPARAMS*, VARIANT*, EXCEPINFO*, UINT*) override {
        return DISP_E_MEMBERNOTFOUND;
    }
};

// What the shell keeps for a listed window. The call that asked for the folder only needs the window handle (to bring
// it forward) and an object where the document would be; every other member is left out.
struct Browser : IWebBrowserApp {
    LONG refs = 1;
    HWND window;
    ULONGLONG lastRaise = 0;
    explicit Browser(HWND w) : window(w) {}

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** out) override {
        if (id != IID_IUnknown && id != IID_IDispatch && id != IID_IWebBrowser && id != IID_IWebBrowserApp) {
            *out = nullptr;
            return E_NOINTERFACE;
        }
        *out = static_cast<IWebBrowserApp*>(this);
        AddRef();
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return InterlockedIncrement(&refs); }
    ULONG STDMETHODCALLTYPE Release() override {
        const LONG left = InterlockedDecrement(&refs);
        if (left == 0) delete this;
        return left;
    }
    HRESULT STDMETHODCALLTYPE GetTypeInfoCount(UINT* count) override {
        *count = 0;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetTypeInfo(UINT, LCID, ITypeInfo**) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE GetIDsOfNames(REFIID, LPOLESTR*, UINT, LCID, DISPID*) override { return DISP_E_UNKNOWNNAME; }
    HRESULT STDMETHODCALLTYPE Invoke(DISPID, REFIID, LCID, WORD, DISPPARAMS*, VARIANT*, EXCEPINFO*, UINT*) override {
        return DISP_E_MEMBERNOTFOUND;
    }
    HRESULT STDMETHODCALLTYPE get_HWND(SHANDLE_PTR* handle) override {
        *handle = reinterpret_cast<SHANDLE_PTR>(window);
        // shortcut: SHOpenFolderAndSelectItems asks for the handle and does not bring the window forward itself, while a
        // program that only lists windows asks too. The user having just clicked or typed is taken as the former, at most
        // once every 2 s. Upgrade when the shell offers a signal that names the caller.
        LASTINPUTINFO input{sizeof(input)};
        const ULONGLONG now = GetTickCount64();
        if (GetLastInputInfo(&input) && GetTickCount() - input.dwTime < 1000 && now - lastRaise > 2000) {
            lastRaise = now;
            if (IsIconic(window)) ShowWindow(window, SW_RESTORE);
            BringToFront(window);
            SetWindowPos(window, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE); // active is not on top of the browser asking
        }
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE get_Document(IDispatch** document) override {
        *document = new Empty;
        return S_OK;
    }

#define NOT_IMPLEMENTED(signature)     HRESULT STDMETHODCALLTYPE signature override { return E_NOTIMPL; }
    NOT_IMPLEMENTED(GoBack())
    NOT_IMPLEMENTED(GoForward())
    NOT_IMPLEMENTED(GoHome())
    NOT_IMPLEMENTED(GoSearch())
    NOT_IMPLEMENTED(Navigate(BSTR, VARIANT*, VARIANT*, VARIANT*, VARIANT*))
    NOT_IMPLEMENTED(Refresh())
    NOT_IMPLEMENTED(Refresh2(VARIANT*))
    NOT_IMPLEMENTED(Stop())
    NOT_IMPLEMENTED(get_Application(IDispatch**))
    NOT_IMPLEMENTED(get_Parent(IDispatch**))
    NOT_IMPLEMENTED(get_Container(IDispatch**))
    NOT_IMPLEMENTED(get_TopLevelContainer(VARIANT_BOOL*))
    NOT_IMPLEMENTED(get_Type(BSTR*))
    NOT_IMPLEMENTED(get_Left(long*))
    NOT_IMPLEMENTED(put_Left(long))
    NOT_IMPLEMENTED(get_Top(long*))
    NOT_IMPLEMENTED(put_Top(long))
    NOT_IMPLEMENTED(get_Width(long*))
    NOT_IMPLEMENTED(put_Width(long))
    NOT_IMPLEMENTED(get_Height(long*))
    NOT_IMPLEMENTED(put_Height(long))
    NOT_IMPLEMENTED(get_LocationName(BSTR*))
    NOT_IMPLEMENTED(get_LocationURL(BSTR*))
    NOT_IMPLEMENTED(get_Busy(VARIANT_BOOL*))
    NOT_IMPLEMENTED(Quit())
    NOT_IMPLEMENTED(ClientToWindow(int*, int*))
    NOT_IMPLEMENTED(PutProperty(BSTR, VARIANT))
    NOT_IMPLEMENTED(GetProperty(BSTR, VARIANT*))
    NOT_IMPLEMENTED(get_Name(BSTR*))
    NOT_IMPLEMENTED(get_FullName(BSTR*))
    NOT_IMPLEMENTED(get_Path(BSTR*))
    NOT_IMPLEMENTED(get_Visible(VARIANT_BOOL*))
    NOT_IMPLEMENTED(put_Visible(VARIANT_BOOL))
    NOT_IMPLEMENTED(get_StatusBar(VARIANT_BOOL*))
    NOT_IMPLEMENTED(put_StatusBar(VARIANT_BOOL))
    NOT_IMPLEMENTED(get_StatusText(BSTR*))
    NOT_IMPLEMENTED(put_StatusText(BSTR))
    NOT_IMPLEMENTED(get_ToolBar(int*))
    NOT_IMPLEMENTED(put_ToolBar(int))
    NOT_IMPLEMENTED(get_MenuBar(VARIANT_BOOL*))
    NOT_IMPLEMENTED(put_MenuBar(VARIANT_BOOL))
    NOT_IMPLEMENTED(get_FullScreen(VARIANT_BOOL*))
    NOT_IMPLEMENTED(put_FullScreen(VARIANT_BOOL))
#undef NOT_IMPLEMENTED
};

} // namespace

struct ShellWindowEntry::Impl {
    ComPtr<IShellWindows> windows;
    long cookie = 0;
};

ShellWindowEntry::ShellWindowEntry() : impl_(new Impl) {}

ShellWindowEntry::~ShellWindowEntry() { Revoke(); }

void ShellWindowEntry::Register(HWND window) {
    if (impl_->cookie != 0) return;
    if (!impl_->windows && FAILED(CoCreateInstance(CLSID_ShellWindows, nullptr, CLSCTX_ALL, IID_PPV_ARGS(&impl_->windows)))) return;
    ComPtr<IDispatch> browser;
    browser.Attach(new Browser(window));
    if (FAILED(impl_->windows->Register(browser.Get(), HandleToLong(window), SWC_BROWSER, &impl_->cookie))) impl_->cookie = 0;
}

void ShellWindowEntry::Navigate(const std::wstring& folder) {
    if (impl_->cookie == 0 || folder.empty()) return;
    PIDLIST_ABSOLUTE pidl = ILCreateFromPathW(folder.c_str());
    if (!pidl) return;
    const UINT size = ILGetSize(pidl);
    if (SAFEARRAY* bytes = SafeArrayCreateVector(VT_UI1, 0, size)) {
        std::memcpy(bytes->pvData, pidl, size);
        VARIANT location;
        VariantInit(&location);
        location.vt = VT_ARRAY | VT_UI1;
        location.parray = bytes;
        impl_->windows->OnNavigate(impl_->cookie, &location);
        SafeArrayDestroy(bytes);
    }
    ILFree(pidl);
}

void ShellWindowEntry::Revoke() {
    if (impl_->cookie != 0 && impl_->windows) impl_->windows->Revoke(impl_->cookie);
    impl_->cookie = 0;
}

} // namespace bruma::platform
