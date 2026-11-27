#include <windows.h>
#include <commctrl.h>
#include <commoncontrols.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <algorithm>
#include <cwctype>
#include <vector>

#include "core/app_meta.h"
#include "platform/app_index.h"

// The icon of one app, from wherever it is to be had. The shell's own image (IShellItemImageFactory)
// is right for most programs but fails for system tools, for shortcuts an installer advertised and
// for shortcuts whose icon lives in an installer cache, and it often hands a Store app the generic
// document icon; so each kind of app has a chain of sources, and a source only counts when it draws
// something visible.
namespace bruma::platform {

namespace {

using Microsoft::WRL::ComPtr;

constexpr int kAsk = 256; // asked of every source: the card scales it down smoothly, which keeps edges clean
constexpr int kMaxSide = 4096;

struct Pix {
    int w = 0;
    int h = 0;
    std::vector<unsigned char> bgra; // premultiplied
    bool Ok() const { return w > 0 && h > 0 && bgra.size() == static_cast<size_t>(w) * h * 4; }
};

// An icon with next to nothing drawn is a blank or a placeholder, not an answer.
bool HasVisiblePixels(const Pix& p) {
    if (!p.Ok()) return false;
    size_t visible = 0;
    for (size_t i = 3; i < p.bgra.size(); i += 4) visible += p.bgra[i] > 24;
    return visible * 50 >= static_cast<size_t>(p.w) * p.h; // at least 2 %
}

// A bitmap's pixels as 32-bit top-down BGRA, untouched.
Pix ReadBits(HBITMAP bitmap) {
    Pix out;
    BITMAP info{};
    if (!bitmap || GetObjectW(bitmap, sizeof(info), &info) == 0) return out;
    if (info.bmWidth <= 0 || info.bmHeight <= 0 || info.bmWidth > kMaxSide || info.bmHeight > kMaxSide) return out;
    BITMAPINFO header{};
    header.bmiHeader.biSize = sizeof(header.bmiHeader);
    header.bmiHeader.biWidth = info.bmWidth;
    header.bmiHeader.biHeight = -info.bmHeight;
    header.bmiHeader.biPlanes = 1;
    header.bmiHeader.biBitCount = 32;
    header.bmiHeader.biCompression = BI_RGB;
    out.w = info.bmWidth;
    out.h = info.bmHeight;
    out.bgra.resize(static_cast<size_t>(out.w) * out.h * 4);
    HDC dc = GetDC(nullptr);
    const int rows = GetDIBits(dc, bitmap, 0, static_cast<UINT>(out.h), out.bgra.data(), &header, DIB_RGB_COLORS);
    ReleaseDC(nullptr, dc);
    if (rows == 0) return Pix{};
    return out;
}

// The shell draws into a bitmap whose alpha is not always meaningful: none at all (opaque), straight
// rather than premultiplied, or with a faint frame.
Pix FromShellBitmap(HBITMAP bitmap) {
    Pix p = ReadBits(bitmap);
    if (!p.Ok()) return p;
    bool anyAlpha = false;
    for (size_t i = 3; i < p.bgra.size() && !anyAlpha; i += 4) anyAlpha = p.bgra[i] != 0;
    if (!anyAlpha) {
        for (size_t i = 3; i < p.bgra.size(); i += 4) p.bgra[i] = 255;
    }
    if (p.w == p.h) NormaliseIconAlpha(p.bgra, p.w);
    return p;
}

// An HICON's pixels. A modern icon carries straight alpha; an old one has none and a separate mask.
Pix FromIcon(HICON icon) {
    Pix p;
    ICONINFO info{};
    if (!icon || !GetIconInfo(icon, &info)) return p;
    p = ReadBits(info.hbmColor);
    if (p.Ok()) {
        bool anyAlpha = false;
        for (size_t i = 3; i < p.bgra.size() && !anyAlpha; i += 4) anyAlpha = p.bgra[i] != 0;
        if (anyAlpha) {
            for (size_t i = 0; i < p.bgra.size(); i += 4) {
                const unsigned a = p.bgra[i + 3];
                for (int c = 0; c < 3; ++c) p.bgra[i + c] = static_cast<unsigned char>((p.bgra[i + c] * a + 127) / 255);
            }
        } else {
            const Pix mask = ReadBits(info.hbmMask);
            const bool sameSize = mask.Ok() && mask.w == p.w && mask.h == p.h;
            for (size_t i = 0; i < p.bgra.size(); i += 4) {
                const bool transparent = sameSize && mask.bgra[i] != 0;
                p.bgra[i + 3] = transparent ? 0 : 255;
                if (transparent) p.bgra[i] = p.bgra[i + 1] = p.bgra[i + 2] = 0;
            }
        }
    }
    if (info.hbmColor) DeleteObject(info.hbmColor);
    if (info.hbmMask) DeleteObject(info.hbmMask);
    return p;
}

// Centred on a transparent square, for the rare non-square image.
Pix Squared(Pix p) {
    if (!p.Ok() || p.w == p.h) return p;
    const int side = std::max(p.w, p.h);
    Pix out;
    out.w = out.h = side;
    out.bgra.assign(static_cast<size_t>(side) * side * 4, 0);
    const int left = (side - p.w) / 2;
    const int top = (side - p.h) / 2;
    for (int y = 0; y < p.h; ++y) {
        std::copy_n(p.bgra.begin() + static_cast<size_t>(y) * p.w * 4, static_cast<size_t>(p.w) * 4,
                    out.bgra.begin() + (static_cast<size_t>(y + top) * side + left) * 4);
    }
    return out;
}

ComPtr<IWICImagingFactory> Wic() {
    ComPtr<IWICImagingFactory> factory;
    CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory));
    return factory;
}

