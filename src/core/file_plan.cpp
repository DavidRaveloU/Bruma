#include "core/file_plan.h"

#include <algorithm>
#include <cwctype>

#include "core/i18n.h"

namespace bruma::core {
using i18n::Tr;
namespace {

std::wstring Lower(std::wstring s) {
    for (wchar_t& c : s) c = static_cast<wchar_t>(std::towlower(c));
    return s;
}

bool EqualNoCase(const std::wstring& a, const std::wstring& b) { return Lower(a) == Lower(b); }

std::wstring TrimSlashes(std::wstring path) {
    while (path.size() > 3 && (path.back() == L'\\' || path.back() == L'/')) path.pop_back();
    return path;
}

std::wstring LeafOf(const std::wstring& path) {
    const std::wstring p = TrimSlashes(path);
    const std::size_t slash = p.find_last_of(L'\\');
    return slash == std::wstring::npos ? p : p.substr(slash + 1);
}

std::wstring FolderOf(const std::wstring& path) {
    const std::wstring p = TrimSlashes(path);
    const std::size_t slash = p.find_last_of(L'\\');
    return slash == std::wstring::npos ? std::wstring() : p.substr(0, slash);
}

std::wstring WithSlash(std::wstring folder) {
    if (folder.empty() || folder.back() != L'\\') folder += L'\\';
    return folder;
}

// True when `path` is `folder` or lies below it.
bool IsInside(const std::wstring& path, const std::wstring& folder) {
    const std::wstring p = Lower(WithSlash(TrimSlashes(path))), f = Lower(WithSlash(TrimSlashes(folder)));
    return p.compare(0, f.size(), f) == 0;
}

bool IsDeviceName(const std::wstring& name) {
    const std::size_t dot = name.find(L'.');
    const std::wstring stem = Lower(name.substr(0, dot));
    if (stem == L"con" || stem == L"prn" || stem == L"aux" || stem == L"nul") return true;
    return stem.size() == 4 && (stem.rfind(L"com", 0) == 0 || stem.rfind(L"lpt", 0) == 0) && stem[3] >= L'1' && stem[3] <= L'9';
}

} // namespace

std::wstring NameProblem(const std::wstring& name) {
    if (std::all_of(name.begin(), name.end(), [](wchar_t c) { return c == L' '; })) return Tr(L"A name cannot be empty");
    if (name.size() > 255) return Tr(L"That name is too long");
    for (wchar_t c : name) {
        if (c < 32 || std::wstring(L"<>:\"/\\|?*").find(c) != std::wstring::npos) {
            return Tr(L"A name cannot contain any of these characters: \\ / : * ? \" < > |");
        }
    }
    if (name.back() == L' ' || name.back() == L'.') return Tr(L"A name cannot end with a space or a dot");
    if (IsDeviceName(name)) return Tr(L"Windows reserves that name");
    return {};
}

bool IsProtectedFolder(const std::wstring& path, const std::vector<std::wstring>& protectedFolders) {
    const std::wstring p = Lower(TrimSlashes(path));
    if (p.empty()) return false;
    if (p.size() <= 3 && p.size() >= 2 && p[1] == L':') return true; // "c:" or "c:\\"
    if (p.rfind(L"\\\\", 0) == 0) { // a share root has no separator after "\\\\server\\share"
        const std::size_t server = p.find(L'\\', 2);
        if (server == std::wstring::npos || p.find(L'\\', server + 1) == std::wstring::npos) return true;
    }
    for (const std::wstring& f : protectedFolders) {
        if (!f.empty() && Lower(TrimSlashes(f)) == p) return true;
    }
    return false;
}

bool IsInsideFolder(const std::wstring& path, const std::wstring& folder) { return IsInside(path, folder); }

bool SameVolume(const std::wstring& a, const std::wstring& b) {
    const auto volumeOf = [](const std::wstring& p) {
        std::wstring v = Lower(p);
        if (v.size() >= 2 && v[1] == L':') return v.substr(0, 2);
        if (v.rfind(L"\\\\", 0) == 0) { // \\server\share
            const std::size_t server = v.find(L'\\', 2);
            if (server == std::wstring::npos) return std::wstring();
            const std::size_t share = v.find(L'\\', server + 1);
            return v.substr(0, share == std::wstring::npos ? v.size() : share);
        }
        return std::wstring();
    };
    const std::wstring va = volumeOf(a), vb = volumeOf(b);
    return !va.empty() && va == vb;
}

DropOp ChooseDropOp(bool ctrl, bool shift, bool sameVolume, bool canCopy, bool canMove) {
    DropOp wanted = sameVolume ? DropOp::Move : DropOp::Copy;
    if (ctrl) wanted = DropOp::Copy;
    else if (shift) wanted = DropOp::Move;
    if (wanted == DropOp::Move && canMove) return DropOp::Move;
    if (wanted == DropOp::Copy && canCopy) return DropOp::Copy;
    if (canCopy) return DropOp::Copy; // the source does not allow what was asked: take what it does
    if (canMove) return DropOp::Move;
    return DropOp::None;
}

std::size_t StemLength(const std::wstring& name, bool dir) {
    if (dir) return name.size();
    const std::size_t dot = name.rfind(L'.');
    if (dot == std::wstring::npos || dot == 0 || dot + 1 == name.size()) return name.size();
    return dot;
}

std::wstring UniqueName(const std::wstring& name, bool dir, const std::function<bool(const std::wstring&)>& taken) {
    if (!taken(name)) return name;
    const std::size_t stem = StemLength(name, dir);
    const std::wstring base = name.substr(0, stem), ext = name.substr(stem);
    for (int n = 2; n < 10000; ++n) {
        const std::wstring candidate = base + L" (" + std::to_wstring(n) + L")" + ext;
        if (!taken(candidate)) return candidate;
    }
    return name; // shortcut: ten thousand copies of one name in one folder is not a case worth a longer search
}

TransferPlan PlanTransfer(TransferKind kind, const std::vector<TransferSource>& sources, const std::wstring& destDir,
                          Conflict policy, const std::function<bool(const std::wstring&)>& exists) {
    TransferPlan plan;
    if (destDir.empty()) {
        plan.error = Tr(L"Choose a folder to put the items in");
        return plan;
    }
    for (const TransferSource& s : sources) {
        if (s.dir && IsInside(destDir, s.path)) {
            plan.error = Tr(L"A folder cannot be put inside itself");
            return plan;
        }
    }

    const std::wstring folder = WithSlash(TrimSlashes(destDir));
    std::vector<std::wstring> planned; // names this plan already gives out, lower case
    const auto isTaken = [&](const std::wstring& name) {
        return exists(folder + name) || std::find(planned.begin(), planned.end(), Lower(name)) != planned.end();
    };

    for (const TransferSource& s : sources) {
        const std::wstring leaf = LeafOf(s.path);
        const bool sameFolder = EqualNoCase(WithSlash(FolderOf(s.path)), folder); // "D:" and "D:\" are one folder
        if (sameFolder && kind == TransferKind::Move) {
            plan.skipped.push_back(s.path);
            continue;
        }
        if (sameFolder) { // a copy next to its original: a duplicate, never an overwrite
            const std::wstring name = UniqueName(leaf, s.dir, isTaken);
            planned.push_back(Lower(name));
            plan.items.push_back({s.path, name, false});
            continue;
        }
        const bool onDisk = exists(folder + leaf);
        const bool alsoPlanned = std::find(planned.begin(), planned.end(), Lower(leaf)) != planned.end();
        if (!onDisk && !alsoPlanned) {
            planned.push_back(Lower(leaf));
            plan.items.push_back({s.path, leaf, false});
            continue;
        }
        switch (policy) {
        case Conflict::Ask: plan.conflicts.push_back(s.path); break;
        case Conflict::Skip: plan.skipped.push_back(s.path); break;
        case Conflict::KeepBoth: {
            const std::wstring name = UniqueName(leaf, s.dir, isTaken);
            planned.push_back(Lower(name));
            plan.items.push_back({s.path, name, false});
            break;
        }
        case Conflict::Replace:
            // Overwriting what an earlier item of this same plan just put there would lose that item.
            if (alsoPlanned) {
                plan.skipped.push_back(s.path);
            } else {
                planned.push_back(Lower(leaf));
                plan.items.push_back({s.path, leaf, true});
            }
            break;
        }
    }
    return plan;
}

} // namespace bruma::core
