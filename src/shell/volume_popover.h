#pragma once
#include <windows.h>

#include <dwrite.h>
#include <wrl/client.h>

#include "gfx/surface.h"
#include "platform/audio.h"
#include "shell/panel.h"

namespace bruma::shell {

// Floating volume slider and mute button, opened by a click on the bar's volume
// slot. Owns a topmost window and its own per-pixel-alpha surface: every rect
// inside is in DIPs, and only the window placement uses pixels.
class VolumePopover : public Panel {
public:
    bool Create(gfx::Device& device, HINSTANCE instance, platform::Audio& audio);

    // `dpi` and both rects are screen pixels: the volume slot's pointer target and
    // the bar window. The panel is centred on the slot, just below the bar, and
    // takes the foreground.
    bool Show(float dpi, const RECT& iconPx, const RECT& barPx) override;
    void Hide() override;
    bool Visible() const override { return visible_; }
    HWND Handle() const override { return hwnd_; }

    // Driven by the bar's existing 250 ms timer: repaints when the level changed
    // elsewhere, e.g. from another app or the keyboard.
    void Tick() override;

private:
    static LRESULT CALLBACK WndProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam);
    LRESULT Handle(UINT message, WPARAM wParam, LPARAM lParam);

    void Paint();
    void SetLevelAt(float xDip, float widthDip);
    void ToggleMute();

    // What the panel paints: the stored level, or 0 while the endpoint is muted.
    float VisibleLevel() const;
    float Dpi() const;

    gfx::Device* device_ = nullptr;
    platform::Audio* audio_ = nullptr;
    gfx::Surface surface_;
    HWND hwnd_ = nullptr;

    Microsoft::WRL::ComPtr<IDWriteFactory> dwrite_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> icons_;

    float paintLevel_ = 0.0f;
    float lastAudible_ = 0.5f;
    bool visible_ = false;
    bool dragging_ = false;
};

} // namespace bruma::shell
