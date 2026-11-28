#include "platform/file_ops.h"

#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <wrl/client.h>

#include "core/i18n.h"
#include "platform/known_folders.h"

namespace bruma::platform {
using core::i18n::Tr;
using core::i18n::TrN;
using core::i18n::Format;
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
    return out.empty() ? Tr(L"Windows could not complete that") : out;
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
        r.error = Tr(L"Cancelled");
        return r;
    }
    if (FAILED(hr)) return Failed(hr, Describe(hr));
    BOOL aborted = FALSE;
    op->GetAnyOperationsAborted(&aborted);
    if (aborted) {
        OpResult r;
        r.cancelled = true;
        r.error = Tr(L"Cancelled");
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
    std::vector<std::wstring> keep = ProtectedFolders();
    const std::size_t listed = keep.size();
    for (std::size_t i = 0; i < listed; ++i) keep.push_back(CanonicalPath(keep[i])); // a junction in the list counts too
    for (const std::wstring& p : paths) {
        // Both spellings: what was typed and where it really leads ("..", "C:/x", 8.3 names, junctions).
        if (core::IsProtectedFolder(p, keep) || core::IsProtectedFolder(CanonicalPath(p), keep)) return Failed(E_ACCESSDENIED, Tr(L"That folder is protected: it cannot be moved, renamed or deleted"));
    }
    return Succeeded();
}

} // namespace

std::wstring StripExtendedPrefix(const std::wstring& p) {
    if (p.rfind(L"\\\\?\\UNC\\", 0) == 0) return L"\\\\" + p.substr(8);
    if (p.rfind(L"\\\\?\\", 0) == 0) return p.substr(4);
    return p;
}

std::wstring TrimTrailingSlash(std::wstring p) {
    while (p.size() > 3 && p.back() == L'\\') p.pop_back();
    return p;
}

