#pragma once
#include "core/clipboard_history.h"
#include "shell/island_page.h"

namespace bruma::shell {

// The island's clipboard widget: what was copied lately, newest first. A click on a
// row puts that text back on the clipboard (and closes the island, so it can be
// pasted); the cross on a row forgets it, and "Clear" forgets them all. Every rect
// comes from ui::ComputeClipboardLayout.
class ClipboardPage : public IslandPage {
public:
    bool Create(IDWriteFactory* factory, core::ClipboardHistory& history);

    const wchar_t* Glyph() const override { return ui::theme::glyph::Clipboard; }
    bool Present() const override { return true; }
    bool Live() const override { return false; }
    float HeightDip() const override;
    bool Dirty() const override { return history_->Revision() != paintedRevision_; }
    void Paint(ID2D1DeviceContext* context, const IslandPalette& palette, int hover) override;
    int HitAt(float x, float y) const override;
    PageReaction Click(int control) override;

private:
    // Control ids: kClear, kRowBase + i for a row, kRemoveBase + i for its cross.
    static constexpr int kClear = 1;
    static constexpr int kRowBase = 100;
    static constexpr int kRemoveBase = 200;

    core::ClipboardHistory* history_ = nullptr;

    Microsoft::WRL::ComPtr<IDWriteTextFormat> title_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> row_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> button_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> icons_;

    unsigned paintedRevision_ = ~0u;
};

} // namespace bruma::shell
