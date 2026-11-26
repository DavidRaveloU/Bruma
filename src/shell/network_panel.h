#pragma once
#include <windows.h>

#include <dwrite.h>
#include <wrl/client.h>

#include <vector>

#include "core/wifi_connection.h"
#include "gfx/surface.h"
#include "shell/panel_motion.h"
#include "platform/network.h"
#include "platform/radio.h"
#include "shell/panel.h"

namespace bruma::shell {

// Floating Wi-Fi list, opened by a click on the bar's network slot. Same shape
// as VolumePopover: a topmost window with its own per-pixel-alpha surface, every
// rect inside in DIPs, only the window placement in pixels. The header carries a
// radio switch.
// Rows with a saved profile connect on click; the connected row disconnects.
// A row without a profile opens a password form in place of the list: a native
// EDIT field, a reveal eye, Cancel and Connect.
// Connect keeps the form open, password included, while the attempt runs. For
// that span the field and the eye go inert and the Connect pill turns into a
// spinner, so Cancel is the only control left live; every way the attempt can
// end gives the field back, its text untouched. A failure shows its reason
// inside the form and selects the field; only Connected returns to the list.
// Cancel closes the form and deletes the profile the form created.
// The panel takes the foreground when it opens, and a click on any other
// application closes it, form included, through the Cancel path. The field is a
// top-level window of its own and holds the foreground while the user types, so
// both windows feed the same deferred click-away check.
// A status strip sits under the header while a connection attempt is in
// progress, so the row area loses one row for as long as it is shown. A failure
// is never shown there: it belongs to the form that raised it.
// Every network is listed and the list scrolls inside that area, by wheel or by
// dragging the slim scrollbar.
// A right click on a row that has a saved profile opens a context menu with
// Connect, Properties and Forget. Connect runs the same join a left click runs,
// Forget deletes the profile and rebuilds the list without it, and Properties
// opens the Windows Wi-Fi settings page. The menu is a top-level popup of its
// own, at the pointer and clamped to the monitor; it never takes the foreground,
// so the panel keeps the keyboard and Escape still arrives there. A row without
// a profile has no menu, and a right click closes nothing.
class NetworkPanel : public Panel {
public:
    bool Create(gfx::Device& device, HINSTANCE instance, platform::Network& network,
                platform::Radio& radio);

    // `dpi` and both rects are screen pixels: the network slot's pointer target
    // and the bar window. The panel is centred on the slot, just below the bar,
    // and takes the foreground.
    bool Show(float dpi, const RECT& iconPx, const RECT& barPx) override;
    void Hide() override;
    bool Visible() const override { return visible_; }
    HWND Handle() const override { return hwnd_; }

    // Re-reads the radio and the list after the radio changed outside the
    // panel, so the header and the rows never disagree with Windows.
    void Refresh();

