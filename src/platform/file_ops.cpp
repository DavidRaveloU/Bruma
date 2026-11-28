#include "platform/file_ops.h"

#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <wrl/client.h>

#include "platform/known_folders.h"

namespace bruma::platform {
namespace {

using Microsoft::WRL::ComPtr;

std::vector<std::wstring>& ExtraProtected() {
    static std::vector<std::wstring> extra;
    return extra;
}

OpResult Failed(long hr, std::wstring error) {
    OpResult r;
    r.hr = hr;
    r.error = std::move(error);
    return r;
}

OpResult Succeeded() {
    OpResult r;
    r.ok = true;
    return r;
}

// The system's own words for an error, when it has some ("The process cannot access the file...").
std::wstring Describe(long hr) {
    const unsigned long code = (static_cast<unsigned long>(hr) >> 16) == 0x8007 ? (static_cast<unsigned long>(hr) & 0xFFFF)
                                                                                  : static_cast<unsigned long>(hr);
    wchar_t text[512]{};
    const DWORD n = FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, nullptr, code, 0, text, 512, nullptr);
    std::wstring out(text, n);
    while (!out.empty() && (out.back() == L'\r' || out.back() == L'\n' || out.back() == L' ')) out.pop_back();
    return out.empty() ? L"Windows could not complete that" : out;
}

bool Exists(const std::wstring& path) { return GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES; }

bool IsDirectory(const std::wstring& path) {
    const DWORD a = GetFileAttributesW(path.c_str());
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
}

std::wstring FolderOf(const std::wstring& path) {
    const std::size_t slash = path.find_last_of(L'\\');
    return slash == std::wstring::npos ? std::wstring() : path.substr(0, slash);
}

std::wstring Join(const std::wstring& folder, const std::wstring& name) {
    return (folder.empty() || folder.back() == L'\\') ? folder + name : folder + L"\\" + name;
}

ComPtr<IShellItem> ItemAt(const std::wstring& path) {
    ComPtr<IShellItem> item;
    if (FAILED(SHCreateItemFromParsingName(path.c_str(), nullptr, IID_PPV_ARGS(&item)))) return nullptr;
    return item;
}

// Runs a prepared operation and reads how it ended.
OpResult Perform(IFileOperation* op) {
    const HRESULT hr = op->PerformOperations();
    if (hr == HRESULT_FROM_WIN32(ERROR_CANCELLED)) {
        OpResult r;
        r.cancelled = true;
        r.hr = hr;
        r.error = L"Cancelled";
        return r;
    }
    if (FAILED(hr)) return Failed(hr, Describe(hr));
    BOOL aborted = FALSE;
    op->GetAnyOperationsAborted(&aborted);
    if (aborted) {
        OpResult r;
        r.cancelled = true;
        r.error = L"Cancelled";
        return r;
    }
    return Succeeded();
}

ComPtr<IFileOperation> NewOperation(DWORD flags, const OpOptions& options) {
    ComPtr<IFileOperation> op;
    if (FAILED(CoCreateInstance(CLSID_FileOperation, nullptr, CLSCTX_ALL, IID_PPV_ARGS(&op)))) return nullptr;
    if (options.unattended) flags |= FOF_SILENT | FOF_NOERRORUI;
    op->SetOperationFlags(flags);
    if (options.owner) op->SetOwnerWindow(options.owner);
    return op;
}

OpResult Protected(const std::vector<std::wstring>& paths) {
    const std::vector<std::wstring> keep = ProtectedFolders();
    for (const std::wstring& p : paths) {
        if (core::IsProtectedFolder(p, keep)) return Failed(E_ACCESSDENIED, L"That folder is protected: it cannot be moved, renamed or deleted");
    }
    return Succeeded();
}

} // namespace

std::vector<std::wstring> ProtectedFolders() {
    std::vector<std::wstring> out;
    wchar_t buffer[MAX_PATH]{};
    if (GetWindowsDirectoryW(buffer, MAX_PATH)) out.push_back(buffer);
    for (const wchar_t* variable : {L"ProgramFiles", L"ProgramFiles(x86)", L"ProgramData"}) {
        const std::wstring value = Environment(variable);
        if (!value.empty()) out.push_back(value);
    }
    const std::wstring home = HomeFolder();
    if (!home.empty()) {
        out.push_back(home);
        out.push_back(FolderOf(home)); // "C:\Users"
    }
    for (const Place& place : KnownFolders()) out.push_back(place.path); // Desktop, Documents, Downloads ...
    for (const std::wstring& extra : ExtraProtected()) out.push_back(extra);
    return out;
}

void AddProtectedFolder(const std::wstring& path) { ExtraProtected().push_back(path); }

