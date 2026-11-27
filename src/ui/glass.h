#pragma once
#include <d2d1_1.h>

namespace bruma::ui {

// The look the Dock and its hover card share: a translucent plate that is lighter where the light
// falls, with a bright hairline along its top edge, over a soft shadow.
void DrawGlass(ID2D1DeviceContext* context, const D2D1_RECT_F& rect, float radius);

// A soft shadow under `rect`, made of stacked translucent plates, each wider than the last.
// `strength` is the opacity of one plate and `drop` how far the shadow sits below the shape.
void DrawGlassShadow(ID2D1DeviceContext* context, const D2D1_RECT_F& rect, float radius, float strength, float drop);

} // namespace bruma::ui
