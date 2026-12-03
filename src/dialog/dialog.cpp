// BrumaDialog.dll: replaces the system's Open and Save dialogs (IFileOpenDialog / IFileSaveDialog) with
// Bruma's explorer in its choose state (`Bruma.exe --choose`).
//
// Registered for the current user only, in place of the classes comdlg32 serves (HKCU CLSID, see
// platform/dialog_hook). For each request:
//   - a program that is not listed (%APPDATA%\Bruma\dialog-programs.txt) gets the original dialog;
//   - a listed one gets a wrapper around the original: every call is passed on to it (types, extra
//     controls, events ...) and only Show is taken over. Show asks Bruma, and GetResult / GetResults /
//     GetFileName then answer with what was chosen. Holding Shift on Show, or Bruma being gone, shows
//     the original dialog, so a broken install never leaves a program without a way to open a file.
//
// Behavior comes from WacOS' DialogoMac.dll; the code and the look are Bruma's own.
#include <windows.h>

#include <shlobj.h>
#include <shlwapi.h>
#include <shobjidl.h>

#include <string>
#include <utility>
#include <vector>

#include "core/explorer_choose.h"
#include "platform/text_file.h"

namespace {

HMODULE gSelf;

const CLSID kOpen = {0xDC1C5A9C, 0xE88A, 0x4DDE, {0xA5, 0xA1, 0x60, 0xF8, 0x2A, 0x20, 0xAE, 0xF7}};
const CLSID kSave = {0xC0B4E2F3, 0xBA21, 0x4773, {0x8D, 0xBA, 0x33, 0x5E, 0xC9, 0x46, 0xEB, 0x8B}};

std::wstring SelfDir() {
    wchar_t path[MAX_PATH];
    GetModuleFileNameW(gSelf, path, MAX_PATH);
    std::wstring dir = path;
    return dir.substr(0, dir.find_last_of(L'\\'));
}

std::wstring Lower(std::wstring s) {
    for (wchar_t& c : s) c = static_cast<wchar_t>(towlower(c));
    return s;
}

// The original, from comdlg32.dll.
HRESULT RealFactory(REFCLSID clsid, IClassFactory** out) {
    static HMODULE comdlg = LoadLibraryW(L"comdlg32.dll");
    using Fn = HRESULT(WINAPI*)(REFCLSID, REFIID, void**);
    auto fn = comdlg ? reinterpret_cast<Fn>(GetProcAddress(comdlg, "DllGetClassObject")) : nullptr;
    if (!fn) return CLASS_E_CLASSNOTAVAILABLE;
    return fn(clsid, IID_IClassFactory, reinterpret_cast<void**>(out));
}

// Is this program listed? %APPDATA%\Bruma\dialog-programs.txt, one program per line: a name
// ("notepad.exe"), "*" for all, or "-name.exe" for never. No file: no program. Bruma itself never.
// Asked at every dialog a program creates, never once per process: COM keeps the class factory a process
// first got, so an answer given then would stick, and a program that opened a dialog while this said no
// would never get Bruma's after the user turned it on.
constexpr ULONGLONG kHungMs = 8000;      // a chooser window that does not answer for this long is given up on
constexpr ULONGLONG kNoWindowMs = 20000; // so is a chooser that has shown no window by then

// What the chooser's windows say: 1 when one does not answer, 0 when they do, -1 when it has none yet.
int ChooserState(DWORD pid) {
    struct Found {
        DWORD pid;
        int state;
    } found{pid, -1};
    EnumWindows(
        [](HWND window, LPARAM param) -> BOOL {
            auto* f = reinterpret_cast<Found*>(param);
            DWORD owner = 0;
            GetWindowThreadProcessId(window, &owner);
            if (owner != f->pid || !IsWindowVisible(window)) return TRUE;
            // A frozen process is not "hung" to Windows until someone sends it input, so ask it something.
            DWORD_PTR reply = 0;
            const bool answers = SendMessageTimeoutW(window, WM_NULL, 0, 0, SMTO_ABORTIFHUNG, 500, &reply) != 0;
            f->state = !answers ? 1 : (f->state == 1 ? 1 : 0);
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&found));
    return found.state;
}

// `explorer.enabled=0` in the settings: Bruma's file explorer is off and every program gets the system dialog.
bool FilesOff(const std::wstring& settings) {
    for (const wchar_t* off : {L"explorer.enabled=0", L"explorer.enabled=false"}) {
        for (size_t at = settings.find(off); at != std::wstring::npos; at = settings.find(off, at + 1)) {
            if (at == 0 || settings[at - 1] == L'\n') return true;
        }
    }
    return false;
}

bool Allowed() {
    wchar_t exe[MAX_PATH];
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    const std::wstring name = Lower(PathFindFileNameW(exe));
    if (name.rfind(L"bruma", 0) == 0) return false;
    wchar_t appData[MAX_PATH];
    if (!GetEnvironmentVariableW(L"APPDATA", appData, MAX_PATH)) return false;
    std::wstring settings;
    if (bruma::platform::ReadTextFile(std::wstring(appData) + L"\\Bruma\\settings.ini", settings, 256 * 1024) && FilesOff(settings)) return false;
    std::wstring list;
    if (!bruma::platform::ReadTextFile(std::wstring(appData) + L"\\Bruma\\dialog-programs.txt", list, 64 * 1024)) return false;
    bool all = false, listed = false;
    size_t start = 0;
    while (start <= list.size()) {
        size_t end = list.find(L'\n', start);
        if (end == std::wstring::npos) end = list.size();
        std::wstring line = Lower(list.substr(start, end - start));
        start = end + 1;
        while (!line.empty() && (line.back() == L'\r' || line.back() == L' ')) line.pop_back();
        while (!line.empty() && line.front() == L' ') line.erase(line.begin());
        if (line.empty() || line[0] == L'#') continue;
        if (line[0] == L'-') {
            if (line.substr(1) == name) return false;
        } else if (line == L"*") {
            all = true;
        } else if (line == name) {
            listed = true;
        }
    }
    return all || listed;
}

// Also for a file that does not exist yet (Save).
IShellItem* ItemFromPath(const std::wstring& path) {
    PIDLIST_ABSOLUTE pidl = SHSimpleIDListFromPath(path.c_str());
    IShellItem* item = nullptr;
    if (pidl) {
        SHCreateItemFromIDList(pidl, IID_PPV_ARGS(&item));
        CoTaskMemFree(pidl);
    }
    return item;
}

std::wstring PathOf(IShellItem* item) {
    PWSTR text = nullptr;
    std::wstring out;
    if (item && SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &text))) {
        out = text;
        CoTaskMemFree(text);
    }
    return out;
}