OpResult TransferItems(core::TransferKind kind, const std::vector<core::PlannedItem>& items, const std::wstring& destDir,
                       const OpOptions& options) {
    if (items.empty()) return Succeeded();
    if (!IsDirectory(destDir)) return Failed(HRESULT_FROM_WIN32(ERROR_PATH_NOT_FOUND), L"The destination folder is not there any more");
    std::vector<std::wstring> sources;
    for (const core::PlannedItem& item : items) {
        if (!Exists(item.source)) return Failed(HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND), L"\"" + item.source.substr(item.source.find_last_of(L'\\') + 1) + L"\" is not there any more");
        sources.push_back(item.source);
    }
    if (kind == core::TransferKind::Move) {
        if (const OpResult guard = Protected(sources); !guard.ok) return guard;
    }
    const ComPtr<IShellItem> dest = ItemAt(destDir);
    if (!dest) return Failed(E_FAIL, L"The destination folder could not be opened");

    // Two runs: what may overwrite (so Windows asks nothing) and what must not (so, if a name was
    // taken since the plan was made, Windows keeps both instead of replacing).
    for (const bool replace : {false, true}) {
        const ComPtr<IFileOperation> op =
            NewOperation(replace ? FOF_NOCONFIRMATION : FOF_RENAMEONCOLLISION | FOF_NOCONFIRMMKDIR, options);
        if (!op) return Failed(E_FAIL, L"Windows could not start the file operation");
        bool any = false;
        for (const core::PlannedItem& item : items) {
            if (item.replace != replace) continue;
            const ComPtr<IShellItem> source = ItemAt(item.source);
            if (!source) return Failed(E_FAIL, L"\"" + item.destName + L"\" could not be opened");
            const HRESULT hr = kind == core::TransferKind::Copy ? op->CopyItem(source.Get(), dest.Get(), item.destName.c_str(), nullptr)
                                                                : op->MoveItem(source.Get(), dest.Get(), item.destName.c_str(), nullptr);
            if (FAILED(hr)) return Failed(hr, Describe(hr));
            any = true;
        }
        if (!any) continue;
        const OpResult result = Perform(op.Get());
        if (!result.ok) return result;
    }
    return Succeeded();
}

OpResult TrashItems(const std::vector<std::wstring>& paths, const OpOptions& options) {
    if (paths.empty()) return Succeeded();
    if (const OpResult guard = Protected(paths); !guard.ok) return guard;
    // FOF_NOCONFIRMATION is left out on purpose: it would turn "too big for the Recycle Bin" into a
    // silent permanent delete. FOFX_RECYCLEONDELETE keeps the question when the bin cannot take it.
    OpOptions shown = options;
    const ComPtr<IFileOperation> op = NewOperation(FOF_ALLOWUNDO | FOFX_RECYCLEONDELETE, shown);
    if (!op) return Failed(E_FAIL, L"Windows could not start the file operation");
    for (const std::wstring& path : paths) {
        const ComPtr<IShellItem> item = ItemAt(path);
        if (!item) return Failed(HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND), L"\"" + path.substr(path.find_last_of(L'\\') + 1) + L"\" is not there any more");
        const HRESULT hr = op->DeleteItem(item.Get(), nullptr);
        if (FAILED(hr)) return Failed(hr, Describe(hr));
    }
    return Perform(op.Get());
}

OpResult DeleteItemsPermanently(const std::vector<std::wstring>& paths, const OpOptions& options) {
    if (paths.empty()) return Succeeded();
    if (const OpResult guard = Protected(paths); !guard.ok) return guard;
    const ComPtr<IFileOperation> op = NewOperation(options.unattended ? FOF_NOCONFIRMATION : 0, options);
    if (!op) return Failed(E_FAIL, L"Windows could not start the file operation");
    for (const std::wstring& path : paths) {
        const ComPtr<IShellItem> item = ItemAt(path);
        if (!item) return Failed(HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND), L"\"" + path.substr(path.find_last_of(L'\\') + 1) + L"\" is not there any more");
        const HRESULT hr = op->DeleteItem(item.Get(), nullptr);
        if (FAILED(hr)) return Failed(hr, Describe(hr));
    }
    return Perform(op.Get());
}

OpResult RenameItem(const std::wstring& path, const std::wstring& newName, const OpOptions& options) {
    if (const std::wstring problem = core::NameProblem(newName); !problem.empty()) return Failed(E_INVALIDARG, problem);
    if (!Exists(path)) return Failed(HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND), L"That item is not there any more");
    if (const OpResult guard = Protected({path}); !guard.ok) return guard;
    const std::wstring target = Join(FolderOf(path), newName);
    if (target == path) return Succeeded();
    // Another item with this name (ignoring case) is a clash; the same item with other letter case is a rename.
    if (Exists(target) && _wcsicmp(target.c_str(), path.c_str()) != 0) {
        return Failed(HRESULT_FROM_WIN32(ERROR_ALREADY_EXISTS), L"There is already an item named \"" + newName + L"\" here");
    }
    const ComPtr<IFileOperation> op = NewOperation(FOF_NOERRORUI | FOF_SILENT, options);
    const ComPtr<IShellItem> item = ItemAt(path);
    if (!op || !item) return Failed(E_FAIL, L"Windows could not start the file operation");
    const HRESULT hr = op->RenameItem(item.Get(), newName.c_str(), nullptr);
    if (FAILED(hr)) return Failed(hr, Describe(hr));
    return Perform(op.Get());
}

OpResult CreateFolder(const std::wstring& parent, const std::wstring& name) {
    if (const std::wstring problem = core::NameProblem(name); !problem.empty()) return Failed(E_INVALIDARG, problem);
    if (!CreateDirectoryW(Join(parent, name).c_str(), nullptr)) {
        const DWORD error = GetLastError();
        return Failed(HRESULT_FROM_WIN32(error), error == ERROR_ALREADY_EXISTS ? L"There is already an item named \"" + name + L"\" here" : Describe(HRESULT_FROM_WIN32(error)));
    }
    return Succeeded();
}

OpResult CreateEmptyFile(const std::wstring& parent, const std::wstring& name) {
    if (const std::wstring problem = core::NameProblem(name); !problem.empty()) return Failed(E_INVALIDARG, problem);
    // CREATE_NEW: an existing file is never opened, let alone truncated.
    HANDLE file = CreateFileW(Join(parent, name).c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        const DWORD error = GetLastError();
        return Failed(HRESULT_FROM_WIN32(error), error == ERROR_FILE_EXISTS || error == ERROR_ALREADY_EXISTS ? L"There is already an item named \"" + name + L"\" here" : Describe(HRESULT_FROM_WIN32(error)));
    }
    CloseHandle(file);
    return Succeeded();
}

} // namespace bruma::platform
