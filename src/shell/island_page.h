#pragma once
#include <d2d1_3.h>
#include <dwrite.h>
#include <wrl/client.h>

#include "ui/theme.h"

namespace bruma::shell {

// The colours a page paints with, created once per paint from the theme so pages and
// the panel around them agree.
struct IslandPalette {
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> background, border, track, accent, accentSoft, dim,
        text, hoverBg, shine, danger;

    void Create(ID2D1DeviceContext* context) {
        namespace th = ui::theme;
        context->CreateSolidColorBrush(th::BarBg, background.ReleaseAndGetAddressOf());
        context->CreateSolidColorBrush(th::BarBorder, border.ReleaseAndGetAddressOf());
        context->CreateSolidColorBrush(th::HoverBg, track.ReleaseAndGetAddressOf());
        context->CreateSolidColorBrush(th::Accent, accent.ReleaseAndGetAddressOf());
        context->CreateSolidColorBrush(th::AccentSoft, accentSoft.ReleaseAndGetAddressOf());
        context->CreateSolidColorBrush(th::TextDim, dim.ReleaseAndGetAddressOf());
        context->CreateSolidColorBrush(th::Text, text.ReleaseAndGetAddressOf());
        context->CreateSolidColorBrush(th::HoverBg, hoverBg.ReleaseAndGetAddressOf());
        context->CreateSolidColorBrush(D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.14f),
                                       shine.ReleaseAndGetAddressOf());
        context->CreateSolidColorBrush(th::Danger, danger.ReleaseAndGetAddressOf());
    }
};

// What a click on a page asks of the panel around it.
enum class PageReaction { None, Repaint, Close };

// One widget of the island. A page owns what it shows and how it reacts; the panel
// owns the window, the tabs and the motion. Coordinates a page sees are its own, in
// DIPs, with the origin at the top-left corner of its area.
class IslandPage {
public:
    virtual ~IslandPage() = default;

    // The tab's icon (a Segoe Fluent Icons glyph).
    virtual const wchar_t* Glyph() const = 0;
    // Whether that glyph comes from Segoe UI Symbol (a weather symbol) and not from the
    // icon font.
    virtual bool GlyphIsSymbol() const { return false; }
    // Whether the page has something of its own to show right now, which is what the
    // island opens on.
    virtual bool Present() const = 0;
    // Whether the page has a tab at all. A page with nothing to offer (no music session)
    // leaves the row, and the island never opens on it.
    virtual bool InTabs() const { return true; }
    // Whether something is going on in it (music playing): marked on its tab.
    virtual bool Live() const = 0;
    // Whether it needs the user now (a timer is ringing): the island opens on it
    // ahead of the other pages.
    virtual bool Urgent() const { return false; }

    virtual float HeightDip() const = 0;
    // Whether what it shows differs from the last Paint.
    virtual bool Dirty() const = 0;
    // The panel is about to show this page: drop anything cached from before.
    virtual void Opened() {}

    // `hover` is the control under the pointer, or -1.
    virtual void Paint(ID2D1DeviceContext* context, const IslandPalette& palette, int hover) = 0;
    // The control at a point, or -1. Control ids are the page's own.
    virtual int HitAt(float x, float y) const = 0;
    virtual PageReaction Click(int control) = 0;
    // The pointer went down on `control` at (x, y). Defaults to a click; a page that
    // shows a pressed state or a slider takes it over. The panel keeps the pointer
    // captured until the button is up, and feeds Drag and Release meanwhile.
    virtual PageReaction Press(int control, float /*x*/, float /*y*/) { return Click(control); }
    virtual PageReaction Drag(float /*x*/, float /*y*/) { return PageReaction::None; }
    virtual PageReaction Release() { return PageReaction::None; }
    // Whether the page is mid-animation, so the panel repaints it every frame until it
    // settles. A page that is still costs nothing.
    virtual bool Animating() const { return false; }
    // A typed character (WM_CHAR): printable ones, plus backspace (8), tab (9) and
    // enter (13).
    virtual PageReaction Typed(wchar_t) { return PageReaction::None; }
};

// A text format that never wraps and ends in an ellipsis, as every page needs.
inline bool MakeIslandFormat(IDWriteFactory* factory, const wchar_t* family, float size,
                             DWRITE_FONT_WEIGHT weight, DWRITE_TEXT_ALIGNMENT align,
                             Microsoft::WRL::ComPtr<IDWriteTextFormat>& out) {
    if (FAILED(factory->CreateTextFormat(family, nullptr, weight, DWRITE_FONT_STYLE_NORMAL,
                                         DWRITE_FONT_STRETCH_NORMAL, size, L"en-us",
                                         out.ReleaseAndGetAddressOf())) ||
        FAILED(out->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER)) ||
        FAILED(out->SetTextAlignment(align)) ||
        FAILED(out->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP))) {
        return false;
    }
    const DWRITE_TRIMMING trimming{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
    Microsoft::WRL::ComPtr<IDWriteInlineObject> ellipsis;
    if (SUCCEEDED(factory->CreateEllipsisTrimmingSign(out.Get(), ellipsis.GetAddressOf()))) {
        out->SetTrimming(&trimming, ellipsis.Get());
    }
    return true;
}

} // namespace bruma::shell