// Programs ask for IFileDialog2 too (Notepad does, and calls Show through it): it has to be ours or the
// system dialog would appear.
class Wrap : public IFileOpenDialog, public IFileSaveDialog, public IFileDialog2 {
    LONG ref = 1;
    bool save;
    IFileDialog* inner; // the original
    IFileOpenDialog* innerOpen = nullptr;
    IFileSaveDialog* innerSave = nullptr;
    // what the program set up
    std::vector<std::pair<std::wstring, std::wstring>> types;
    UINT typeIndex = 1;
    FILEOPENDIALOGOPTIONS opts = 0;
    std::wstring folder, defFolder, fileName, title, defExt;
    IFileDialogEvents* events = nullptr;
    // what was chosen in Bruma
    bool chosen = false;
    std::vector<std::wstring> results;

    IFileDialog* Self() { return save ? static_cast<IFileDialog*>(static_cast<IFileSaveDialog*>(this)) : static_cast<IFileDialog*>(static_cast<IFileOpenDialog*>(this)); }

public:
    Wrap(bool isSave, IFileDialog* in) : save(isSave), inner(in) {
        inner->QueryInterface(IID_PPV_ARGS(&innerOpen));
        inner->QueryInterface(IID_PPV_ARGS(&innerSave));
    }
    ~Wrap() {
        if (events) events->Release();
        if (innerOpen) innerOpen->Release();
        if (innerSave) innerSave->Release();
        inner->Release();
    }