// Scales to `px` square with a good filter (Fant), which is what keeps a 256 px logo clean at 64.
Pix ResizeTo(const Pix& p, int px) {
    if (!p.Ok() || px <= 0) return Pix{};
    if (p.w == px && p.h == px) return p;
    const ComPtr<IWICImagingFactory> factory = Wic();
    ComPtr<IWICBitmap> source;
    ComPtr<IWICBitmapScaler> scaler;
    if (!factory ||
        FAILED(factory->CreateBitmapFromMemory(p.w, p.h, GUID_WICPixelFormat32bppPBGRA, p.w * 4,
                                               static_cast<UINT>(p.bgra.size()), const_cast<BYTE*>(p.bgra.data()), &source)) ||
        FAILED(factory->CreateBitmapScaler(&scaler)) ||
        FAILED(scaler->Initialize(source.Get(), px, px, WICBitmapInterpolationModeFant))) {
        return Pix{};
    }
    Pix out;
    out.w = out.h = px;
    out.bgra.resize(static_cast<size_t>(px) * px * 4);
    if (FAILED(scaler->CopyPixels(nullptr, px * 4, static_cast<UINT>(out.bgra.size()), out.bgra.data()))) return Pix{};
    return out;
}

Pix LoadImageFile(const std::wstring& path) {
    const ComPtr<IWICImagingFactory> factory = Wic();
    ComPtr<IWICBitmapDecoder> decoder;
    ComPtr<IWICBitmapFrameDecode> frame;
    ComPtr<IWICFormatConverter> converter;
    if (!factory ||
        FAILED(factory->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &decoder)) ||
        FAILED(decoder->GetFrame(0, &frame)) || FAILED(factory->CreateFormatConverter(&converter)) ||
        FAILED(converter->Initialize(frame.Get(), GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, nullptr, 0.0,
                                     WICBitmapPaletteTypeCustom))) {
        return Pix{};
    }
    UINT w = 0;
    UINT h = 0;
    if (FAILED(converter->GetSize(&w, &h)) || w == 0 || h == 0 || w > kMaxSide || h > kMaxSide) return Pix{};
    Pix out;
    out.w = static_cast<int>(w);
    out.h = static_cast<int>(h);
    out.bgra.resize(static_cast<size_t>(w) * h * 4);
    if (FAILED(converter->CopyPixels(nullptr, w * 4, static_cast<UINT>(out.bgra.size()), out.bgra.data()))) return Pix{};
    return out;
}

// ---------------------------------------------------------------- sources

// What the shell itself draws for the item.
Pix ShellImage(const std::wstring& parsing, SIIGBF flags) {
    ComPtr<IShellItemImageFactory> factory;
    if (FAILED(SHCreateItemFromParsingName(parsing.c_str(), nullptr, IID_PPV_ARGS(&factory)))) return Pix{};
    HBITMAP bitmap = nullptr;
    if (FAILED(factory->GetImage(SIZE{kAsk, kAsk}, flags, &bitmap)) || !bitmap) return Pix{};
    Pix p = Squared(FromShellBitmap(bitmap));
    DeleteObject(bitmap);
    return p;
}

