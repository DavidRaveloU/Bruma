#include "platform/image_output.h"

#include <mutex>

#include <shlobj.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <cstring>
#include <vector>

#include "core/paths.h"
#include "core/snip_naming.h"

namespace bruma::platform {

namespace {

using Microsoft::WRL::ComPtr;

bool FileExists(const std::wstring& path) { return GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES; }

} // namespace

bool CopyFrameToClipboard(const Frame& frame) {
    if (!frame.Valid()) return false;
    const size_t rowBytes = static_cast<size_t>(frame.width) * 4;
    const size_t pixelBytes = rowBytes * frame.height;
    HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, sizeof(BITMAPINFOHEADER) + pixelBytes);
    if (!memory) return false;
    auto* header = static_cast<BITMAPINFOHEADER*>(GlobalLock(memory));
    if (!header) {
        GlobalFree(memory);
        return false;
    }
    *header = {};
    header->biSize = sizeof(BITMAPINFOHEADER);
    header->biWidth = frame.width;
    header->biHeight = frame.height; // positive: bottom-up, which every reader understands
    header->biPlanes = 1;
    header->biBitCount = 32;
    header->biCompression = BI_RGB;
    header->biSizeImage = static_cast<DWORD>(pixelBytes);
    auto* pixels = reinterpret_cast<std::uint8_t*>(header + 1);
    for (int row = 0; row < frame.height; ++row) {
        std::memcpy(pixels + static_cast<size_t>(frame.height - 1 - row) * rowBytes,
                    frame.bgra.data() + static_cast<size_t>(row) * rowBytes, rowBytes);
    }
    GlobalUnlock(memory);

    // Another app may have it open for a moment (clipboard managers do).
    bool opened = false;
    for (int attempt = 0; attempt < 10 && !opened; ++attempt) {
        opened = OpenClipboard(nullptr) != FALSE;
        if (!opened) Sleep(20);
    }
    if (!opened) {
        GlobalFree(memory);
        return false;
    }
    EmptyClipboard();
    const bool ok = SetClipboardData(CF_DIB, memory) != nullptr;
    CloseClipboard();
    if (!ok) GlobalFree(memory); // on success the clipboard owns it
    return ok;
}

namespace {
std::mutex gFolderLock;
std::wstring gCustomFolder; // set from the settings thread, read when a screenshot is saved
} // namespace

void SetScreenshotsFolder(const std::wstring& folder) {
    std::lock_guard<std::mutex> lock(gFolderLock);
    gCustomFolder = folder;
}

std::wstring ScreenshotsFolder() {
    {
        std::wstring custom;
        {
            std::lock_guard<std::mutex> lock(gFolderLock);
            custom = gCustomFolder;
        }
        if (!custom.empty() && core::EnsureDirectory(custom)) return custom;
    }
    std::wstring folder;
    PWSTR known = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Screenshots, KF_FLAG_CREATE, nullptr, &known))) {
        folder = known;
    }
    CoTaskMemFree(known);
    if (folder.empty() && SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Pictures, 0, nullptr, &known))) {
        folder = core::Join(known, L"Screenshots");
        CoTaskMemFree(known);
    }
    if (folder.empty() || !core::EnsureDirectory(folder)) return {};
    return folder;
}

bool SaveFrameAsPng(const Frame& frame, const std::wstring& path) {
    if (!frame.Valid()) return false;
    const HRESULT init = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    const bool uninit = SUCCEEDED(init);
    bool ok = false;
    {
        ComPtr<IWICImagingFactory> factory;
        ComPtr<IWICBitmapEncoder> encoder;
        ComPtr<IWICStream> stream;
        ComPtr<IWICBitmapFrameEncode> out;
        ComPtr<IPropertyBag2> options;
        WICPixelFormatGUID format = GUID_WICPixelFormat32bppBGRA;
        ok = SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                        IID_PPV_ARGS(factory.GetAddressOf()))) &&
             SUCCEEDED(factory->CreateStream(stream.GetAddressOf())) &&
             SUCCEEDED(stream->InitializeFromFilename(path.c_str(), GENERIC_WRITE)) &&
             SUCCEEDED(factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, encoder.GetAddressOf())) &&
             SUCCEEDED(encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache)) &&
             SUCCEEDED(encoder->CreateNewFrame(out.GetAddressOf(), options.GetAddressOf())) &&
             SUCCEEDED(out->Initialize(options.Get())) &&
             SUCCEEDED(out->SetSize(frame.width, frame.height)) &&
             SUCCEEDED(out->SetPixelFormat(&format)) && format == GUID_WICPixelFormat32bppBGRA &&
             SUCCEEDED(out->WritePixels(frame.height, frame.width * 4, static_cast<UINT>(frame.bgra.size()),
                                        const_cast<BYTE*>(frame.bgra.data()))) &&
             SUCCEEDED(out->Commit()) && SUCCEEDED(encoder->Commit());
    }
    if (uninit) CoUninitialize();
    if (!ok) DeleteFileW(path.c_str());
    return ok;
}

std::wstring NewScreenshotPath() {
    const std::wstring folder = ScreenshotsFolder();
    if (folder.empty()) return {};
    SYSTEMTIME now;
    GetLocalTime(&now);
    const std::wstring name = core::UniqueSnipName(
        core::SnipFileName(now.wYear, now.wMonth, now.wDay, now.wHour, now.wMinute, now.wSecond),
        [&](const std::wstring& candidate) { return FileExists(core::Join(folder, candidate.c_str())); });
    return core::Join(folder, name.c_str());
}

} // namespace bruma::platform