    // IUnknown
    STDMETHODIMP QueryInterface(REFIID iid, void** out) override {
        if (iid == IID_IUnknown || iid == IID_IModalWindow || iid == IID_IFileDialog) { *out = Self(); AddRef(); return S_OK; }
        if (iid == IID_IFileOpenDialog && !save) { *out = static_cast<IFileOpenDialog*>(this); AddRef(); return S_OK; }
        if (iid == IID_IFileSaveDialog && save) { *out = static_cast<IFileSaveDialog*>(this); AddRef(); return S_OK; }
        if (iid == IID_IFileDialog2) { // only when the original has it too: two calls are passed on to it
            IFileDialog2* second = nullptr;
            if (FAILED(inner->QueryInterface(IID_PPV_ARGS(&second)))) { *out = nullptr; return E_NOINTERFACE; }
            second->Release();
            *out = static_cast<IFileDialog2*>(this);
            AddRef();
            return S_OK;
        }
        return inner->QueryInterface(iid, out); // extra controls, IObjectWithSite ... stay with the original
    }
    STDMETHODIMP_(ULONG) AddRef() override { return InterlockedIncrement(&ref); }
    STDMETHODIMP_(ULONG) Release() override {
        const LONG left = InterlockedDecrement(&ref);
        if (!left) delete this;
        return left;
    }