std::wstring CanonicalPath(const std::wstring& path) {
    if (path.empty()) return path;
    const std::wstring plain = StripExtendedPrefix(path);
    DWORD n = GetFullPathNameW(plain.c_str(), 0, nullptr, nullptr);
    if (n == 0) return TrimTrailingSlash(plain);
    std::wstring full(n, L'\0');
    n = GetFullPathNameW(plain.c_str(), n, full.data(), nullptr);
    full.resize(n);
    full = TrimTrailingSlash(full);
    if (Exists(full)) {
        // The file system's own answer: junctions, symbolic links and short names resolved.
        HANDLE handle = CreateFileW(full.c_str(), 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
                                    FILE_FLAG_BACKUP_SEMANTICS, nullptr);
        if (handle != INVALID_HANDLE_VALUE) {
            std::wstring final(1024, L'\0');
            DWORD length = GetFinalPathNameByHandleW(handle, final.data(), static_cast<DWORD>(final.size()), VOLUME_NAME_DOS);
            if (length > final.size()) {
                final.resize(length);
                length = GetFinalPathNameByHandleW(handle, final.data(), static_cast<DWORD>(final.size()), VOLUME_NAME_DOS);
            }
            CloseHandle(handle);
            if (length > 0 && length <= final.size()) {
                final.resize(length);
                return TrimTrailingSlash(StripExtendedPrefix(final));
            }
        }
        return full;
    }
    const std::wstring parent = FolderOf(full);
    if (parent.empty() || parent == full) return full;
    return Join(CanonicalPath(parent), full.substr(full.find_last_of(L'\\') + 1));
}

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
    if (!IsDirectory(destDir)) return Failed(HRESULT_FROM_WIN32(ERROR_PATH_NOT_FOUND), Tr(L"The destination folder is not there any more"));
    const std::wstring dest = CanonicalPath(destDir);

    // Everything is checked before anything is touched, so a refusal never leaves half a job done.
    std::vector<std::wstring> sources, overwritten;
    for (const core::PlannedItem& item : items) {
        if (!Exists(item.source)) return Failed(HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND), Format(Tr(L"\"{0}\" is not there any more"), {item.source.substr(item.source.find_last_of(L'\\') + 1)}));
        sources.push_back(item.source);
        const std::wstring from = CanonicalPath(item.source);
        const std::wstring to = Join(dest, item.destName);
        if (IsDirectory(item.source) && core::IsInsideFolder(dest, from)) {
            return Failed(E_INVALIDARG, Tr(L"A folder cannot be put inside itself"));
        }
        if (item.replace) {
            // Replacing an item with itself, or with a folder that contains it, would lose it, however
            // the paths are spelled.
            if (core::IsInsideFolder(from, CanonicalPath(to))) return Failed(E_INVALIDARG, Tr(L"An item cannot replace itself or a folder that contains it"));
            overwritten.push_back(to);
        }
    }
    if (kind == core::TransferKind::Move) {
        if (const OpResult guard = Protected(sources); !guard.ok) return guard;
    }
    // A replace merges into or overwrites the target: a protected folder is no more fair game there
    // than as a source.
    if (const OpResult guard = Protected(overwritten); !guard.ok) return guard;
    const ComPtr<IShellItem> target = ItemAt(destDir);
    if (!target) return Failed(E_FAIL, Tr(L"The destination folder could not be opened"));

    // Two runs: what may overwrite (so Windows asks nothing) and what must not (so, if a name was
    // taken since the plan was made, Windows keeps both instead of replacing). Both are built, and
    // so checked, before the first one runs.
    struct Batch {
        ComPtr<IFileOperation> op;
        std::size_t count = 0;
    } batches[2];
    for (const bool replace : {false, true}) {
        Batch& batch = batches[replace ? 1 : 0];
        batch.op = NewOperation(replace ? FOF_NOCONFIRMATION : FOF_RENAMEONCOLLISION | FOF_NOCONFIRMMKDIR, options);
        if (!batch.op) return Failed(E_FAIL, Tr(L"Windows could not start the file operation"));
        for (const core::PlannedItem& item : items) {
            if (item.replace != replace) continue;
            const ComPtr<IShellItem> source = ItemAt(item.source);
            if (!source) return Failed(E_FAIL, Format(Tr(L"\"{0}\" could not be opened"), {item.destName}));
            const HRESULT hr = kind == core::TransferKind::Copy ? batch.op->CopyItem(source.Get(), target.Get(), item.destName.c_str(), nullptr)
                                                                : batch.op->MoveItem(source.Get(), target.Get(), item.destName.c_str(), nullptr);
            if (FAILED(hr)) return Failed(hr, Describe(hr));
            ++batch.count;
        }
    }
    std::size_t done = 0;
    for (Batch& batch : batches) {
        if (batch.count == 0) continue;
        OpResult result = Perform(batch.op.Get());
        if (!result.ok) {
            result.done = done;
            if (done > 0) result.error += L" (" + TrN(static_cast<long long>(done), L"{0} item was already done|{0} items were already done") + L")";
            return result;
        }
        done += batch.count;
    }
    OpResult ok = Succeeded();
    ok.done = done;
    return ok;
}

OpResult TrashItems(const std::vector<std::wstring>& paths, const OpOptions& options) {
    if (paths.empty()) return Succeeded();
    if (const OpResult guard = Protected(paths); !guard.ok) return guard;
    // FOF_NOCONFIRMATION is left out on purpose: it would turn "too big for the Recycle Bin" into a
    // silent permanent delete. FOFX_RECYCLEONDELETE keeps the question when the bin cannot take it.
    OpOptions shown = options;
    const ComPtr<IFileOperation> op = NewOperation(FOF_ALLOWUNDO | FOFX_RECYCLEONDELETE, shown);
    if (!op) return Failed(E_FAIL, Tr(L"Windows could not start the file operation"));
    for (const std::wstring& path : paths) {
        const ComPtr<IShellItem> item = ItemAt(path);
        if (!item) return Failed(HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND), Format(Tr(L"\"{0}\" is not there any more"), {path.substr(path.find_last_of(L'\\') + 1)}));
        const HRESULT hr = op->DeleteItem(item.Get(), nullptr);
        if (FAILED(hr)) return Failed(hr, Describe(hr));
    }
    return Perform(op.Get());
}

