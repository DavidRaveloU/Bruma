#pragma once
#include <windows.h>

#include "gfx/surface.h"

namespace bruma::gfx {

// A page change inside a Surface's window that also changes the window's height. The
// compositor does all of it (ADR 0003), so nothing repaints per frame:
//
//  - the page that leaves and the one that comes are a visual each, under a viewport
//    clipped to the page area, and slide past each other;
//  - the frame (background, tabs, border) is a tall "body" visual clipped to the current
//    height, plus a short "cap" visual holding the bottom edge that rides the clip's
//    lower border, so the rounded corners and the stroke stay intact while it grows or
//    shrinks.
//
// The window must already be as tall as the taller of the two heights. The caller paints
// everything once, runs it, and ends the carousel when the time of the motion is over:
//
//   Begin -> DrawFrameBody / DrawFrameCap / DrawOutgoing / DrawIncoming -> Run -> End
class Carousel {
public:
    struct Setup {
        RECT viewportPx{};       // the page area, in window pixels; bottom is the full height
        int pageLayerHeightPx = 0;
        int frameHeightPx = 0;   // the full (taller) height of the window
        int capPx = 0;           // how much of the frame's bottom edge the cap holds
        int fromHeightPx = 0;    // the height the island has now
        float dpi = 96.0f;
    };

    bool Begin(Device& device, Surface& parent, const Setup& setup);

    template <class Fn>
    bool DrawFrameBody(Device& device, Fn&& fn) {
        return DrawOnSurface(device, body_.surface.Get(), dpi_, widthPx_, frameHeightPx_,
                             static_cast<Fn&&>(fn));
    }
    template <class Fn>
    bool DrawFrameCap(Device& device, Fn&& fn) {
        return DrawOnSurface(device, cap_.surface.Get(), dpi_, widthPx_, capPx_,
                             static_cast<Fn&&>(fn));
    }
    template <class Fn>
    bool DrawOutgoing(Device& device, Fn&& fn) {
        return DrawOnSurface(device, outgoing_.surface.Get(), dpi_, widthPx_, pageHeightPx_,
                             static_cast<Fn&&>(fn));
    }
    template <class Fn>
    bool DrawIncoming(Device& device, Fn&& fn) {
        return DrawOnSurface(device, incoming_.surface.Get(), dpi_, widthPx_, pageHeightPx_,
                             static_cast<Fn&&>(fn));
    }

    // Starts the motion: with `direction` +1 the incoming page arrives from the right
    // and the outgoing one leaves to the left; -1 is the other way round. The frame goes
    // from the starting height to `toHeightPx`. All ease out over `durationMs`; the caller
    // learns it is over from its own one-shot timer.
    bool Run(Device& device, int direction, int durationMs, int toHeightPx);

    // Removes everything. Safe when nothing is running.
    void End(Device& device);

    bool Active() const { return viewport_ != nullptr; }

private:
    struct Layer {
        Microsoft::WRL::ComPtr<IDCompositionVisual> visual;
        Microsoft::WRL::ComPtr<IDCompositionSurface> surface;
    };

    bool MakeLayer(Device& device, Layer& layer, int widthPx, int heightPx, float x, float y);
    bool ClipTo(Device& device, IDCompositionVisual* visual, float left, float top, float right,
                float bottom, Microsoft::WRL::ComPtr<IDCompositionRectangleClip>& clip);

    Microsoft::WRL::ComPtr<IDCompositionVisual> parent_;
    Microsoft::WRL::ComPtr<IDCompositionVisual> viewport_;
    Microsoft::WRL::ComPtr<IDCompositionRectangleClip> viewportClip_;
    Microsoft::WRL::ComPtr<IDCompositionRectangleClip> bodyClip_;
    Layer body_;
    Layer cap_;
    Layer outgoing_;
    Layer incoming_;
    int leftPx_ = 0;
    int topPx_ = 0;
    int widthPx_ = 0;
    int pageHeightPx_ = 0;
    int frameHeightPx_ = 0;
    int capPx_ = 0;
    int fromHeightPx_ = 0;
    float dpi_ = 96.0f;
};

} // namespace bruma::gfx
