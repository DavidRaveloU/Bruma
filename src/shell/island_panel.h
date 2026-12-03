#pragma once
#include <windows.h>

#include <dwrite.h>
#include <wrl/client.h>

#include <vector>

#include "gfx/carousel.h"
#include "gfx/surface.h"
#include "shell/island_page.h"
#include "shell/panel.h"
#include "ui/island_layout.h"

namespace bruma::shell {

// The island, expanded: a panel that grows out of the bar's centre and hosts one page
// per widget (music, clipboard, ...), with a row of tabs on top to switch between
// them. Opening and closing run on the compositor (scale and fade from the top
// centre), so the panel only repaints when something it shows changes. The panel
// owns the window, the tabs and the motion; what is inside a page is the page's.
class IslandPanel : public Panel {
public:
    bool Create(gfx::Device& device, HINSTANCE instance);

    // Adds a widget after the ones already added; the tab order is the order of the
    // calls. The page must outlive the panel.
    void AddPage(IslandPage& page);
    // Replaces the pages with `pages`, in tab order, the next time the panel opens (one that is up keeps
    // the pages it shows). UI thread.
    void SetPages(std::vector<IslandPage*> pages);
    // For pages to build their text formats from.
    IDWriteFactory* Factory() const { return dwrite_.Get(); }

    // The panel hangs centred under the island, just below the bar. It opens on the
    // first page that has something to show.
    bool Show(float dpi, const RECT& iconPx, const RECT& barPx) override;
    void Hide() override;
    bool Visible() const override { return visible_; }
    HWND Handle() const override { return hwnd_; }
    void Tick() override;

private:
    enum class Phase { Idle, Opening, Closing };

    // What lies under a point: a tab, or a control of the current page.
    struct Hit {
        int tab = -1;
        int control = -1;
    };

    static LRESULT CALLBACK WndProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam);
    LRESULT Handle(UINT message, WPARAM wParam, LPARAM lParam);

    void Paint();
    float Dpi() const;
    Hit HitTest(float xDip, float yDip) const;
    unsigned LiveMask() const;
    unsigned TabMask() const;
    int FirstTab() const;
    void SwitchTo(int index);
    // Lays the frame out for the current page, and resizes the window if it is up.
    void Relayout();
    // Slides the page area from one page to the other, and the frame from one height to
    // the other, on the compositor; false when it cannot (hidden, animations off), and
    // the caller repaints at once.
    bool SlidePages(int from, int to, int fromHeightPx);
    // Ends a slide that ran its course: the window takes its final height. AbortSlide
    // drops one without that, for a window that is being shown again or rebuilt.
    void EndSlide();
    void AbortSlide();
    // What a page asked for after a press, a drag or a release.
    void React(PageReaction reaction);
    void EndCapture();
    // The frame (background, tabs, border) and, when a page is given, the page in it.
    void PaintFrame(ID2D1DeviceContext* context, float width, float height, IslandPage* page,
                    unsigned live);
    void BeginMotion(Phase phase);
    void EndMotion();

    gfx::Device* device_ = nullptr;
    gfx::Surface surface_;
    gfx::Carousel carousel_;
    HWND hwnd_ = nullptr;

    Microsoft::WRL::ComPtr<IDWriteFactory> dwrite_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> tabIcons_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> tabSymbols_;

    std::vector<IslandPage*> pages_;
    std::vector<IslandPage*> pendingPages_;
    bool hasPendingPages_ = false;
    int current_ = 0;
    ui::IslandLayout layout_;
    float pageHeight_ = 0.0f;
    unsigned tabMask_ = ~0u; // which pages had a tab at the last layout
    unsigned liveMask_ = 0; // which tabs carried a live dot at the last paint

    int hoverTab_ = -1;
    int hoverControl_ = -1;
    bool trackingLeave_ = false;
    bool visible_ = false;
    bool captured_ = false;   // the pointer is held by a page (a press, a drag)
    bool frameTimer_ = false; // a page is animating and repaints every frame
    bool sliding_ = false; // a page change is running on the carousel
    Phase phase_ = Phase::Idle;
};

} // namespace bruma::shell
