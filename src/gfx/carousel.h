#pragma once
#include <windows.h>

#include "gfx/surface.h"

namespace bruma::gfx {

// A horizontal page change inside a Surface's window. The page that leaves and the one
// that comes each get a visual of their own, under a viewport clipped to the page's
// area, and the compositor slides them past each other, so the change never repaints
// per frame (ADR 0003). The caller paints the two pages once,
// runs the slide, and ends the carousel when it is over:
//
//   Begin -> DrawOutgoing / DrawIncoming -> Run -> (the motion's time) -> End
class Carousel {
public:
    // Puts the viewport over `parent` at `viewportPx` (window pixels) and makes the two
    // layers `viewportPx` wide and `layerHeightPx` tall (at least as tall as the
    // viewport, so the taller of the two pages fits whole).
    bool Begin(Device& device, Surface& parent, const RECT& viewportPx, int layerHeightPx,
               float dpi);

    template <class Fn>
    bool DrawOutgoing(Device& device, Fn&& fn) {
        return DrawOnSurface(device, outgoing_.surface.Get(), dpi_, widthPx_, layerHeightPx_,
                             static_cast<Fn&&>(fn));
    }
    template <class Fn>
    bool DrawIncoming(Device& device, Fn&& fn) {
        return DrawOnSurface(device, incoming_.surface.Get(), dpi_, widthPx_, layerHeightPx_,
                             static_cast<Fn&&>(fn));
    }

    // Starts the slide: with `direction` +1 the incoming page arrives from the right and
    // the outgoing one leaves to the left; -1 is the other way round. Both ease out over
    // `durationMs`. The caller learns it is over from its own one-shot timer.
    bool Run(Device& device, int direction, int durationMs);

    // Removes the viewport and both layers. Safe when nothing is running.
    void End(Device& device);

    bool Active() const { return viewport_ != nullptr; }

private:
    struct Layer {
        Microsoft::WRL::ComPtr<IDCompositionVisual> visual;
        Microsoft::WRL::ComPtr<IDCompositionSurface> surface;
    };

    bool MakeLayer(Device& device, Layer& layer);

    Microsoft::WRL::ComPtr<IDCompositionVisual> parent_;
    Microsoft::WRL::ComPtr<IDCompositionVisual> viewport_;
    Layer outgoing_;
    Layer incoming_;
    int leftPx_ = 0;
    int topPx_ = 0;
    int widthPx_ = 0;
    int layerHeightPx_ = 0;
    float dpi_ = 96.0f;
};

} // namespace bruma::gfx