// An icon stored in a file: an .ico, or index `index` of an exe/dll (negative: a resource id).
Pix FileIcon(const std::wstring& path, int index) {
    if (path.empty()) return Pix{};
    HICON icon = nullptr;
    UINT id = 0;
    const UINT got = PrivateExtractIconsW(path.c_str(), index, kAsk, kAsk, &icon, &id, 1, LR_DEFAULTCOLOR);
    if (got == 0 || got == static_cast<UINT>(-1) || !icon) return Pix{};
    Pix p = Squared(FromIcon(icon));
    DestroyIcon(icon);
    return p;
}

// The icon Explorer would show, from the system image list, biggest size first.
Pix SystemImageListIcon(const std::wstring& path, PCIDLIST_ABSOLUTE pidl) {
    SHFILEINFOW info{};
    const UINT flags = SHGFI_SYSICONINDEX;
    const bool ok = pidl ? SHGetFileInfoW(reinterpret_cast<LPCWSTR>(pidl), 0, &info, sizeof(info), flags | SHGFI_PIDL) != 0
                         : !path.empty() && SHGetFileInfoW(path.c_str(), 0, &info, sizeof(info), flags) != 0;
    if (!ok) return Pix{};
    for (const int size : {SHIL_JUMBO, SHIL_EXTRALARGE, SHIL_LARGE}) {
        ComPtr<IImageList> list;
        if (FAILED(SHGetImageList(size, IID_PPV_ARGS(&list)))) continue;
        HICON icon = nullptr;
        if (FAILED(list->GetIcon(info.iIcon, ILD_TRANSPARENT, &icon)) || !icon) continue;
        Pix p = Squared(FromIcon(icon));
        DestroyIcon(icon);
        if (HasVisiblePixels(p)) return p;
    }
    return Pix{};
}

// ---------------------------------------------------------------- Store apps

// The file in `dir` that is `stem` with the best qualifiers ("Logo.targetsize-256_altform-unplated.png"),
// or "". Qualifiers are not listed here: every file that starts with the stem is scored by name.
std::wstring BestVariant(const std::wstring& dir, const std::wstring& stem) {
    WIN32_FIND_DATAW data{};
    HANDLE find = FindFirstFileW((dir + L"\\" + stem + L"*").c_str(), &data);
    if (find == INVALID_HANDLE_VALUE) return {};
    std::wstring best;
    int bestScore = -1;
    do {
        if (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
        const std::wstring name = data.cFileName;
        if (name.size() <= stem.size() || _wcsnicmp(name.c_str(), stem.c_str(), stem.size()) != 0) continue;
        if (name[stem.size()] != L'.' && name[stem.size()] != L'_') continue; // "Logo2.png" is another asset
        const int score = core::LogoNameScore(name);
        if (score > bestScore || (score == bestScore && score >= 0 && name < best)) {
            bestScore = score;
            best = name;
        }
    } while (FindNextFileW(find, &data));
    FindClose(find);
    return bestScore >= 0 ? dir + L"\\" + best : std::wstring();
}

// A manifest's asset reference as a file in the package. Some packages keep the file at the root
// though the manifest says "Images\...", or the reverse, so the leaf name is tried in both places.
std::wstring ResolveAsset(const std::wstring& root, std::wstring ref) {
    if (ref.empty() || ref.find(L"..") != std::wstring::npos || ref.find(L':') != std::wstring::npos) return {};
    std::replace(ref.begin(), ref.end(), L'/', L'\\');
    while (!ref.empty() && ref.front() == L'\\') ref.erase(ref.begin());

    const size_t slash = ref.find_last_of(L'\\');
    const std::wstring leaf = slash == std::wstring::npos ? ref : ref.substr(slash + 1);
    std::vector<std::wstring> candidates{ref};
    if (slash == std::wstring::npos) candidates.push_back(L"Assets\\" + ref);
    else candidates.push_back(leaf);
    candidates.push_back(L"Assets\\" + leaf);

    for (const std::wstring& candidate : candidates) {
        const size_t cut = candidate.find_last_of(L'\\');
        const std::wstring folder = cut == std::wstring::npos ? root : root + L"\\" + candidate.substr(0, cut);
        const std::wstring file = cut == std::wstring::npos ? candidate : candidate.substr(cut + 1);
        const size_t dot = file.find_last_of(L'.');
        const std::wstring found = BestVariant(folder, dot == std::wstring::npos ? file : file.substr(0, dot));
        if (!found.empty()) return found;
    }
    return {};
}

// The logo the app's manifest names, read from the package folder. The shell's own image of a Store
// app depends on its tile cache, the session's DPI and whether it was ever launched, so the logo is
// read directly.
Pix PackagedLogo(const AppEntry& app) {
    if (app.installPath.empty()) return Pix{};
    const std::wstring xml = ReadPackageManifest(app.installPath);
    if (xml.empty()) return Pix{};
    const size_t bang = app.id.find(L'!');
    const core::ManifestVisuals visuals = core::ParseManifest(xml, bang == std::wstring::npos ? std::wstring() : app.id.substr(bang + 1));
    for (const std::wstring& ref : visuals.logos) {
        const std::wstring path = ResolveAsset(app.installPath, ref);
        if (path.empty()) continue;
        Pix p = Squared(LoadImageFile(path));
        if (HasVisiblePixels(p)) return p;
    }
    return Pix{};
}

PIDLIST_ABSOLUTE ItemPidl(const std::wstring& parsing) {
    PIDLIST_ABSOLUTE pidl = nullptr;
    if (FAILED(SHParseDisplayName(parsing.c_str(), nullptr, &pidl, 0, nullptr))) return nullptr;
    return pidl;
}

} // namespace