    // IModalWindow
    STDMETHODIMP Show(HWND owner) override {
        const std::wstring exe = SelfDir() + L"\\Bruma.exe";
        // Bruma not running means the user closed it: the system dialog stays, like the folder handoff.
        HANDLE running = OpenMutexW(SYNCHRONIZE, FALSE, L"Local\\Bruma.Bar.Singleton");
        if (running) CloseHandle(running);
        if ((GetKeyState(VK_SHIFT) & 0x8000) || !running || GetFileAttributesW(exe.c_str()) == INVALID_FILE_ATTRIBUTES) return inner->Show(owner);

        chosen = false;
        results.clear();
        HWND root = owner ? GetAncestor(owner, GA_ROOT) : nullptr;
        if (!root) { // some programs (Notepad++) pass no owner: their active window is the one to give back
            HWND active = GetForegroundWindow();
            DWORD pid = 0;
            if (active) GetWindowThreadProcessId(active, &pid);
            if (pid == GetCurrentProcessId()) root = GetAncestor(active, GA_ROOT);
        }
        bruma::core::ChooseRequest request;
        request.kind = (opts & FOS_PICKFOLDERS)       ? bruma::core::ChooseKind::Folder
                       : save                         ? bruma::core::ChooseKind::Save
                       : (opts & FOS_ALLOWMULTISELECT) ? bruma::core::ChooseKind::OpenMany
                                                      : bruma::core::ChooseKind::Open;
        request.title = title;
        request.startDir = !folder.empty() ? folder : defFolder;
        if (request.startDir.empty()) {
            PWSTR documents = nullptr;
            if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Documents, 0, nullptr, &documents))) {
                request.startDir = documents;
                CoTaskMemFree(documents);
            }
        }
        request.fileName = fileName;
        request.defaultExt = defExt;
        for (const auto& [label, spec] : types) request.filters.push_back({label, spec});
        request.filterIndex = typeIndex > 0 ? static_cast<int>(typeIndex) - 1 : 0;
        request.owner = reinterpret_cast<ULONG_PTR>(root);

        wchar_t temp[MAX_PATH];
        GetTempPathW(MAX_PATH, temp);
        const std::wstring stem = std::wstring(temp) + L"bruma-dialog-" + std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(GetTickCount64());
        const std::wstring requestFile = stem + L".request", answerFile = stem + L".answer";
        if (!bruma::platform::WriteTextFile(requestFile, bruma::core::SerializeRequest(request))) return inner->Show(owner);

        std::wstring command = L"\"" + exe + L"\" --choose \"" + requestFile + L"\" \"" + answerFile + L"\"";
        STARTUPINFOW startup{sizeof(startup)};
        PROCESS_INFORMATION process{};
        if (!CreateProcessW(nullptr, command.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &startup, &process)) {
            DeleteFileW(requestFile.c_str());
            return inner->Show(owner); // Bruma would not start: the original
        }
        AllowSetForegroundWindow(process.dwProcessId);
        const bool wasEnabled = !root || IsWindowEnabled(root);
        if (root && wasEnabled) EnableWindow(root, FALSE); // modal, as the original is
        bool quit = false, hung = false;
        int quitCode = 0;
        const ULONGLONG started = GetTickCount64();
        ULONGLONG badSince = 0;
        for (;;) { // wait for Bruma without freezing the program: its messages keep flowing
            const DWORD woke = MsgWaitForMultipleObjects(1, &process.hProcess, FALSE, 1000, QS_ALLINPUT);
            if (woke == WAIT_OBJECT_0) break;
            if (woke == WAIT_TIMEOUT) { // a window that never shows or stops answering is Bruma failing, not a user thinking
                const ULONGLONG now = GetTickCount64();
                const int state = ChooserState(process.dwProcessId);
                const bool bad = state > 0 || (state < 0 && now - started > kNoWindowMs);
                if (!bad) badSince = 0;
                else if (!badSince) badSince = now;
                if (badSince && now - badSince >= kHungMs) {
                    hung = true;
                    break;
                }
                continue;
            }
            MSG message;
            while (!quit && PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
                if (message.message == WM_QUIT) { // the program is closing: hand it back and stop waiting
                    quit = true;
                    quitCode = static_cast<int>(message.wParam);
                    break;
                }
                TranslateMessage(&message);
                DispatchMessageW(&message);
            }
            if (quit) break;
        }
        DWORD code = 1;
        if (hung) {
            TerminateProcess(process.hProcess, 2);
            code = 2; // not the user's cancel: the program gets the original dialog below
        } else if (quit) {
            PostQuitMessage(quitCode);
            TerminateProcess(process.hProcess, 1); // nobody is left to answer
        } else {
            GetExitCodeProcess(process.hProcess, &code);
        }
        CloseHandle(process.hProcess);
        CloseHandle(process.hThread);
        if (root && wasEnabled) {
            EnableWindow(root, TRUE);
            if (!quit) SetForegroundWindow(root);
        }
        if (quit) {
            DeleteFileW(requestFile.c_str());
            DeleteFileW(answerFile.c_str());
            return HRESULT_FROM_WIN32(ERROR_CANCELLED);
        }
        if (code == 0) {
            std::wstring answer;
            int filter = -1;
            if (bruma::platform::ReadTextFile(answerFile, answer)) results = bruma::core::ParseResult(answer, &filter);
            if (filter >= 0) typeIndex = static_cast<UINT>(filter) + 1; // the program asks which type was picked
        }
        DeleteFileW(requestFile.c_str());
        DeleteFileW(answerFile.c_str());
        // Exit 1 is the user's cancel. Anything else (a crash, a bad call, an answer that cannot be read) is
        // Bruma failing: the program still gets a dialog, the original one.
        if (code == 1) return HRESULT_FROM_WIN32(ERROR_CANCELLED);
        if (results.empty()) return inner->Show(owner);

        chosen = true;
        // The original stays coherent for whoever asks it (extra controls ...).
        inner->SetFileName(PathFindFileNameW(results[0].c_str()));
        inner->SetFileTypeIndex(typeIndex);
        if (events && events->OnFileOk(Self()) == S_FALSE) { // the program vetoed the choice: ask again
            chosen = false;
            results.clear();
            return Show(owner);
        }
        return S_OK;
    }

    // IFileDialog: keep what matters, pass everything on to the original
    STDMETHODIMP SetFileTypes(UINT n, const COMDLG_FILTERSPEC* spec) override {
        types.clear();
        for (UINT i = 0; i < n; ++i) types.push_back({spec[i].pszName ? spec[i].pszName : L"", spec[i].pszSpec ? spec[i].pszSpec : L"*.*"});
        return inner->SetFileTypes(n, spec);
    }
    STDMETHODIMP SetFileTypeIndex(UINT i) override { typeIndex = i; return inner->SetFileTypeIndex(i); }
    STDMETHODIMP GetFileTypeIndex(UINT* i) override {
        if (chosen && i) { *i = typeIndex; return S_OK; }
        return inner->GetFileTypeIndex(i);
    }
    STDMETHODIMP Advise(IFileDialogEvents* e, DWORD* cookie) override {
        if (e) { if (events) events->Release(); events = e; e->AddRef(); }
        return inner->Advise(e, cookie);
    }
    STDMETHODIMP Unadvise(DWORD cookie) override {
        if (events) { events->Release(); events = nullptr; }
        return inner->Unadvise(cookie);
    }
    STDMETHODIMP SetOptions(FILEOPENDIALOGOPTIONS o) override { opts = o; return inner->SetOptions(o); }
    STDMETHODIMP GetOptions(FILEOPENDIALOGOPTIONS* o) override { return inner->GetOptions(o); }
    STDMETHODIMP SetDefaultFolder(IShellItem* s) override { defFolder = PathOf(s); return inner->SetDefaultFolder(s); }
    STDMETHODIMP SetFolder(IShellItem* s) override { folder = PathOf(s); return inner->SetFolder(s); }
    STDMETHODIMP GetFolder(IShellItem** s) override {
        if (chosen && s) {
            std::wstring p = results[0];
            if (!(opts & FOS_PICKFOLDERS)) {
                const size_t slash = p.find_last_of(L'\\');
                if (slash != std::wstring::npos) p.resize(slash);
                if (p.size() == 2) p += L"\\";
            }
            *s = ItemFromPath(p);
            return *s ? S_OK : E_FAIL;
        }
        return inner->GetFolder(s);
    }
    STDMETHODIMP GetCurrentSelection(IShellItem** s) override { return chosen ? GetResult(s) : inner->GetCurrentSelection(s); }
    STDMETHODIMP SetFileName(LPCWSTR n) override { fileName = n ? n : L""; return inner->SetFileName(n); }
    STDMETHODIMP GetFileName(LPWSTR* n) override {
        if (chosen && n) return SHStrDupW(PathFindFileNameW(results[0].c_str()), n);
        return inner->GetFileName(n);
    }
    STDMETHODIMP SetTitle(LPCWSTR t) override { title = t ? t : L""; return inner->SetTitle(t); }
    STDMETHODIMP SetOkButtonLabel(LPCWSTR t) override { return inner->SetOkButtonLabel(t); }
    STDMETHODIMP SetFileNameLabel(LPCWSTR t) override { return inner->SetFileNameLabel(t); }
    STDMETHODIMP GetResult(IShellItem** s) override {
        if (!s) return E_POINTER;
        if (!chosen) return inner->GetResult(s);
        *s = ItemFromPath(results[0]);
        return *s ? S_OK : E_FAIL;
    }
    STDMETHODIMP AddPlace(IShellItem* s, FDAP a) override { return inner->AddPlace(s, a); }
    STDMETHODIMP SetDefaultExtension(LPCWSTR e) override { defExt = e ? e : L""; return inner->SetDefaultExtension(e); }
    STDMETHODIMP Close(HRESULT h) override { return inner->Close(h); }
    STDMETHODIMP SetClientGuid(REFGUID g) override { return inner->SetClientGuid(g); }
    STDMETHODIMP ClearClientData() override { return inner->ClearClientData(); }
    STDMETHODIMP SetFilter(IShellItemFilter* f) override { return inner->SetFilter(f); }

    // IFileDialog2
    STDMETHODIMP SetCancelButtonLabel(LPCWSTR t) override {
        IFileDialog2* second = nullptr;
        if (FAILED(inner->QueryInterface(IID_PPV_ARGS(&second)))) return E_NOTIMPL;
        const HRESULT hr = second->SetCancelButtonLabel(t);
        second->Release();
        return hr;
    }
    STDMETHODIMP SetNavigationRoot(IShellItem* i) override {
        if (folder.empty() && defFolder.empty()) defFolder = PathOf(i);
        IFileDialog2* second = nullptr;
        if (FAILED(inner->QueryInterface(IID_PPV_ARGS(&second)))) return E_NOTIMPL;
        const HRESULT hr = second->SetNavigationRoot(i);
        second->Release();
        return hr;
    }

    // IFileOpenDialog
    STDMETHODIMP GetResults(IShellItemArray** a) override {
        if (!a) return E_POINTER;
        if (!chosen) return innerOpen ? innerOpen->GetResults(a) : E_UNEXPECTED;
        std::vector<LPCITEMIDLIST> pidls;
        for (const std::wstring& r : results) {
            if (LPITEMIDLIST p = SHSimpleIDListFromPath(r.c_str())) pidls.push_back(p);
        }
        const HRESULT hr = SHCreateShellItemArrayFromIDLists(static_cast<UINT>(pidls.size()), pidls.data(), a);
        for (LPCITEMIDLIST p : pidls) CoTaskMemFree(const_cast<LPITEMIDLIST>(p));
        return hr;
    }
    STDMETHODIMP GetSelectedItems(IShellItemArray** a) override {
        if (chosen) return GetResults(a);
        return innerOpen ? innerOpen->GetSelectedItems(a) : E_UNEXPECTED;
    }

    // IFileSaveDialog
    STDMETHODIMP SetSaveAsItem(IShellItem* s) override {
        const std::wstring p = PathOf(s);
        const size_t slash = p.find_last_of(L'\\');
        if (!p.empty() && slash != std::wstring::npos) {
            fileName = p.substr(slash + 1);
            folder = p.substr(0, slash);
        }
        return innerSave ? innerSave->SetSaveAsItem(s) : E_UNEXPECTED;
    }
    STDMETHODIMP SetProperties(IPropertyStore* s) override { return innerSave ? innerSave->SetProperties(s) : E_UNEXPECTED; }
    STDMETHODIMP SetCollectedProperties(IPropertyDescriptionList* l, BOOL b) override { return innerSave ? innerSave->SetCollectedProperties(l, b) : E_UNEXPECTED; }
    STDMETHODIMP GetProperties(IPropertyStore** s) override { return innerSave ? innerSave->GetProperties(s) : E_UNEXPECTED; }
    STDMETHODIMP ApplyProperties(IShellItem* i, IPropertyStore* s, HWND h, IFileOperationProgressSink* k) override {
        return innerSave ? innerSave->ApplyProperties(i, s, h, k) : E_UNEXPECTED;
    }
};

