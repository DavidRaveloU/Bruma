#include "shell/clipboard_page.h"

#include "core/i18n.h"
#include "platform/clipboard.h"
#include "ui/clipboard_layout.h"
#include "ui/primitives.h"

namespace bruma::shell {

namespace th = ui::theme;

using core::i18n::Tr;

namespace {

constexpr float kRowRadius = 8.0f;
constexpr float kButtonRadius = 8.0f;
constexpr float kRowTextInset = 10.0f;
// Enough for the widest row at this font; the format trims the rest with an ellipsis.
constexpr size_t kPreviewChars = 160;

bool Inside(const D2D1_RECT_F& rect, float x, float y) {
    return x >= rect.left && x < rect.right && y >= rect.top && y < rect.bottom;
}

} // namespace

bool ClipboardPage::Create(IDWriteFactory* factory, core::ClipboardHistory& history) {
    history_ = &history;
    return MakeIslandFormat(factory, th::UiFont, 14.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD,
                            DWRITE_TEXT_ALIGNMENT_LEADING, title_) &&
           MakeIslandFormat(factory, th::UiFont, th::TextSize, DWRITE_FONT_WEIGHT_NORMAL,
                            DWRITE_TEXT_ALIGNMENT_LEADING, row_) &&
           MakeIslandFormat(factory, th::UiFont, 11.0f, DWRITE_FONT_WEIGHT_NORMAL,
                            DWRITE_TEXT_ALIGNMENT_CENTER, button_) &&
           MakeIslandFormat(factory, th::IconFont, 11.0f, DWRITE_FONT_WEIGHT_NORMAL,
                            DWRITE_TEXT_ALIGNMENT_CENTER, icons_);
}

float ClipboardPage::HeightDip() const {
    return ui::ComputeClipboardLayout(static_cast<int>(history_->Items().size())).heightDip;
}

int ClipboardPage::HitAt(float x, float y) const {
    const ui::ClipboardLayout layout =
        ui::ComputeClipboardLayout(static_cast<int>(history_->Items().size()));
    if (!history_->Items().empty() && Inside(layout.clear, x, y)) return kClear;
    for (int i = 0; i < layout.rowCount; ++i) {
        // The cross sits inside its row, so it is tested first.
        if (Inside(layout.remove[i], x, y)) return kRemoveBase + i;
        if (Inside(layout.row[i], x, y)) return kRowBase + i;
    }
    return -1;
}

PageReaction ClipboardPage::Click(int control) {
    const auto& items = history_->Items();
    if (control == kClear) {
        history_->Clear();
        return PageReaction::Repaint;
    }
    if (control >= kRemoveBase) {
        const size_t index = static_cast<size_t>(control - kRemoveBase);
        if (index < items.size()) history_->Remove(items[index].id);
        return PageReaction::Repaint;
    }
    if (control >= kRowBase) {
        const size_t index = static_cast<size_t>(control - kRowBase);
        if (index < items.size()) {
            // The watcher reports this copy back and the item moves to the front.
            platform::ClipboardWatcher::SetText(items[index].text);
            return PageReaction::Close;
        }
    }
    return PageReaction::None;
}

void ClipboardPage::Paint(ID2D1DeviceContext* context, const IslandPalette& palette, int hover) {
    const auto& items = history_->Items();
    const ui::ClipboardLayout layout = ui::ComputeClipboardLayout(static_cast<int>(items.size()));

    const auto drawText = [&](const std::wstring& value, IDWriteTextFormat* format,
                              const D2D1_RECT_F& rect, ID2D1Brush* brush) {
        context->DrawText(value.c_str(), static_cast<UINT32>(value.size()), format, rect, brush,
                          D2D1_DRAW_TEXT_OPTIONS_CLIP);
    };

    drawText(Tr(L"Clipboard"), title_.Get(), layout.title, palette.text.Get());

    if (items.empty()) {
        D2D1_RECT_F note = layout.empty;
        drawText(Tr(L"Nothing copied yet"), row_.Get(), note, palette.dim.Get());
    } else {
        // "Clear" lights up under the pointer like the buttons of the other pages.
        if (hover == kClear) {
            ui::FillPill(context, palette.hoverBg.Get(), ui::RoundedRect(layout.clear, kButtonRadius));
        }
        drawText(Tr(L"Clear"), button_.Get(), layout.clear,
                 hover == kClear ? palette.text.Get() : palette.dim.Get());

        for (int i = 0; i < layout.rowCount; ++i) {
            const bool hot = hover == kRowBase + i || hover == kRemoveBase + i;
            if (hot) {
                ui::FillPill(context, palette.hoverBg.Get(), ui::RoundedRect(layout.row[i], kRowRadius));
            }
            D2D1_RECT_F label = layout.row[i];
            label.left += kRowTextInset;
            // Room for the cross, which only shows on the row under the pointer.
            label.right = layout.remove[i].left - 4.0f;
            drawText(core::ClipboardPreview(items[static_cast<size_t>(i)].text, kPreviewChars),
                     row_.Get(), label, palette.text.Get());
            if (hot) {
                const bool onCross = hover == kRemoveBase + i;
                if (onCross) {
                    ui::DrawDot(context, palette.track.Get(),
                                D2D1::Point2F((layout.remove[i].left + layout.remove[i].right) * 0.5f,
                                              (layout.remove[i].top + layout.remove[i].bottom) * 0.5f),
                                (layout.remove[i].right - layout.remove[i].left) * 0.5f);
                }
                ui::DrawGlyph(context, th::glyph::Dismiss, icons_.Get(),
                              onCross ? palette.text.Get() : palette.dim.Get(), layout.remove[i]);
            }
        }
    }

    paintedRevision_ = history_->Revision();
}

} // namespace bruma::shell