std::shared_ptr<const AppIconPixels> LoadAppIcon(const AppEntry& app, int px) {
    Pix best;
    if (app.packaged) {
        best = PackagedLogo(app);
        if (!HasVisiblePixels(best)) best = ShellImage(app.parsing, SIIGBF_RESIZETOFIT | SIIGBF_BIGGERSIZEOK);
        if (!HasVisiblePixels(best)) best = ShellImage(app.parsing, SIIGBF_ICONONLY | SIIGBF_BIGGERSIZEOK);
        if (!HasVisiblePixels(best)) {
            if (PIDLIST_ABSOLUTE pidl = ItemPidl(app.parsing)) {
                best = SystemImageListIcon({}, pidl);
                CoTaskMemFree(pidl);
            }
        }
    } else {
        // 1. The icon the shortcut declares: the only one some tools (.msc, iconless launchers) have.
        if (!app.iconPath.empty()) best = FileIcon(app.iconPath, app.iconIndex);
        // 2. A plain program (no arguments) knows its own icon best: the shell's 256 px image of some
        //    exes is a mostly empty plate, while the exe carries the real artwork.
        if (!HasVisiblePixels(best) && app.args.empty()) best = FileIcon(app.target, 0);
        // 3. The shell's image, unless it is blank.
        Pix shell;
        if (!HasVisiblePixels(best)) {
            shell = ShellImage(app.parsing, SIIGBF_ICONONLY | SIIGBF_BIGGERSIZEOK);
            if (HasVisiblePixels(shell)) best = shell;
        }
        // 4. When the shell fails (system tools, advertised shortcuts, icons in an installer cache):
        //    the program's own resources, then what Explorer would show.
        if (!HasVisiblePixels(best)) best = FileIcon(app.target, 0);
        if (!HasVisiblePixels(best)) best = SystemImageListIcon(app.target, nullptr);
        if (!HasVisiblePixels(best)) {
            if (PIDLIST_ABSOLUTE pidl = ItemPidl(app.parsing)) {
                best = SystemImageListIcon({}, pidl);
                CoTaskMemFree(pidl);
            }
        }
        if (!HasVisiblePixels(best)) best = ShellImage(app.parsing, SIIGBF_RESIZETOFIT | SIIGBF_BIGGERSIZEOK);
        // Whatever the shell gave, if nothing else did.
        if (!HasVisiblePixels(best) && shell.Ok()) best = shell;
    }
    if (!best.Ok()) return nullptr;

    Pix scaled = ResizeTo(Squared(std::move(best)), std::max(px, 16));
    if (!scaled.Ok()) return nullptr;
    auto out = std::make_shared<AppIconPixels>();
    out->size = scaled.w;
    out->bgra = std::move(scaled.bgra);
    return out;
}

} // namespace bruma::platform
