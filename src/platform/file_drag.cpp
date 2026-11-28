#include "platform/file_drag.h"

#include <windows.h>

#include <oleidl.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <wrl/client.h>

#include <utility>

#include "platform/file_clipboard.h"

namespace bruma::platform {
namespace {

using Microsoft::WRL::ComPtr;

std::vector<std::wstring> ReadPaths(IDataObject* data) {
    std::vector<std::wstring> paths;
    FORMATETC format{CF_HDROP, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL};
    STGMEDIUM medium{};
    if (!data || FAILED(data->GetData(&format, &medium))) return paths;
    if (medium.tymed == TYMED_HGLOBAL && medium.hGlobal) {
        const SIZE_T size = GlobalSize(medium.hGlobal);
        if (const void* p = GlobalLock(medium.hGlobal)) {
            const unsigned char* b = static_cast<const unsigned char*>(p);
            paths = ParseDropFiles(std::vector<unsigned char>(b, b + size));
            GlobalUnlock(medium.hGlobal);
        }
    }
    ReleaseStgMedium(&medium);
    return paths;
}

class Target final : public IDropTarget {
public:
    explicit Target(DropCallbacks callbacks) : callbacks_(std::move(callbacks)) {}

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** out) override {
        if (id == IID_IUnknown || id == IID_IDropTarget) {
            *out = static_cast<IDropTarget*>(this);
            AddRef();
            return S_OK;
        }
        *out = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++refs_; }
    ULONG STDMETHODCALLTYPE Release() override {
        const ULONG left = --refs_;
        if (left == 0) delete this;
        return left;
    }

    HRESULT STDMETHODCALLTYPE DragEnter(IDataObject* data, DWORD keys, POINTL at, DWORD* effect) override {
        paths_ = ReadPaths(data);
        return DragOver(keys, at, effect);
    }
    HRESULT STDMETHODCALLTYPE DragOver(DWORD keys, POINTL at, DWORD* effect) override {
        *effect = Offer(keys, at, *effect);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE DragLeave() override {
        Finish();
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Drop(IDataObject* data, DWORD keys, POINTL at, DWORD* effect) override {
        // Some sources (archivers) only create their files when asked, so what was listed while hovering
        // may be gone or not there yet: ask again if any of it is missing.
        bool missing = paths_.empty();
        for (const std::wstring& p : paths_) missing = missing || GetFileAttributesW(p.c_str()) == INVALID_FILE_ATTRIBUTES;
        if (missing) {
            std::vector<std::wstring> fresh = ReadPaths(data);
            if (!fresh.empty()) paths_ = std::move(fresh);
        }
        const DWORD offered = Offer(keys, at, *effect);
        if (offered != 0 && callbacks_.drop) callbacks_.drop(paths_, {at.x, at.y}, keys, offered);
        Finish();
        // The explorer does the copy or move itself. Reporting "none" tells a source that would delete
        // moved files afterwards (the "optimized move" convention) that there is nothing left to delete.
        *effect = DROPEFFECT_NONE;
        return S_OK;
    }

private:
    DWORD Offer(DWORD keys, POINTL at, DWORD allowed) {
        if (paths_.empty() || !callbacks_.over) return DROPEFFECT_NONE;
        return callbacks_.over(paths_, {at.x, at.y}, keys, allowed);
    }
    void Finish() {
        paths_.clear();
        if (callbacks_.leave) callbacks_.leave();
    }

    ULONG refs_ = 1;
    DropCallbacks callbacks_;
    std::vector<std::wstring> paths_;
};

} // namespace

bool RegisterFileDrop(HWND window, DropCallbacks callbacks) {
    auto* target = new Target(std::move(callbacks));
    const HRESULT hr = RegisterDragDrop(window, target);
    target->Release(); // the registration holds its own reference
    return SUCCEEDED(hr);
}

void RevokeFileDrop(HWND window) { RevokeDragDrop(window); }

unsigned long StartFileDrag(HWND window, const std::vector<std::wstring>& paths) {
    std::vector<PIDLIST_ABSOLUTE> ids;
    for (const std::wstring& p : paths) {
        PIDLIST_ABSOLUTE id = nullptr;
        if (SUCCEEDED(SHParseDisplayName(p.c_str(), nullptr, &id, 0, nullptr)) && id) ids.push_back(id);
    }
    unsigned long effect = 0;
    if (!ids.empty()) {
        ComPtr<IShellItemArray> items;
        ComPtr<IDataObject> data;
        if (SUCCEEDED(SHCreateShellItemArrayFromIDLists(static_cast<UINT>(ids.size()), const_cast<PCIDLIST_ABSOLUTE*>(ids.data()),
                                                        items.GetAddressOf())) &&
            SUCCEEDED(items->BindToHandler(nullptr, BHID_DataObject, IID_PPV_ARGS(data.GetAddressOf())))) {
            DWORD performed = 0;
            const HRESULT hr = SHDoDragDrop(window, data.Get(), nullptr, DROPEFFECT_COPY | DROPEFFECT_MOVE | DROPEFFECT_LINK, &performed);
            if (SUCCEEDED(hr)) effect = performed;
        }
    }
    for (PIDLIST_ABSOLUTE id : ids) CoTaskMemFree(id);
    return effect;
}

} // namespace bruma::platform
