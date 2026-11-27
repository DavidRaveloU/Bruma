#pragma once
#include <windows.h>

#include <memory>

namespace bruma::shell {

// The colour picker behind the eyedropper icon in the bar. The screen is frozen at the instant
// of the click, so what is picked is what was seen; a magnifier follows the pointer and shows the
// pixels around it with the colour under it written out. A click copies it as HEX (Shift: rgb(),
// Ctrl: hsl()); Esc or a right click cancels. Arrow keys move the pointer one pixel.
//
// Like the screenshot tool it runs on a thread of its own (ADR 0017) and releases the frozen
// picture when it closes.
class ColorPicker {
public:
    ColorPicker();
    ~ColorPicker();
    ColorPicker(const ColorPicker&) = delete;
    ColorPicker& operator=(const ColorPicker&) = delete;

    bool Start(HINSTANCE instance);
    void Stop();

    // Opens the picker (or closes it when it is already open). Safe from any thread.
    void Trigger();

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace bruma::shell