class Factory : public IClassFactory {
    LONG ref = 1;
    CLSID clsid;

public:
    explicit Factory(REFCLSID c) : clsid(c) {}
    STDMETHODIMP QueryInterface(REFIID iid, void** out) override {
        if (iid == IID_IUnknown || iid == IID_IClassFactory) { *out = this; AddRef(); return S_OK; }
        *out = nullptr;
        return E_NOINTERFACE;
    }
    STDMETHODIMP_(ULONG) AddRef() override { return InterlockedIncrement(&ref); }
    STDMETHODIMP_(ULONG) Release() override {
        const LONG left = InterlockedDecrement(&ref);
        if (!left) delete this;
        return left;
    }
    STDMETHODIMP CreateInstance(IUnknown* outer, REFIID iid, void** out) override {
        *out = nullptr;
        if (outer) return CLASS_E_NOAGGREGATION;
        IClassFactory* real = nullptr;
        HRESULT hr = RealFactory(clsid, &real);
        if (FAILED(hr)) return hr;
        IFileDialog* inner = nullptr;
        hr = real->CreateInstance(nullptr, IID_PPV_ARGS(&inner));
        real->Release();
        if (FAILED(hr)) return hr;
        if (!Allowed()) { // not listed, or Files is off: the original, straight
            hr = inner->QueryInterface(iid, out);
            inner->Release();
            return hr;
        }
        auto* wrap = new Wrap(clsid == kSave, inner);
        hr = wrap->QueryInterface(iid, out);
        wrap->Release();
        return hr;
    }
    STDMETHODIMP LockServer(BOOL) override { return S_OK; }
};

} // namespace

extern "C" HRESULT __stdcall DllGetClassObject(REFCLSID clsid, REFIID iid, void** out) {
    if (clsid != kOpen && clsid != kSave) return CLASS_E_CLASSNOTAVAILABLE;
    auto* factory = new Factory(clsid);
    const HRESULT hr = factory->QueryInterface(iid, out);
    factory->Release();
    return hr;
}

extern "C" HRESULT __stdcall DllCanUnloadNow() { return S_FALSE; } // stays loaded: safer

BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        gSelf = instance;
        DisableThreadLibraryCalls(instance);
    }
    return TRUE;
}

#pragma comment(linker, "/EXPORT:DllGetClassObject,PRIVATE")
#pragma comment(linker, "/EXPORT:DllCanUnloadNow,PRIVATE")