    // Driven by the bar's existing 250 ms timer: folds in the platform's
    // connection phase and repaints on a change. The Connect spinner is not
    // turned here; it has a 16 ms timer of its own.
    void Tick() override;

private:
    static LRESULT CALLBACK WndProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam);
    static LRESULT CALLBACK FieldProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam);
    static LRESULT CALLBACK MenuProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam);
    static LRESULT CALLBACK EditProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam);
    LRESULT Handle(UINT message, WPARAM wParam, LPARAM lParam);

    // Text and background colours for the EDIT, answered to the field window that
    // owns it: WM_CTLCOLOREDIT while it is live, WM_CTLCOLORSTATIC once an attempt
    // has disabled it. Both are sent to the control's parent.
    LRESULT EditColour(HDC dc);

    void Paint();
    void LoadNetworks();
    void Reload();
    bool RadioOff() const;
    float Dpi() const;

    // DPI of the window that asked. The panel and the menu each own a window, so
    // every pixel-to-DIP conversion names the one it belongs to.
    float DpiOf(HWND hwnd) const;

    // The Connect spinner: one 270-degree arc, turned by a transform each frame
    // instead of being rebuilt, so it costs one geometry for the whole session.
    // The turn is a function of wall time from `spinnerStart_`, never of how
    // many frames arrived.
    ID2D1PathGeometry* SpinnerArc();
    void DrawSpinner(ID2D1DeviceContext* context, ID2D1Brush* brush,
                     const D2D1_RECT_F& button);

    // Follows the platform's connection phase: repaints, and resizes when the
    // status strip appears or disappears so it never overlaps a row. While the
    // form is open it is the form that reacts: a failure for its SSID is shown
    // inside it, and only Connected closes it.
    void SyncStatus();

    // Whether the form shows the failure line: the attempt it started for this
    // SSID has ended in one of the failure phases.
    bool FormFailureShown() const;

    // Whether the attempt this form started is still running: the window between
    // Connect and the result, in which the field is disabled, the button is inert
    // and the pill shows progress.
    bool Attempting() const;

    // Derives the field's enabled state from Attempting(), so every path that
    // starts or ends an attempt leaves the control in the same state.
    void SyncFieldEnabled();

    // Derives the spinner timer from the same state: it runs exactly while the
    // panel is on screen and an attempt is in progress. Starting and killing it
    // in one place is what keeps the two balanced.
    void SyncSpinnerTimer();

    // Deferred click-away. One foreground sample is wrong: Windows reports
    // ForegroundStaging or nothing in the middle of a handover, so both the
    // panel and the field host arm this check and the decision is taken later.
    void ArmHideCheck();
    void HideIfOutside();

    // Applies the height HeightDip() asks for, without moving the panel.
    void ResizeToHeight();

    // Password form. The text lives in the EDIT control until Connect is
    // pressed; the copied key is wiped as soon as WLAN has it.
    void OpenForm(const core::WifiNetwork& network);
    void CloseForm();
    void SubmitForm();
    void CancelForm();
    void PlaceEdit();
    void ApplyEditFont();
    void SetReveal(bool reveal);

    // The saved network's context menu: a top-level popup of its own, opened at
    // the pointer, closed by selecting an item, a click outside, Escape or the
    // panel hiding. It never activates, so the panel keeps the foreground and
    // every dismissal is decided there.
    void OpenMenu(const core::WifiNetwork& network, POINT pointerPx);
    void CloseMenu();
    void MenuPaint();
    void MenuHover(int index);
    void RunMenuItem(int index);
    int MenuItemAt(float xDip, float yDip) const;

    // Layout in DIPs, derived from the cached network count and phase. Row
    // rects already carry the scroll offset, so callers never add it again.
    float WidthDip() const;
    float HeightDip() const;
    float StripHeightDip() const;
    int VisibleRows() const;
    float VisibleHeightDip() const;
    float MaxScrollDip() const;
    D2D1_RECT_F ListRectDip(float widthDip) const;
    D2D1_RECT_F RowRectDip(int index, float widthDip) const;
    D2D1_RECT_F SwitchRectDip(float widthDip) const;
    D2D1_RECT_F SwitchHitRectDip(float widthDip) const;
    D2D1_RECT_F ScrollTrackRectDip(float widthDip) const;
    D2D1_RECT_F ScrollHitRectDip(float widthDip) const;
    D2D1_RECT_F ThumbRectDip(float widthDip, float trackHeightDip) const;

    D2D1_RECT_F FormTitleRectDip(float widthDip) const;
    D2D1_RECT_F FieldRectDip(float widthDip) const;
    D2D1_RECT_F EyeRectDip(float widthDip) const;
    D2D1_RECT_F EditRectDip(float widthDip) const;
    // The reason line under the field. It only exists while the attempt for
    // this form's SSID has failed, so the form grows and its buttons move down
    // only then.
    D2D1_RECT_F FormMessageRectDip(float widthDip) const;
    float FormButtonsTopDip(float widthDip) const;
    D2D1_RECT_F CancelRectDip(float widthDip) const;
    D2D1_RECT_F ConnectRectDip(float widthDip) const;

    void ScrollTo(float offsetDip);
    void ScrollThumbTo(float yDip);
    int RowAt(float xDip, float yDip) const;

    gfx::Device* device_ = nullptr;
    platform::Network* network_ = nullptr;
    platform::Radio* radio_ = nullptr;
    gfx::Surface surface_;
    PanelMotion motion_;
    HWND hwnd_ = nullptr;

    Microsoft::WRL::ComPtr<IDWriteFactory> dwrite_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> title_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> count_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> message_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> statusText_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> row_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> icons_;
    Microsoft::WRL::ComPtr<IDWriteInlineObject> ellipsis_;

    std::vector<core::WifiNetwork> networks_;
    core::ConnectionStatus status_{};
    wchar_t countText_[32] = L"";
    int hoverRow_ = -1;
    float scrollDip_ = 0.0f;
    float dragOffsetDip_ = 0.0f;
    bool draggingThumb_ = false;
    bool trackingMouse_ = false;
    bool visible_ = false;

    // The password field is a plain EDIT child of its own top-level window: IME,
    // caret, selection and the clipboard come from the system instead of a
    // hand-rolled input. The host exists because a WS_EX_NOREDIRECTIONBITMAP
    // window never composes its child windows, so a child of the panel itself
    // can store text and still draw nothing.
    HWND field_ = nullptr;
    HWND edit_ = nullptr;
    HFONT editFont_ = nullptr;
    HBRUSH editBrush_ = nullptr;
    core::WifiNetwork formNetwork_{};
    bool formOpen_ = false;
    bool reveal_ = false;
    // The attempt belongs to this form: only a submitted form shows a failure,
    // so opening it on a network that failed earlier starts clean.
    bool formSubmitted_ = false;
    // The failure line was already shown for the current attempt, so its text
    // is selected once instead of on every 250 ms tick.
    bool formFailureShown_ = false;

    // The Connect spinner's clock: alive only while an attempt runs, and its
    // start is what the angle is measured from.
    bool spinnerTimerOn_ = false;
    ULONGLONG spinnerStart_ = 0;
    Microsoft::WRL::ComPtr<ID2D1PathGeometry> spinnerArc_;

    // The context menu's window and its own surface: a WS_EX_NOREDIRECTIONBITMAP
    // window never composes children, so the menu cannot be a child of the panel.
    // It is created once, hidden, and re-placed on every open.
    HWND menu_ = nullptr;
    gfx::Surface menuSurface_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> menuItem_;
    bool menuOpen_ = false;
    bool menuTrackingMouse_ = false;
    int menuHover_ = -1;
    // The row the menu was opened on, copied: the list may be rebuilt while the
    // menu is up, and its items still mean this network.
    core::WifiNetwork menuNetwork_{};
};

} // namespace bruma::shell