OpResult DeleteItemsPermanently(const std::vector<std::wstring>& paths, const OpOptions& options) {
    if (paths.empty()) return Succeeded();
    if (const OpResult guard = Protected(paths); !guard.ok) return guard;
    const ComPtr<IFileOperation> op = NewOperation(options.unattended ? FOF_NOCONFIRMATION : 0, options);
    if (!op) return Failed(E_FAIL, Tr(L"Windows could not start the file operation"));
    for (const std::wstring& path : paths) {
        const ComPtr<IShellItem> item = ItemAt(path);
        if (!item) return Failed(HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND), Format(Tr(L"\"{0}\" is not there any more"), {path.substr(path.find_last_of(L'\\') + 1)}));
        const HRESULT hr = op->DeleteItem(item.Get(), nullptr);
        if (FAILED(hr)) return Failed(hr, Describe(hr));
    }
    return Perform(op.Get());
}

OpResult RenameItem(const std::wstring& path, const std::wstring& newName, const OpOptions& options) {
    if (const std::wstring problem = core::NameProblem(newName); !problem.empty()) return Failed(E_INVALIDARG, problem);
    if (!Exists(path)) return Failed(HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND), Tr(L"That item is not there any more"));
    if (const OpResult guard = Protected({path}); !guard.ok) return guard;
    const std::wstring target = Join(FolderOf(path), newName);
    if (target == path) return Succeeded();
    // Another item with this name (ignoring case) is a clash; the same item with other letter case is a rename.
    if (Exists(target) && _wcsicmp(target.c_str(), path.c_str()) != 0) {
        return Failed(HRESULT_FROM_WIN32(ERROR_ALREADY_EXISTS), Format(Tr(L"There is already an item named \"{0}\" here"), {newName}));
    }
    const ComPtr<IFileOperation> op = NewOperation(FOF_NOERRORUI | FOF_SILENT, options);
    const ComPtr<IShellItem> item = ItemAt(path);
    if (!op || !item) return Failed(E_FAIL, Tr(L"Windows could not start the file operation"));
    const HRESULT hr = op->RenameItem(item.Get(), newName.c_str(), nullptr);
    if (FAILED(hr)) return Failed(hr, Describe(hr));
    return Perform(op.Get());
}

OpResult CreateFolder(const std::wstring& parent, const std::wstring& name) {
    if (!IsDirectory(parent)) return Failed(HRESULT_FROM_WIN32(ERROR_PATH_NOT_FOUND), Tr(L"That folder is not there any more"));
    if (const std::wstring problem = core::NameProblem(name); !problem.empty()) return Failed(E_INVALIDARG, problem);
    if (!CreateDirectoryW(Join(parent, name).c_str(), nullptr)) {
        const DWORD error = GetLastError();
        return Failed(HRESULT_FROM_WIN32(error), error == ERROR_ALREADY_EXISTS ? Format(Tr(L"There is already an item named \"{0}\" here"), {name}) : Describe(HRESULT_FROM_WIN32(error)));
    }
    return Succeeded();
}

OpResult CreateEmptyFile(const std::wstring& parent, const std::wstring& name) {
    if (!IsDirectory(parent)) return Failed(HRESULT_FROM_WIN32(ERROR_PATH_NOT_FOUND), Tr(L"That folder is not there any more"));
    if (const std::wstring problem = core::NameProblem(name); !problem.empty()) return Failed(E_INVALIDARG, problem);
    // CREATE_NEW: an existing file is never opened, let alone truncated.
    HANDLE file = CreateFileW(Join(parent, name).c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        const DWORD error = GetLastError();
        return Failed(HRESULT_FROM_WIN32(error), error == ERROR_FILE_EXISTS || error == ERROR_ALREADY_EXISTS ? Format(Tr(L"There is already an item named \"{0}\" here"), {name}) : Describe(HRESULT_FROM_WIN32(error)));
    }
    CloseHandle(file);
    return Succeeded();
}

} // namespace bruma::platform
