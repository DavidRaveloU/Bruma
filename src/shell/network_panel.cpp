#include "shell/network_panel.h"

#include <algorithm>
#include <cwchar>
#include <string>

#include "core/i18n.h"
#include "core/log.h"
#include "platform/focus.h"
#include "ui/primitives.h"
#include "ui/theme.h"

namespace bruma::shell {

namespace {
constexpr UINT_PTR kHideCheckTimerId = 0x4E55;
// Short enough that a click outside still feels like the cause, long enough that
// the foreground has settled out of the staging state of a handover.
constexpr UINT kHideCheckMs = 120;

// The Connect spinner's own clock, alive only while an attempt runs: roughly 60
// frames per second, so the arc turns smoothly instead of once per bar tick.
constexpr UINT_PTR kSpinnerTimerId = 0x4E56;
constexpr UINT kSpinnerIntervalMs = 16;
} // namespace

using Microsoft::WRL::ComPtr;
namespace th = ui::theme;
using core::i18n::Tr;
using core::i18n::TrMark;
using core::i18n::TrN;

namespace {

constexpr wchar_t kClassName[] = L"BrumaNetwork";

// The field window: a top-level popup because a WS_EX_NOREDIRECTIONBITMAP window
// does not compose its child windows at all (measured: the control area shows the
// desktop even with no DirectComposition content), so the EDIT needs a window of
// its own that the compositor draws independently.
constexpr wchar_t kFieldClassName[] = L"BrumaNetworkField";

// The context menu: a top-level popup of its own for the same reason, and one
// that needs a surface of its own. Non-activating, so the panel keeps the
// foreground and Escape keeps arriving there.
constexpr wchar_t kMenuClassName[] = L"BrumaNetworkMenu";

// Panel geometry, in DIPs.
constexpr float kWidthDip = 300.0f;
constexpr float kHeaderDip = 40.0f;
constexpr float kRowDip = 34.0f;
constexpr float kRadius = 12.0f;
constexpr float kRowRadius = 8.0f;
constexpr float kPadding = 10.0f;
constexpr float kRowInset = 12.0f;
constexpr float kStrokeWidth = 1.0f;
constexpr float kGapDip = th::BarMarginY;

// Context menu, in DIPs: 150 wide, three 30 DIP rows between 4 DIP of padding,
// so a row's hover fill never touches the rounded border. Same tokens as the
// panel: BarBg behind, BarBorder around, HoverBg on the row under the pointer.
constexpr float kMenuWidthDip = 150.0f;
constexpr float kMenuRowDip = 30.0f;
constexpr float kMenuPad = 4.0f;
constexpr float kMenuRadius = 8.0f;
constexpr float kMenuTextInset = 8.0f;
constexpr float kMenuHeightDip = kMenuPad * 2.0f + kMenuRowDip * 3.0f;

// Item order is fixed here once: the paint, the hit test and the action all read
// the same list.
enum MenuItemIndex { kMenuConnect = 0, kMenuProperties, kMenuForget, kMenuItemCount };
constexpr const wchar_t* kMenuLabels[kMenuItemCount] = {TrMark(L"Connect"), TrMark(L"Properties"), TrMark(L"Forget")};

// Six rows when there is no status strip. The strip is 24 DIP tall and sits
// between the header and the list, so while it is shown the list loses one row
// and the height stays close to the idle one without ever overlapping.
constexpr int kRowsIdle = 6;
constexpr int kRowsWithStatus = 5;
constexpr float kStatusDip = 24.0f;
constexpr float kStatusTextSize = 11.0f;

// Scrollbar: a 3 DIP rounded thumb on the trailing edge, inside a wider grab
// band because 3 DIP is too thin to hit reliably.
constexpr float kScrollWidth = 3.0f;
constexpr float kScrollGrabWidth = 11.0f;
constexpr float kScrollMinThumb = 16.0f;

// Signal indicator: four bars sharing one baseline, growing left to right.
constexpr float kBarWidth = 3.0f;
constexpr float kBarGap = 2.0f;
constexpr float kBarHeights[4] = {4.0f, 7.0f, 10.0f, 13.0f};
constexpr float kSignalWidth = 4.0f * kBarWidth + 3.0f * kBarGap;
constexpr float kSignalGap = 12.0f;

// Right-hand state cluster.
constexpr float kLockSize = 12.0f;
constexpr float kDotRadius = 3.0f;
constexpr float kDotGap = 8.0f;

// Radio switch in the header: 36x20 track, 8 DIP knob inset 2 DIP, on the right.
// The hit target is taller than the track so it clears the 26 DIP minimum.
constexpr float kSwitchWidth = 36.0f;
constexpr float kSwitchHeight = 20.0f;
constexpr float kSwitchRadius = kSwitchHeight * 0.5f;
constexpr float kSwitchKnobRadius = 8.0f;
constexpr float kSwitchInset = 2.0f;
constexpr float kSwitchGap = 10.0f;
constexpr float kSwitchHitHeight = 26.0f;

// Password form, in DIPs. It replaces the list area while it is open and the
// panel shrinks to the header plus this content, all on the 4/8 rhythm.
constexpr float kFormPadding = 8.0f;
constexpr float kFormTitleDip = 20.0f;
constexpr float kFieldDip = 26.0f;
constexpr float kFieldRadius = 6.0f;
constexpr float kFieldPadX = 8.0f;
constexpr float kEyeDip = 26.0f;
constexpr float kEyeRadiusX = 6.0f;
constexpr float kEyeRadiusY = 4.0f;
constexpr float kEyePupil = 2.0f;
constexpr float kButtonDip = 32.0f;
constexpr float kButtonRadius = 8.0f;
constexpr float kButtonGap = 8.0f;
// The failure reason: one status-sized line under the field, only while the
// attempt has failed, so the form grows by this line and one gap.
constexpr float kErrorDip = 16.0f;
constexpr float kFormHeightDip =
    kFormPadding * 4.0f + kFormTitleDip + kFieldDip + kButtonDip;

// WPA2/WPA3 passphrases are 8 to 63 characters; the upper bound is what the
// field accepts, the lower one is WLAN's to enforce.
constexpr int kPassphraseMax = 63;

// The Connect spinner: a 270-degree arc on a 7 DIP radius, one full turn per
// kSpinnerPeriodMs of wall time, so a revolution reads as busy rather than as a
// strobe.
constexpr float kSpinnerRadius = 7.0f;
constexpr float kSpinnerStroke = 2.0f;
constexpr ULONGLONG kSpinnerPeriodMs = 1200;

// Filled bullet, so the field reads as dots rather than asterisks. It is the
// only character that ever hides the text: 0 in EM_SETPASSWORDCHAR reveals it.
constexpr wchar_t kPasswordBullet = 0x25CF;

// The EDIT's own window procedure, captured before the subclass replaces it. It
// is the only place the field's messages may be forwarded to: DefWindowProc is
// not an EDIT, and answering a control with it turns the field into a bare
// window that silently swallows everything typed (measured: WM_CHAR inserts
// nothing, WM_GETTEXT returns 0). One panel per process, so one field.
WNDPROC g_editProc = nullptr;

bool InsideDip(const D2D1_RECT_F& rect, float x, float y) {
    return x >= rect.left && x <= rect.right && y >= rect.top && y <= rect.bottom;
}

// One menu row, inset by the menu's padding on both sides. The whole row is the
// target, not only its label.
D2D1_RECT_F MenuRowRect(float widthDip, int index) {
    const float top = kMenuPad + static_cast<float>(index) * kMenuRowDip;
    return D2D1::RectF(kMenuPad, top, widthDip - kMenuPad, top + kMenuRowDip);
}

// The theme carries Direct2D colours; a child control needs a GDI one.
COLORREF ToColorRef(const D2D1_COLOR_F& color) {
    const auto channel = [](float value) {
        return static_cast<BYTE>(value * 255.0f + 0.5f);
    };
    return RGB(channel(color.r), channel(color.g), channel(color.b));
}

// 0..100 -> 1..4 bars at the 25/50/75/100 steps; even a 1% network reads as seen.
int FilledBars(int quality) { return std::clamp(1 + quality / 25, 1, 4); }

struct StateCluster {
    D2D1_RECT_F lock{};
    D2D1_POINT_2F dot{};
    bool hasLock = false;
    bool hasDot = false;
};

// Padlock first, then the accent dot on the trailing edge, both inset by kRowInset.
StateCluster ClusterAt(const D2D1_RECT_F& row, const core::WifiNetwork& network) {
    StateCluster cluster;
    const float midY = (row.top + row.bottom) * 0.5f;
    float right = row.right - kRowInset;

    if (network.connected) {
        cluster.hasDot = true;
        cluster.dot = D2D1::Point2F(right - kDotRadius, midY);
        right -= kDotRadius * 2.0f;
    }
    if (network.secure) {
        if (cluster.hasDot) right -= kDotGap;
        cluster.hasLock = true;
        cluster.lock = D2D1::RectF(right - kLockSize, row.top, right, row.bottom);
    }
    return cluster;
}

// The label must stop before the cluster, whatever the cluster turns out to be.
float ClusterLeft(const D2D1_RECT_F& row, const StateCluster& cluster) {
    if (cluster.hasLock) return cluster.lock.left;
    if (cluster.hasDot) return cluster.dot.x - kDotRadius;
    return row.right - kRowInset;
}

} // namespace

bool NetworkPanel::Create(gfx::Device& device, HINSTANCE instance,
                          platform::Network& network, platform::Radio& radio) {
    device_ = &device;
    network_ = &network;
    radio_ = &radio;

    if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                   reinterpret_cast<IUnknown**>(dwrite_.GetAddressOf())))) {
        return false;
    }

    auto make = [&](const wchar_t* family, float size, DWRITE_TEXT_ALIGNMENT align,
                    ComPtr<IDWriteTextFormat>& out) {
        return SUCCEEDED(dwrite_->CreateTextFormat(family, nullptr, DWRITE_FONT_WEIGHT_NORMAL,
                                                   DWRITE_FONT_STYLE_NORMAL,
                                                   DWRITE_FONT_STRETCH_NORMAL, size, L"en-us",
                                                   out.GetAddressOf())) &&
               SUCCEEDED(out->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER)) &&
               SUCCEEDED(out->SetTextAlignment(align));
    };

    if (!make(th::UiFont, 13.0f, DWRITE_TEXT_ALIGNMENT_LEADING, title_)) return false;
    if (!make(th::UiFont, 11.0f, DWRITE_TEXT_ALIGNMENT_TRAILING, count_)) return false;
    if (!make(th::UiFont, 13.0f, DWRITE_TEXT_ALIGNMENT_CENTER, message_)) return false;
    if (!make(th::UiFont, kStatusTextSize, DWRITE_TEXT_ALIGNMENT_LEADING, statusText_)) return false;
    if (!make(th::UiFont, 13.0f, DWRITE_TEXT_ALIGNMENT_LEADING, row_)) return false;
    if (!make(th::UiFont, th::TextSize, DWRITE_TEXT_ALIGNMENT_LEADING, menuItem_)) return false;
    if (!make(th::IconFont, kLockSize, DWRITE_TEXT_ALIGNMENT_CENTER, icons_)) return false;

    // A long SSID trims with an ellipsis instead of wrapping into the row below.
    row_->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    menuItem_->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    statusText_->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    const DWRITE_TRIMMING trimming{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
    if (SUCCEEDED(dwrite_->CreateEllipsisTrimmingSign(row_.Get(), ellipsis_.GetAddressOf()))) {
        row_->SetTrimming(&trimming, ellipsis_.Get());
        statusText_->SetTrimming(&trimming, ellipsis_.Get());
    }

    WNDCLASSEXW windowClass{};
    windowClass.cbSize = sizeof(windowClass);
    windowClass.lpfnWndProc = WndProc;
    windowClass.hInstance = instance;
    windowClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    windowClass.lpszClassName = kClassName;
    if (!RegisterClassExW(&windowClass) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
        return false;
    }

    // Same for the field host, plus an I-beam so the text area reads as editable.
    WNDCLASSEXW fieldClass{};
    fieldClass.cbSize = sizeof(fieldClass);
    fieldClass.lpfnWndProc = FieldProc;
    fieldClass.hInstance = instance;
    fieldClass.hCursor = LoadCursorW(nullptr, IDC_IBEAM);
    fieldClass.lpszClassName = kFieldClassName;
    if (!RegisterClassExW(&fieldClass) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
        return false;
    }

    // And the menu's own class: an arrow, like every other popup of ours.
    WNDCLASSEXW menuClass{};
    menuClass.cbSize = sizeof(menuClass);
    menuClass.lpfnWndProc = MenuProc;
    menuClass.hInstance = instance;
    menuClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    menuClass.lpszClassName = kMenuClassName;
    if (!RegisterClassExW(&menuClass) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
        return false;
    }

    // No WS_EX_NOACTIVATE: the panel is a flyout and has to take the foreground.
    hwnd_ = CreateWindowExW(
        WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOREDIRECTIONBITMAP, kClassName,
        L"BrumaNetwork", WS_POPUP | WS_CLIPCHILDREN, 0, 0, 0, 0, nullptr, nullptr, instance,
        this);
    if (!hwnd_) return false;

    // The field host: never activated, never in the taskbar, always above the
    // panel, but composed like any window so its EDIT is actually drawn.
    field_ = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOACTIVATE,
                             kFieldClassName, L"", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr,
                             instance, this);
    if (!field_) return false;
    SetWindowLongPtrW(field_, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));

    // The field is a native EDIT, filling its host exactly: IME, caret, selection
    // and clipboard come from the system instead of a hand-rolled text input. It
    // stays hidden until a form opens.
    edit_ = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | WS_VISIBLE | ES_LEFT | ES_AUTOHSCROLL, 0, 0, 1, 1,
                            field_, nullptr, instance, nullptr);
    if (!edit_) return false;

    SendMessageW(edit_, EM_SETLIMITTEXT, kPassphraseMax, 0);
    SendMessageW(edit_, EM_SETPASSWORDCHAR, kPasswordBullet, 0);
    ApplyEditFont();

    // The context menu: its own top-level popup, created once and kept hidden. It
    // is WS_EX_NOACTIVATE like the field host, so the panel stays the foreground
    // window and no menu click can hand the keyboard elsewhere.
    menu_ = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOACTIVATE, kMenuClassName,
                            L"", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, instance, this);
    if (!menu_) return false;
    SetWindowLongPtrW(menu_, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));

    // Capture the control's own procedure before replacing it, so the subclass
    // always has the EDIT to forward to. If that fails the window is left stock:
    // a plain EDIT still types, only Enter and Escape would be lost.
    g_editProc = reinterpret_cast<WNDPROC>(GetWindowLongPtrW(edit_, GWLP_WNDPROC));
    if (g_editProc) {
        // The subclass reads the panel from the control itself, never through the
        // parent chain, so no message depends on a lookup that can fail.
        SetWindowLongPtrW(edit_, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
        SetWindowLongPtrW(edit_, GWLP_WNDPROC,
                          reinterpret_cast<LONG_PTR>(&NetworkPanel::EditProc));
    } else {
        core::Log(L"network panel: the password field could not be subclassed");
    }
    editBrush_ = CreateSolidBrush(ToColorRef(th::GroupBg));
    return editBrush_ != nullptr;
}

float NetworkPanel::Dpi() const {
    return DpiOf(hwnd_);
}

float NetworkPanel::DpiOf(HWND hwnd) const {
    const UINT dpi = hwnd ? GetDpiForWindow(hwnd) : 0;
    return dpi ? static_cast<float>(dpi) : 96.0f;
}

void NetworkPanel::LoadNetworks() {
    networks_.clear();
    // A switched-off radio has no scan results; asking WLAN would only return
    // stale entries the panel is not allowed to show.
    if (network_ && !RadioOff()) networks_ = network_->Networks();

    const int total = static_cast<int>(networks_.size());
    wcsncpy_s(countText_, TrN(total, L"{0} network|{0} networks").c_str(), _TRUNCATE);
}

void NetworkPanel::Reload() {
    hoverRow_ = -1;
    scrollDip_ = 0.0f;
    LoadNetworks();
}

// Only a radio that exists and is off blocks the list: when WinRT could not
// reach the radio, WLAN may still enumerate networks and hiding them would be
// worse than a switch that does nothing.
bool NetworkPanel::RadioOff() const {
    return radio_ && radio_->Available() && !radio_->IsOn();
}

void NetworkPanel::Refresh() {
    if (!visible_) return;
    Reload();
    Paint();
}

bool NetworkPanel::FormFailureShown() const {
    return formOpen_ && formSubmitted_ && status_.ssid == formNetwork_.ssid &&
           core::IsFailurePhase(status_.phase);
}

// The attempt belongs to this form only while its phase is one of the two
// in-progress ones: a phase for another SSID is not this form's progress.
bool NetworkPanel::Attempting() const {
    if (!formOpen_ || !formSubmitted_ || status_.ssid != formNetwork_.ssid) return false;
    return status_.phase == core::ConnectionPhase::Connecting ||
           status_.phase == core::ConnectionPhase::Authenticating;
}

// The field follows the attempt it started. Disabled, the EDIT keeps its text
// and still paints itself, so the reason line under it stays visible and the
// typed key survives the failure; nothing can be typed into, selected out of or
// revealed in a key WLAN already holds. Every caller that starts or ends an
// attempt goes through here, so there is no path that leaves the control dead.
void NetworkPanel::SyncFieldEnabled() {
    if (!edit_) return;
    const bool enabled = !Attempting();
    if (!enabled && GetFocus() == edit_) {
        // Disabling the focused control drops the focus on the host, which would
        // leave the form with no keyboard at all. The panel takes it back, and
        // Escape already means Cancel there.
        if (hwnd_) SetFocus(hwnd_);
    }
    EnableWindow(edit_, enabled ? TRUE : FALSE);
}

// One place starts and stops the spinner's clock, and it reads the state instead
// of the event: the timer runs exactly while the panel is on screen and an
// attempt is in progress. Every caller only nudges it after changing that state,
// so a start can never outlive the attempt that caused it.
void NetworkPanel::SyncSpinnerTimer() {
    if (!hwnd_) return;

    const bool running = visible_ && Attempting();
    if (running == spinnerTimerOn_) return;

    if (running) {
        // The angle is measured from here, so every attempt starts at rest.
        spinnerStart_ = GetTickCount64();
        spinnerTimerOn_ = SetTimer(hwnd_, kSpinnerTimerId, kSpinnerIntervalMs, nullptr) != 0;
        if (!spinnerTimerOn_) {
            core::Log(L"network panel: the spinner timer could not start");
        }
    } else {
        KillTimer(hwnd_, kSpinnerTimerId);
        spinnerTimerOn_ = false;
    }
}

void NetworkPanel::SyncStatus() {
    if (!network_) return;

    const core::ConnectionStatus& live = network_->Connection();
    if (live.phase == status_.phase && live.ssid == status_.ssid) return;

    status_ = live;

    if (formOpen_) {
        // The attempt ends when its phase leaves the in-progress pair. The field
        // is given back here, before the reason is selected below, so the
        // selection lands in a live control.
        SyncFieldEnabled();

        // The form owns the flow now: only success sends the user back to the
        // list. A failure keeps the typed key and shows its reason in the form.
        if (!core::IsFailurePhase(status_.phase)) formFailureShown_ = false;

        if (status_.phase == core::ConnectionPhase::Connected &&
            status_.ssid == formNetwork_.ssid) {
            CloseForm();
        } else if (FormFailureShown() && !formFailureShown_) {
            formFailureShown_ = true;
            // The wrong password is already selected, so typing replaces it.
            // The field goes back above the panel first, or the selection is
            // hidden behind it after a click on Connect.
            PlaceEdit();
            SetFocus(edit_);
            SendMessageW(edit_, EM_SETSEL, 0, -1);
        }
    }

    // A new phase is what ends or continues an attempt, so the spinner's clock
    // is told about it here: success, failure and progress all pass through.
    SyncSpinnerTimer();

    // The scan result also carries the connected flag behind the accent dot, so
    // pick up the new link without throwing away the scroll position.
    LoadNetworks();
    if (hoverRow_ >= static_cast<int>(networks_.size())) hoverRow_ = -1;
    // The strip changes how many rows fit: re-clamp the scroll, and while the
    // panel is on screen resize it before the repaint so no row sits under it.
    scrollDip_ = std::clamp(scrollDip_, 0.0f, MaxScrollDip());
    ResizeToHeight();
    Paint();
}

void NetworkPanel::ResizeToHeight() {
    if (!visible_ || !hwnd_) return;

    RECT client{};
    if (!GetClientRect(hwnd_, &client)) return;
    const int heightPx = MulDiv(static_cast<int>(HeightDip()), static_cast<int>(Dpi()), 96);
    if (client.bottom == heightPx) return;

    SetWindowPos(hwnd_, nullptr, 0, 0, client.right, heightPx,
                 SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
}

float NetworkPanel::WidthDip() const {
    RECT client{};
    if (!hwnd_ || !GetClientRect(hwnd_, &client)) return kWidthDip;
    return static_cast<float>(client.right) * 96.0f / Dpi();
}

// The scrolling viewport: below the header (and the status strip), above the
// bottom padding.
//
// Only an attempt in progress earns the strip. A failure is painted inside the
// form that raised it, so with no attempt running the list is shown clean: no
// stale reason survives a closed form, a cancelled one or a reopen, and the row
// count goes back to the idle one.
float NetworkPanel::StripHeightDip() const {
    if (status_.phase == core::ConnectionPhase::Idle) return 0.0f;
    if (core::IsFailurePhase(status_.phase)) return 0.0f;
    return kStatusDip;
}

int NetworkPanel::VisibleRows() const {
    return StripHeightDip() > 0.0f ? kRowsWithStatus : kRowsIdle;
}

// Whole window: header, optional strip, visible rows and the bottom padding.
// While the form is open it replaces the list, so the panel becomes the header
// plus one form: no rows, no strip. A failed attempt adds the reason line.
float NetworkPanel::HeightDip() const {
    if (formOpen_) {
        const float error = FormFailureShown() ? kFormPadding + kErrorDip : 0.0f;
        return kHeaderDip + kFormHeightDip + error;
    }
    return kHeaderDip + StripHeightDip() + static_cast<float>(VisibleRows()) * kRowDip +
           kPadding;
}

float NetworkPanel::VisibleHeightDip() const {
    return static_cast<float>(VisibleRows()) * kRowDip;
}

float NetworkPanel::MaxScrollDip() const {
    const float content = static_cast<float>(networks_.size()) * kRowDip;
    return std::max(0.0f, content - VisibleHeightDip());
}

D2D1_RECT_F NetworkPanel::ListRectDip(float widthDip) const {
    return D2D1::RectF(kPadding, kHeaderDip + StripHeightDip(), widthDip - kPadding,
                       kHeaderDip + StripHeightDip() + VisibleHeightDip());
}

D2D1_RECT_F NetworkPanel::RowRectDip(int index, float widthDip) const {
    const float top = kHeaderDip + StripHeightDip() + static_cast<float>(index) * kRowDip -
                      scrollDip_;
    return D2D1::RectF(kPadding, top, widthDip - kPadding, top + kRowDip);
}

// Right-aligned with the rows, vertically centred in the header.
D2D1_RECT_F NetworkPanel::SwitchRectDip(float widthDip) const {
    const float right = widthDip - kPadding - kRowInset;
    const float top = (kHeaderDip - kSwitchHeight) * 0.5f;
    return D2D1::RectF(right - kSwitchWidth, top, right, top + kSwitchHeight);
}

D2D1_RECT_F NetworkPanel::SwitchHitRectDip(float widthDip) const {
    const D2D1_RECT_F track = SwitchRectDip(widthDip);
    const float midY = (track.top + track.bottom) * 0.5f;
    const float half = kSwitchHitHeight * 0.5f;
    return D2D1::RectF(track.left, midY - half, track.right, midY + half);
}

D2D1_RECT_F NetworkPanel::ScrollTrackRectDip(float widthDip) const {
    const D2D1_RECT_F list = ListRectDip(widthDip);
    const float right = widthDip - kPadding;
    return D2D1::RectF(right - kScrollWidth, list.top, right, list.bottom);
}

D2D1_RECT_F NetworkPanel::ScrollHitRectDip(float widthDip) const {
    const D2D1_RECT_F track = ScrollTrackRectDip(widthDip);
    const float midX = (track.left + track.right) * 0.5f;
    const float half = kScrollGrabWidth * 0.5f;
    return D2D1::RectF(midX - half, track.top, midX + half, track.bottom);
}

// Proportional thumb, never shorter than kScrollMinThumb so it stays grabbable.
D2D1_RECT_F NetworkPanel::ThumbRectDip(float widthDip, float trackHeightDip) const {
    const D2D1_RECT_F track = ScrollTrackRectDip(widthDip);
    const float maxScroll = MaxScrollDip();
    if (maxScroll <= 0.0f || trackHeightDip <= 0.0f) return D2D1::RectF();

    const float thumbHeight = std::min(
        trackHeightDip, std::max(kScrollMinThumb, trackHeightDip * VisibleHeightDip() /
                                                       (VisibleHeightDip() + maxScroll)));
    const float travel = trackHeightDip - thumbHeight;
    const float top = track.top + (travel > 0.0f ? scrollDip_ / maxScroll * travel : 0.0f);
    return D2D1::RectF(track.left, top, track.right, top + thumbHeight);
}

// Form content is inset like a row's content, so the SSID, the field and the
// buttons line up with the labels above them.
D2D1_RECT_F NetworkPanel::FormTitleRectDip(float widthDip) const {
    const float left = kPadding + kRowInset;
    const float top = kHeaderDip + kFormPadding;
    return D2D1::RectF(left, top, widthDip - kPadding - kRowInset, top + kFormTitleDip);
}

D2D1_RECT_F NetworkPanel::FieldRectDip(float widthDip) const {
    const D2D1_RECT_F title = FormTitleRectDip(widthDip);
    const float top = title.bottom + kFormPadding;
    return D2D1::RectF(title.left, top, title.right, top + kFieldDip);
}

// Inside the field's trailing edge: the eye reads as part of the field.
D2D1_RECT_F NetworkPanel::EyeRectDip(float widthDip) const {
    const D2D1_RECT_F field = FieldRectDip(widthDip);
    return D2D1::RectF(field.right - kEyeDip, field.top, field.right, field.bottom);
}

// Where the native control sits: the field minus its left padding and the eye.
D2D1_RECT_F NetworkPanel::EditRectDip(float widthDip) const {
    const D2D1_RECT_F field = FieldRectDip(widthDip);
    const D2D1_RECT_F eye = EyeRectDip(widthDip);
    return D2D1::RectF(field.left + kFieldPadX, field.top, eye.left - kFormPadding,
                       field.bottom);
}

D2D1_RECT_F NetworkPanel::FormMessageRectDip(float widthDip) const {
    const D2D1_RECT_F field = FieldRectDip(widthDip);
    const float top = field.bottom + kFormPadding;
    return D2D1::RectF(field.left, top, field.right, top + kErrorDip);
}

// Without a failure the buttons sit right under the field; with one they clear
// the reason line, which is why the whole form is one line taller then.
float NetworkPanel::FormButtonsTopDip(float widthDip) const {
    if (FormFailureShown()) return FormMessageRectDip(widthDip).bottom + kFormPadding;
    return FieldRectDip(widthDip).bottom + kFormPadding;
}

D2D1_RECT_F NetworkPanel::CancelRectDip(float widthDip) const {
    const D2D1_RECT_F field = FieldRectDip(widthDip);
    const float mid = (field.left + field.right) * 0.5f;
    const float top = FormButtonsTopDip(widthDip);
    return D2D1::RectF(field.left, top, mid - kButtonGap * 0.5f, top + kButtonDip);
}

D2D1_RECT_F NetworkPanel::ConnectRectDip(float widthDip) const {
    const D2D1_RECT_F field = FieldRectDip(widthDip);
    const float mid = (field.left + field.right) * 0.5f;
    const float top = FormButtonsTopDip(widthDip);
    return D2D1::RectF(mid + kButtonGap * 0.5f, top, field.right, top + kButtonDip);
}

void NetworkPanel::ScrollTo(float offsetDip) {
    scrollDip_ = std::clamp(offsetDip, 0.0f, MaxScrollDip());
}

// Maps the thumb's travel onto the scroll range, so the thumb tracks the pointer.
void NetworkPanel::ScrollThumbTo(float yDip) {
    const D2D1_RECT_F track = ScrollTrackRectDip(WidthDip());
    const float trackHeight = track.bottom - track.top;
    const D2D1_RECT_F thumb = ThumbRectDip(WidthDip(), trackHeight);
    const float thumbHeight = thumb.bottom - thumb.top;
    const float travel = trackHeight - thumbHeight;
    if (travel <= 0.0f) return;

    const float top =
        std::clamp(yDip - dragOffsetDip_, track.top, track.top + travel);
    ScrollTo((top - track.top) / travel * MaxScrollDip());
}

int NetworkPanel::RowAt(float xDip, float yDip) const {
    const D2D1_RECT_F list = ListRectDip(WidthDip());
    if (yDip < list.top || yDip >= list.bottom) return -1;

    // Scroll offset is part of the hit test: a row scrolled above the list top
    // or below its bottom can never be the hovered one.
    const float contentY = yDip - list.top + scrollDip_;
    const int index = static_cast<int>(contentY / kRowDip);
    if (index < 0 || index >= static_cast<int>(networks_.size())) return -1;

    const D2D1_RECT_F row = RowRectDip(index, WidthDip());
    if (xDip < row.left || xDip > row.right) return -1;
    return index;
}

void NetworkPanel::OpenForm(const core::WifiNetwork& network) {
    if (!edit_) return;

    formOpen_ = true;
    formNetwork_ = network;
    reveal_ = false;
    formSubmitted_ = false;
    formFailureShown_ = false;
    hoverRow_ = -1;
    // No attempt is this form's yet, so the field starts live.
    SyncFieldEnabled();

    SetWindowTextW(edit_, L"");
    SendMessageW(edit_, EM_SETPASSWORDCHAR, kPasswordBullet, 0);
    ResizeToHeight();
    PlaceEdit();
    // Do not steal focus here: the field lives in its own top-level host, and
    // focusing it hands the foreground to that host instead of to the panel,
    // which reads as a click-away. The field takes the keyboard when the user
    // clicks it.
    Paint();
}

void NetworkPanel::CloseForm() {
    if (!formOpen_) return;

    formOpen_ = false;
    // However the form ends (cancel, success, panel hidden, reopened) the attempt
    // is over, so the field is enabled again before it is hidden or wiped: a
    // control that still owns text must never be left disabled.
    SyncFieldEnabled();
    // No attempt belongs to this form any more, so its spinner stops here.
    SyncSpinnerTimer();
    if (edit_) {
        // Wipe what was typed before the control disappears: nothing outside this
        // panel ever reads the field, and no copy of the key is kept.
        SetWindowTextW(edit_, L"");
    }
    if (field_) ShowWindow(field_, SW_HIDE);
    formNetwork_ = {};
    reveal_ = false;
    formSubmitted_ = false;
    formFailureShown_ = false;
    hoverRow_ = -1;
    ResizeToHeight();
    // The field held the keyboard; hiding it must not leave the panel unable to
    // take Escape for the list below it.
    if (visible_) SetFocus(hwnd_);
}

// Enter, or the Connect button. The key is copied out of the control, handed to
// WLAN, and wiped: it is never logged, stored or kept in the panel. The form
// stays open while the attempt runs, with the typed key in place and the field
// and the button inert; SyncStatus decides from the phase whether it closes or
// shows a reason.
void NetworkPanel::SubmitForm() {
    if (!formOpen_ || !edit_) return;
    // One attempt at a time: a second Enter or click while the first is running
    // must not start another one or look like a failure.
    if (Attempting()) return;

    const int length = GetWindowTextLengthW(edit_);
    if (length <= 0) {
        // An empty key is not a password; leave the form up instead of starting
        // an attempt WLAN would reject.
        SetFocus(edit_);
        return;
    }

    std::wstring key(static_cast<size_t>(length) + 1, L'\0');
    GetWindowTextW(edit_, key.data(), length + 1);
    key.resize(static_cast<size_t>(length));

    if (network_) network_->ConnectNew(formNetwork_, key);

    // From here the phase this form sees is its own attempt, not whatever the
    // strip was showing before it opened.
    formSubmitted_ = true;
    // The attempt starts on this click. The spinner is told here and not only
    // through SyncStatus below, because that one returns early when the platform
    // already reports an in-progress phase for this SSID.
    SyncSpinnerTimer();

    SecureZeroMemory(key.data(), key.size() * sizeof(wchar_t));
    key.clear();

    // ConnectNew sets the phase synchronously, so the strip appears on this click.
    SyncStatus();
    // The form owns an attempt from here: the field is disabled for its whole
    // duration, so neither Enter nor a paste can reach a key WLAN already holds.
    SyncFieldEnabled();
}

void NetworkPanel::CancelForm() {
    if (!formOpen_) return;
    // Backing out must leave nothing behind, even a profile an earlier attempt
    // created that has not been resolved yet.
    if (network_) network_->CancelCreatedProfile();
    CloseForm();
    Paint();
}

// Moves the field host over the painted field and sizes the EDIT to fill it. The
// host is a top-level window, so its position is in screen pixels while every
// rect here is in DIPs.
void NetworkPanel::PlaceEdit() {
    if (!edit_ || !field_ || !hwnd_) return;
    if (!formOpen_) {
        ShowWindow(field_, SW_HIDE);
        return;
    }

    const float dpi = Dpi();
    const auto px = [dpi](float dip) {
        return static_cast<int>(dip * dpi / 96.0f + 0.5f);
    };
    const D2D1_RECT_F rect = EditRectDip(WidthDip());

    POINT origin{0, 0};
    if (!ClientToScreen(hwnd_, &origin)) return;
    const int width = px(rect.right - rect.left);
    const int height = px(rect.bottom - rect.top);

    // Raised above the panel: both are topmost, so the field must be re-asserted
    // each time the form opens.
    SetWindowPos(field_, HWND_TOPMOST, origin.x + px(rect.left), origin.y + px(rect.top),
                 width, height, SWP_NOACTIVATE | SWP_SHOWWINDOW);
    // The host's own surface never shows: the control covers its whole client.
    SetWindowPos(edit_, nullptr, 0, 0, width, height, SWP_NOACTIVATE | SWP_NOZORDER);
}

// 12 DIP at the window's DPI, the size the DWrite formats use. Negative height is
// the character height GDI wants, not the point size.
void NetworkPanel::ApplyEditFont() {
    if (!edit_) return;

    LOGFONTW font{};
    font.lfHeight = -MulDiv(12, static_cast<int>(Dpi()), 96);
    font.lfWeight = FW_NORMAL;
    font.lfCharSet = DEFAULT_CHARSET;
    font.lfQuality = CLEARTYPE_QUALITY;
    wcscpy_s(font.lfFaceName, th::UiFont);

    HFONT next = CreateFontIndirectW(&font);
    if (!next) return;
    if (editFont_) DeleteObject(editFont_);
    editFont_ = next;
    SendMessageW(edit_, WM_SETFONT, reinterpret_cast<WPARAM>(editFont_), TRUE);
}

void NetworkPanel::SetReveal(bool reveal) {
    reveal_ = reveal;
    if (edit_) {
        // 0 removes the password character, so the same text becomes readable
        // without being copied anywhere; kPasswordBullet puts the same mask
        // back. The control keeps its text either way.
        DWORD start = 0;
        DWORD end = 0;
        SendMessageW(edit_, EM_GETSEL, reinterpret_cast<WPARAM>(&start),
                     reinterpret_cast<LPARAM>(&end));
        SendMessageW(edit_, EM_SETPASSWORDCHAR, reveal ? 0 : kPasswordBullet, 0);
        // The control re-lays the text out for the new mask, so the caret and
        // the selection are put back explicitly and the typing position never
        // moves with the toggle.
        SendMessageW(edit_, EM_SETSEL, static_cast<WPARAM>(start),
                     static_cast<LPARAM>(end));
        // EM_SETPASSWORDCHAR does not repaint the control (measured: the update
        // region stays empty), and the panel's own repaint never reaches the
        // EDIT, so the new state is drawn here and now.
        InvalidateRect(edit_, nullptr, TRUE);
        UpdateWindow(edit_);
    }
    // The click on the eye activated the panel, which raised it above the field
    // host: the control is put back on top, or the toggle is invisible.
    PlaceEdit();
    Paint();
}

// The menu opens at the pointer, sized in the panel's DIPs, clamped to the
// monitor that holds the pointer with the same margin the panel uses. It is
// shown last and topmost: the panel is topmost too, so the window shown last is
// the one on top.
void NetworkPanel::OpenMenu(const core::WifiNetwork& network, POINT pointerPx) {
    if (!menu_ || !device_) return;

    menuNetwork_ = network;
    menuHover_ = -1;
    menuTrackingMouse_ = false;
    menuOpen_ = true;

    const float dpi = Dpi();
    const auto px = [dpi](float dip) {
        return MulDiv(static_cast<int>(dip), static_cast<int>(dpi), 96);
    };
    const int widthPx = px(kMenuWidthDip);
    const int heightPx = px(kMenuHeightDip);

    int left = pointerPx.x;
    int top = pointerPx.y;
    const HMONITOR monitor = MonitorFromPoint(pointerPx, MONITOR_DEFAULTTONEAREST);
    MONITORINFO info{};
    info.cbSize = sizeof(info);
    if (GetMonitorInfoW(monitor, &info)) {
        const int margin = px(th::BarMarginX);
        left = std::clamp(left, static_cast<int>(info.rcMonitor.left) + margin,
                          static_cast<int>(info.rcMonitor.right) - margin - widthPx);
        top = std::clamp(top, static_cast<int>(info.rcMonitor.top) + margin,
                         static_cast<int>(info.rcMonitor.bottom) - margin - heightPx);
    }

    SetWindowPos(menu_, HWND_TOPMOST, left, top, widthPx, heightPx,
                 SWP_NOACTIVATE | SWP_SHOWWINDOW);
    MenuPaint();
}

// Every dismissal lands here: an item was chosen, the click was outside, Escape
// was pressed, or the panel is going away. Hiding the window is enough; the next
// open re-places it.
void NetworkPanel::CloseMenu() {
    // The hidden menu keeps the mouse capture unless it is released: measured,
    // GetCapture() still answered the hidden window. Left alone, every later
    // click goes to a window nobody can see and the panel looks frozen — the
    // bug "Remove device" had, and this menu takes the capture the same way.
    if (menu_ && GetCapture() == menu_) ReleaseCapture();

    if (!menuOpen_) return;

    menuOpen_ = false;
    menuHover_ = -1;
    menuTrackingMouse_ = false;
    menuNetwork_ = {};
    if (menu_) ShowWindow(menu_, SW_HIDE);
}

void NetworkPanel::MenuPaint() {
    if (!device_ || !menu_) return;

    RECT client{};
    GetClientRect(menu_, &client);
    if (client.right <= 0 || client.bottom <= 0) return;

    if (!menuSurface_.Valid()) {
        if (!menuSurface_.Attach(*device_, menu_, client.right, client.bottom, DpiOf(menu_))) {
            return;
        }
    } else if (!menuSurface_.Resize(*device_, client.right, client.bottom)) {
        return;
    }

    menuSurface_.Draw(*device_, [&](ID2D1DeviceContext* context, float width, float height) {
        ComPtr<ID2D1SolidColorBrush> background, border, hover, text;
        context->CreateSolidColorBrush(th::Surface(), background.GetAddressOf());
        context->CreateSolidColorBrush(th::BarBorder, border.GetAddressOf());
        context->CreateSolidColorBrush(th::HoverBg, hover.GetAddressOf());
        context->CreateSolidColorBrush(th::Text, text.GetAddressOf());

        // Half the stroke would be clipped if the border sat on the surface edge.
        const float half = kStrokeWidth * 0.5f;
        const D2D1_ROUNDED_RECT menu =
            ui::RoundedRect(D2D1::RectF(half, half, width - half, height - half), kMenuRadius);
        ui::FillPill(context, background.Get(), menu);
        ui::StrokePill(context, border.Get(), menu, kStrokeWidth);

        for (int i = 0; i < kMenuItemCount; ++i) {
            const D2D1_RECT_F row = MenuRowRect(width, i);
            if (i == menuHover_) {
                ui::FillPill(context, hover.Get(), ui::RoundedRect(row, kRowRadius));
            }
            ui::DrawGlyph(context, Tr(kMenuLabels[i]), menuItem_.Get(), text.Get(),
                          D2D1::RectF(row.left + kMenuTextInset, row.top, row.right, row.bottom));
        }
    });
}

void NetworkPanel::MenuHover(int index) {
    if (index == menuHover_) return;
    menuHover_ = index;
    MenuPaint();
}

int NetworkPanel::MenuItemAt(float xDip, float yDip) const {
    RECT client{};
    if (!menu_ || !GetClientRect(menu_, &client)) return -1;
    const float widthDip = static_cast<float>(client.right) * 96.0f / DpiOf(menu_);

    for (int i = 0; i < kMenuItemCount; ++i) {
        if (InsideDip(MenuRowRect(widthDip, i), xDip, yDip)) return i;
    }
    return -1;
}

// The three items. Connect is the same join a left click on a saved row runs;
// Forget rebuilds the list from Windows, which is where hasProfile comes from,
// so the row keeps its place and its scroll offset and loses its saved marker.
void NetworkPanel::RunMenuItem(int index) {
    const core::WifiNetwork item = menuNetwork_;
    CloseMenu();

    switch (index) {
    case kMenuConnect:
        if (network_) network_->ConnectSaved(item.ssid);
        // The platform sets the phase synchronously, so the strip moves on the
        // same click instead of on the next WLAN notification.
        SyncStatus();
        return;
    case kMenuProperties:
        // The profile editor belongs to one saved profile, so it opens for the
        // row's own network instead of for the adapter.
        if (network_) {
                // The profile editor is a modal dialog created on this thread; it only
                // activates if this process owns the foreground when it is created.
                platform::BringToFront(hwnd_);
                network_->OpenProfileProperties(item.ssid, hwnd_);
            }
        return;
    case kMenuForget:
        if (!network_ || !network_->ForgetProfile(item.ssid)) return;
        LoadNetworks();
        if (hoverRow_ >= static_cast<int>(networks_.size())) hoverRow_ = -1;
        scrollDip_ = std::clamp(scrollDip_, 0.0f, MaxScrollDip());
        Paint();
        return;
    case kMenuItemCount:
        return;
    }
}

bool NetworkPanel::Show(float dpi, const RECT& iconPx, const RECT& barPx) {
    if (!hwnd_ || !device_) return false;

    // A form left open by a previous showing is cancelled like Cancel does, so
    // its typed key and the profile its attempt created never survive a reopen.
    if (formOpen_) {
        if (network_) network_->CancelCreatedProfile();
        CloseForm();
    }
    Reload();
    // The panel can open long after the last poll: start from the real phase so
    // the strip and the row count match on the first paint.
    if (network_) status_ = network_->Connection();

    const auto px = [dpi](float dip) {
        return MulDiv(static_cast<int>(dip), static_cast<int>(dpi), 96);
    };

    const int widthPx = px(kWidthDip);
    const int heightPx = px(HeightDip());
    int left = (iconPx.left + iconPx.right) / 2 - widthPx / 2;
    int top = barPx.bottom + px(kGapDip);

    // Keep the whole panel on the monitor that owns the bar.
    const HMONITOR monitor = MonitorFromRect(&barPx, MONITOR_DEFAULTTONEAREST);
    MONITORINFO info{};
    info.cbSize = sizeof(info);
    if (GetMonitorInfoW(monitor, &info)) {
        const int margin = px(th::BarMarginX);
        left = std::clamp(left, static_cast<int>(info.rcMonitor.left) + margin,
                          static_cast<int>(info.rcMonitor.right) - margin - widthPx);
        top = std::clamp(top, static_cast<int>(info.rcMonitor.top) + margin,
                         static_cast<int>(info.rcMonitor.bottom) - margin - heightPx);
    }

    motion_.Cancel(hwnd_);
    SetWindowPos(hwnd_, HWND_TOPMOST, left, top, widthPx, heightPx, SWP_NOACTIVATE);
    // The panel may land on a monitor with another DPI than the one it was
    // created on; the native field does not follow that on its own.
    ApplyEditFont();
    Paint();
    motion_.Prepare(*device_, surface_, PanelMotion::PivotFor(iconPx, left, widthPx));
    SetWindowPos(hwnd_, HWND_TOPMOST, left, top, widthPx, heightPx,
                 SWP_NOACTIVATE | SWP_SHOWWINDOW);
    // The panel is a flyout: taking the foreground is what gives it the
    // click-away that closes it and the keyboard for Escape and the form. The
    // call goes through AttachThreadInput because a process that is not the
    // foreground owner is refused (see platform/focus.h).
    platform::BringToFront(hwnd_);
    visible_ = surface_.Valid();
    if (visible_) motion_.Open(hwnd_, *device_, surface_);
    return visible_;
}

void NetworkPanel::Hide() {
    if (!visible_) return;
    if (draggingThumb_) {
        ReleaseCapture();
        draggingThumb_ = false;
    }

    // A form left open is cancelled, not merely closed: hiding the panel drops
    // the typed key and the profile this form's attempt created, exactly as the
    // Cancel button does. Before the window goes, so nothing flashes.
    if (formOpen_ && network_) network_->CancelCreatedProfile();

    // Closing a form resizes the window back to the list's height, which must not
    // show over the fade: with a form open the panel goes at once, as it always did.
    const bool fades = !formOpen_;
    visible_ = false;
    if (!fades || !motion_.Close(hwnd_, *device_, surface_)) {
        motion_.Cancel(hwnd_);
        ShowWindow(hwnd_, SW_HIDE);
    }
    // The menu goes with the panel: it belongs to a row of a list that is no
    // longer on screen, and nothing may outlive the window that owns it.
    CloseMenu();
    // Nothing on screen is left to turn, so the spinner's clock stops before the
    // window goes: a hidden panel must not keep a timer awake.
    SyncSpinnerTimer();
    // Closed after hiding: this wipes the typed key, and the resize back to the
    // list height must not flash over another window.
    CloseForm();
    if (field_) ShowWindow(field_, SW_HIDE);
    hoverRow_ = -1;
}

// SetTimer with the same identifier replaces the pending one, so a deactivation
// of the field host and one of the panel collapse into a single check.
void NetworkPanel::ArmHideCheck() {
    if (!visible_ || !hwnd_) return;
    SetTimer(hwnd_, kHideCheckTimerId, kHideCheckMs, nullptr);
}

// The deferred half of the click-away: the foreground at this moment decides,
// never the one that caused the deactivation. The panel is ours when it is the
// foreground. The field host is ours while its EDIT holds the keyboard, which is
// what typing in the form looks like, and while that EDIT is disabled for an
// attempt, because the focus left it on our own doing: the host is
// WS_EX_NOACTIVATE, so it cannot take the foreground back once another
// application has it.
void NetworkPanel::HideIfOutside() {
    if (!visible_) return;

    const HWND foreground = GetForegroundWindow();
    // A handover with no window on top yet says nothing; the next click that
    // matters arms another check.
    if (!foreground) return;
    if (GetAncestor(foreground, GA_ROOT) == hwnd_) return;
    if (field_ && edit_ && GetAncestor(foreground, GA_ROOT) == field_ &&
        (GetFocus() == edit_ || !IsWindowEnabled(edit_))) {
        return;
    }

    // The desktop window that holds the foreground for a moment while a click is
    // still being routed is not a click on another application.
    wchar_t cls[64] = L"";
    GetClassNameW(foreground, cls, 64);
    if (wcscmp(cls, L"ForegroundStaging") == 0) return;

    Hide();
}

void NetworkPanel::Tick() {
    if (!visible_) return;

    // The Connect spinner has a 16 ms timer of its own and reads the wall clock,
    // so this tick never turns it. WLAN reports progress on its own thread and
    // Poll() has already folded it into the platform status by the time the bar's
    // timer calls this: folding that phase in is all this tick does, and that is
    // what starts or ends an attempt and repaints on a change.
    SyncStatus();
}

// Built once, around the origin: a 270-degree clockwise arc of kSpinnerRadius, so
// the quarter gap shows the rotation instead of a closed ring. DrawSpinner moves
// it onto the button and turns it there.
ID2D1PathGeometry* NetworkPanel::SpinnerArc() {
    if (spinnerArc_ || !device_ || !device_->d2dFactory) return spinnerArc_.Get();
    if (FAILED(device_->d2dFactory->CreatePathGeometry(spinnerArc_.GetAddressOf()))) {
        return nullptr;
    }

    ComPtr<ID2D1GeometrySink> sink;
    if (FAILED(spinnerArc_->Open(&sink))) {
        spinnerArc_.Reset();
        return nullptr;
    }

    const float radius = kSpinnerRadius;
    sink->BeginFigure(D2D1::Point2F(radius, 0.0f), D2D1_FIGURE_BEGIN_HOLLOW);
    sink->AddArc(D2D1::ArcSegment(D2D1::Point2F(0.0f, -radius), D2D1::SizeF(radius, radius),
                                 0.0f, D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_LARGE));
    sink->EndFigure(D2D1_FIGURE_END_OPEN);
    if (FAILED(sink->Close())) {
        spinnerArc_.Reset();
        return nullptr;
    }
    return spinnerArc_.Get();
}

void NetworkPanel::DrawSpinner(ID2D1DeviceContext* context, ID2D1Brush* brush,
                               const D2D1_RECT_F& button) {
    ID2D1PathGeometry* arc = SpinnerArc();
    if (!context || !brush || !arc) return;

    const D2D1_POINT_2F center =
        D2D1::Point2F((button.left + button.right) * 0.5f, (button.top + button.bottom) * 0.5f);
    // The surface draw leaves a translation in the transform; the rotation is
    // composed with it rather than replacing it, and put back afterwards.
    D2D1::Matrix3x2F base;
    context->GetTransform(&base);
    // One turn per kSpinnerPeriodMs of wall time, counted from the attempt's
    // start: the arc follows the clock, so a timer that fires late or not at all
    // costs frames and never speed. The remainder keeps the number small enough
    // that the float conversion stays exact.
    const ULONGLONG elapsed = GetTickCount64() - spinnerStart_;
    const float angle = 360.0f * static_cast<float>(elapsed % kSpinnerPeriodMs) /
                        static_cast<float>(kSpinnerPeriodMs);
    // The arc is built around the origin and never moved, so the turn has to be
    // composed with a translation to the button centre. Rotation alone left it at
    // the surface's top-left corner and then swung it off the surface, which is
    // why the pill looked empty for the whole attempt.
    const D2D1::Matrix3x2F turn = D2D1::Matrix3x2F::Rotation(angle) *
                                  D2D1::Matrix3x2F::Translation(center.x, center.y);
    context->SetTransform(turn * base);
    context->DrawGeometry(arc, brush, kSpinnerStroke);
    context->SetTransform(base);
}

void NetworkPanel::Paint() {
    if (!device_ || !hwnd_) return;

    RECT client{};
    GetClientRect(hwnd_, &client);
    if (client.right <= 0 || client.bottom <= 0) return;

    if (!surface_.Valid()) {
        if (!surface_.Attach(*device_, hwnd_, client.right, client.bottom, Dpi())) return;
    } else if (!surface_.Resize(*device_, client.right, client.bottom)) {
        return;
    }

    surface_.Draw(*device_, [&](ID2D1DeviceContext* context, float width, float height) {
        ComPtr<ID2D1SolidColorBrush> background, border, hover, group, text, dim, accent,
            danger;
        context->CreateSolidColorBrush(th::Surface(), background.GetAddressOf());
        context->CreateSolidColorBrush(th::BarBorder, border.GetAddressOf());
        context->CreateSolidColorBrush(th::HoverBg, hover.GetAddressOf());
        context->CreateSolidColorBrush(th::GroupBg, group.GetAddressOf());
        context->CreateSolidColorBrush(th::Text, text.GetAddressOf());
        context->CreateSolidColorBrush(th::TextDim, dim.GetAddressOf());
        context->CreateSolidColorBrush(th::Accent, accent.GetAddressOf());
        context->CreateSolidColorBrush(th::Danger, danger.GetAddressOf());

        // Half the stroke would be clipped if the border sat on the surface edge.
        const float half = kStrokeWidth * 0.5f;
        const D2D1_ROUNDED_RECT panel =
            ui::RoundedRect(D2D1::RectF(half, half, width - half, height - half), kRadius);
        ui::FillPill(context, background.Get(), panel);
        ui::StrokePill(context, border.Get(), panel, kStrokeWidth);

        const D2D1_RECT_F header = D2D1::RectF(kPadding + kRowInset, 0.0f,
                                               width - kPadding - kRowInset, kHeaderDip);
        ui::DrawGlyph(context, L"Wi-Fi", title_.Get(), text.Get(), header);

        // The count stops before the switch instead of running under it.
        const D2D1_RECT_F track = SwitchRectDip(width);
        const bool radioOn = radio_ && radio_->IsOn();
        if (!formOpen_) {
            ui::DrawGlyph(context, countText_, count_.Get(), dim.Get(),
                          D2D1::RectF(header.left, header.top, track.left - kSwitchGap,
                                      header.bottom));
        }

        ui::FillPill(context, radioOn ? accent.Get() : group.Get(),
                     ui::RoundedRect(track, kSwitchRadius));
        const float knobInset = kSwitchInset + kSwitchKnobRadius;
        const float knobX = radioOn ? track.right - knobInset : track.left + knobInset;
        ui::DrawDot(context, text.Get(), D2D1::Point2F(knobX, (track.top + track.bottom) * 0.5f),
                    kSwitchKnobRadius);

        // The form replaces the list: SSID title, field with its eye, the
        // failure line once the attempt failed, and the two buttons. The EDIT
        // control is a child window painted by the system, so only its
        // background and its neighbours belong here.
        if (formOpen_) {
            const D2D1_RECT_F formTitle = FormTitleRectDip(width);
            ui::DrawGlyph(context, formNetwork_.ssid.c_str(), row_.Get(), text.Get(), formTitle);

            const D2D1_RECT_F field = FieldRectDip(width);
            ui::FillPill(context, group.Get(), ui::RoundedRect(field, kFieldRadius));

            // The reason the last attempt failed, on one line under the field.
            // The form's height already reserved it, so it never covers anything.
            if (FormFailureShown()) {
                ui::DrawGlyph(context, core::PhaseLabel(status_.phase), statusText_.Get(),
                              danger.Get(), FormMessageRectDip(width));
            }

            // Drawn, not a glyph: an icon font code point cannot be verified here,
            // an ellipse with a pupil always renders. The slash appears while the
            // text is concealed.
            const D2D1_RECT_F eye = EyeRectDip(width);
            const D2D1_POINT_2F eyeCenter =
                D2D1::Point2F((eye.left + eye.right) * 0.5f, (eye.top + eye.bottom) * 0.5f);
            context->DrawEllipse(D2D1::Ellipse(eyeCenter, kEyeRadiusX, kEyeRadiusY), dim.Get(),
                                 kStrokeWidth);
            ui::DrawDot(context, dim.Get(), eyeCenter, kEyePupil);
            if (!reveal_) {
                context->DrawLine(
                    D2D1::Point2F(eyeCenter.x - kEyeRadiusX, eyeCenter.y + kEyeRadiusY + 1.0f),
                    D2D1::Point2F(eyeCenter.x + kEyeRadiusX, eyeCenter.y - kEyeRadiusY - 1.0f),
                    dim.Get(), kStrokeWidth);
            }

            const D2D1_RECT_F cancel = CancelRectDip(width);
            ui::FillPill(context, group.Get(), ui::RoundedRect(cancel, kButtonRadius));
            ui::DrawGlyph(context, Tr(L"Cancel"), message_.Get(), text.Get(), cancel);

            const D2D1_RECT_F connect = ConnectRectDip(width);
            if (Attempting()) {
                // Disabled while the attempt runs: the accent fill and the label
                // go, and the spinner turns inside a GroupBg pill. Accent on
                // GroupBg measures about 5:1, over the 3:1 a graphic needs, and
                // the disabled pill stays darker than the live accent one, so it
                // never reads as clickable.
                ui::FillPill(context, group.Get(), ui::RoundedRect(connect, kButtonRadius));
                DrawSpinner(context, accent.Get(), connect);
            } else {
                ui::FillPill(context, accent.Get(), ui::RoundedRect(connect, kButtonRadius));
                ui::DrawGlyph(context, Tr(L"Connect"), message_.Get(), background.Get(), connect);
            }
            return;
        }

        // The status strip sits between the header and the list: one line, dim,
        // for an attempt still in progress. The layout already reserved its
        // height, so it can never cover a row. A failure never reaches here:
        // StripHeightDip() refuses it, which is what keeps a stale password
        // error out of the list.
        if (StripHeightDip() > 0.0f) {
            ui::DrawGlyph(context, core::PhaseLabel(status_.phase), statusText_.Get(),
                          dim.Get(),
                          D2D1::RectF(kPadding + kRowInset, kHeaderDip,
                                      width - kPadding - kRowInset, kHeaderDip + kStatusDip));
        }

        // Rows scroll under the header and past the bottom padding, so the list
        // is clipped: a partly visible row is cut, never bled outside.
        const D2D1_RECT_F list = ListRectDip(width);
        const int count = static_cast<int>(networks_.size());
        context->PushAxisAlignedClip(list, D2D1_ANTIALIAS_MODE_ALIASED);
        if (RadioOff()) {
            ui::DrawGlyph(context, Tr(L"Wi-Fi is off"), message_.Get(), dim.Get(), list);
        }
        for (int i = 0; i < count; ++i) {
            const core::WifiNetwork& network = networks_[static_cast<size_t>(i)];
            const D2D1_RECT_F row = RowRectDip(i, width);
            if (row.bottom <= list.top || row.top >= list.bottom) continue;

            // Every row does something now: disconnect, connect, or open the
            // password form.
            if (i == hoverRow_) {
                ui::FillPill(context, hover.Get(), ui::RoundedRect(row, kRowRadius));
            }

            const float midY = (row.top + row.bottom) * 0.5f;

            // Signal: the tallest bar is centred, the rest grow from its baseline.
            const float signalLeft = row.left + kRowInset;
            const float baseline = midY + kBarHeights[3] * 0.5f;
            const int filled = FilledBars(network.signalQuality);
            for (int bar = 0; bar < 4; ++bar) {
                const float left = signalLeft + static_cast<float>(bar) * (kBarWidth + kBarGap);
                const D2D1_RECT_F rect = D2D1::RectF(left, baseline - kBarHeights[bar],
                                                     left + kBarWidth, baseline);
                ui::FillPill(context, bar < filled ? text.Get() : group.Get(),
                             ui::RoundedRect(rect, kBarWidth * 0.5f));
            }

            const StateCluster cluster = ClusterAt(row, network);
            const float labelLeft = signalLeft + kSignalWidth + kSignalGap;
            const float labelRight = ClusterLeft(row, cluster) - kSignalGap;
            ui::DrawGlyph(context, network.ssid.c_str(), row_.Get(), text.Get(),
                          D2D1::RectF(labelLeft, row.top, labelRight, row.bottom));

            if (cluster.hasLock) {
                ui::DrawGlyph(context, th::glyph::Lock, icons_.Get(), dim.Get(), cluster.lock);
            }
            if (cluster.hasDot) {
                ui::DrawDot(context, accent.Get(), cluster.dot, kDotRadius);
            }
        }
        context->PopAxisAlignedClip();

        // No scrollbar when everything fits; otherwise it rides the list height.
        if (MaxScrollDip() > 0.0f) {
            const float listHeight = list.bottom - list.top;
            ui::FillPill(context, group.Get(),
                         ui::RoundedRect(ScrollTrackRectDip(width), kScrollWidth * 0.5f));
            ui::FillPill(context, dim.Get(),
                         ui::RoundedRect(ThumbRectDip(width, listHeight), kScrollWidth * 0.5f));
        }
    });
}

LRESULT CALLBACK NetworkPanel::WndProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
    if (message == WM_NCCREATE) {
        const auto* create = reinterpret_cast<const CREATESTRUCTW*>(lParam);
        auto* self = static_cast<NetworkPanel*>(create->lpCreateParams);
        self->hwnd_ = hwnd;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    }

    auto* self = reinterpret_cast<NetworkPanel*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (!self) return DefWindowProcW(hwnd, message, wParam, lParam);
    return self->Handle(message, wParam, lParam);
}

LRESULT NetworkPanel::Handle(UINT message, WPARAM wParam, LPARAM lParam) {
    switch (message) {
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT paint{};
        BeginPaint(hwnd_, &paint);
        EndPaint(hwnd_, &paint);
        return 0;
    }
    case WM_ACTIVATE:
        // Losing activation starts the click-away check, but deciding from a
        // single GetForegroundWindow sample is wrong: during a handover Windows
        // reports ForegroundStaging or null. Re-check one tick later instead.
        if (LOWORD(wParam) == WA_INACTIVE) {
            ArmHideCheck();
        } else if (formOpen_) {
            // Activation raises this window above the field host, which would
            // bury the EDIT: the form's field goes back on top of it.
            PlaceEdit();
        }
        return 0;
    case WM_TIMER:
        if (motion_.OnTimer(hwnd_, wParam)) return 0;
        if (wParam == kHideCheckTimerId) {
            KillTimer(hwnd_, kHideCheckTimerId);
            HideIfOutside();
            return 0;
        }
        if (wParam == kSpinnerTimerId) {
            // The timer is killed with the attempt, but a tick already in the
            // queue can still arrive: painting is decided by the state, never by
            // the message.
            if (Attempting()) Paint();
            return 0;
        }
        break;
    case WM_KEYDOWN:
        if (wParam == VK_ESCAPE) {
            // The menu is the topmost thing on screen: Escape dismisses it first
            // and leaves the list, form included, exactly as it was.
            if (menuOpen_) {
                CloseMenu();
            } else if (formOpen_) {
                // The form owns Escape through its EDIT subclass; the list closes
                // here.
                CancelForm();
            } else {
                Hide();
            }
            return 0;
        }
        break;
    case WM_MOUSEMOVE: {
        if (!trackingMouse_) {
            TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE, hwnd_, 0};
            trackingMouse_ = TrackMouseEvent(&track) != FALSE;
        }
        if (formOpen_) return 0;

        const float dpi = Dpi();
        const float xDip = static_cast<float>(static_cast<short>(LOWORD(lParam))) * 96.0f / dpi;
        const float yDip = static_cast<float>(static_cast<short>(HIWORD(lParam))) * 96.0f / dpi;

        if (draggingThumb_) {
            const float before = scrollDip_;
            ScrollThumbTo(yDip);
            if (scrollDip_ != before) {
                hoverRow_ = RowAt(xDip, yDip);
                Paint();
            }
            return 0;
        }

        const int next = RowAt(xDip, yDip);
        if (next != hoverRow_) {
            hoverRow_ = next;
            Paint();
        }
        return 0;
    }
    case WM_LBUTTONDOWN: {
        // A click on the panel is a click outside the menu, which dismisses it;
        // the click then does its normal job below. The menu holds capture while
        // the button is down, so this only covers a message that escaped it.
        CloseMenu();

        const float dpi = Dpi();
        const float widthDip = WidthDip();
        const float xDip = static_cast<float>(static_cast<short>(LOWORD(lParam))) * 96.0f / dpi;
        const float yDip = static_cast<float>(static_cast<short>(HIWORD(lParam))) * 96.0f / dpi;

        // The switch sits in the header, above the list, so it wins any overlap.
        const D2D1_RECT_F switchHit = SwitchHitRectDip(widthDip);
        if (xDip >= switchHit.left && xDip <= switchHit.right && yDip >= switchHit.top &&
            yDip <= switchHit.bottom) {
            if (radio_) radio_->SetOn(!radio_->IsOn());
            // Whatever Windows decided, the list follows the radio state.
            Reload();
            Paint();
            return 0;
        }

        // The form owns everything below the header while it is open. A click in
        // the field focuses it; the two buttons act at once. The eye is the one
        // control the attempt also freezes, so Cancel stays the only live one.
        if (formOpen_) {
            if (InsideDip(EyeRectDip(widthDip), xDip, yDip)) {
                if (!Attempting()) SetReveal(!reveal_);
                return 0;
            }
            if (InsideDip(CancelRectDip(widthDip), xDip, yDip)) {
                CancelForm();
                return 0;
            }
            if (InsideDip(ConnectRectDip(widthDip), xDip, yDip)) {
                SubmitForm();
                return 0;
            }
            // Anywhere else on the field (the padding the EDIT does not cover)
            // still means "type here"; the panel is already foreground.
            if (InsideDip(FieldRectDip(widthDip), xDip, yDip)) {
                SetFocus(edit_);
                return 0;
            }
            return 0;
        }

        const D2D1_RECT_F track = ScrollTrackRectDip(widthDip);
        const D2D1_RECT_F thumb = ThumbRectDip(widthDip, track.bottom - track.top);
        if (thumb.right > thumb.left) {
            // Grab the thumb anywhere in the wider band, not only its 3 DIP width.
            const D2D1_RECT_F hit = ScrollHitRectDip(widthDip);
            if (xDip >= hit.left && xDip <= hit.right && yDip >= thumb.top &&
                yDip <= thumb.bottom) {
                SetCapture(hwnd_);
                draggingThumb_ = true;
                dragOffsetDip_ = yDip - thumb.top;
                return 0;
            }
        }

        // Below the thumb: a row click. The connected row disconnects, a row
        // with a saved profile connects, a secure row without one opens the
        // password form, an open one is joined directly.
        const int row = RowAt(xDip, yDip);
        if (row < 0) break;

        const core::WifiNetwork& item = networks_[static_cast<size_t>(row)];
        if (item.connected) {
            if (network_) network_->DisconnectCurrent();
        } else if (item.hasProfile) {
            if (network_) network_->ConnectSaved(item.ssid);
        } else if (item.secure) {
            OpenForm(item);
            return 0;
        } else if (network_) {
            // No password to ask for: the open profile carries no key at all.
            network_->ConnectNew(item, L"");
        }

        // The platform calls set the phase synchronously so the strip moves on
        // the same click, without waiting for the next WLAN notification.
        SyncStatus();
        return 0;
    }
    case WM_LBUTTONUP:
        if (draggingThumb_) {
            draggingThumb_ = false;
            ReleaseCapture();
            return 0;
        }
        break;
    case WM_RBUTTONDOWN: {
        // Right click is the saved network's menu and nothing else: no form, no
        // strip, and the panel itself never closes on it. A row without a profile
        // gets no menu. While the thumb is being dragged the button belongs to
        // the drag, so a menu never opens underneath it.
        CloseMenu();
        if (formOpen_ || draggingThumb_) return 0;

        const float dpi = Dpi();
        const float xDip = static_cast<float>(static_cast<short>(LOWORD(lParam))) * 96.0f / dpi;
        const float yDip = static_cast<float>(static_cast<short>(HIWORD(lParam))) * 96.0f / dpi;

        const int row = RowAt(xDip, yDip);
        if (row < 0) return 0;

        const core::WifiNetwork& item = networks_[static_cast<size_t>(row)];
        if (!item.hasProfile) return 0;

        POINT pointer{};
        if (GetCursorPos(&pointer)) OpenMenu(item, pointer);
        return 0;
    }
    case WM_CAPTURECHANGED:
        // Capture taken away by another window: keep the scroll, drop the drag.
        draggingThumb_ = false;
        return 0;
    case WM_MOUSEWHEEL: {
        // One row per notch. Wheel messages may never reach a no-activate
        // window, which is why dragging the scrollbar exists.
        if (formOpen_) return 0;
        const float notches = static_cast<float>(GET_WHEEL_DELTA_WPARAM(wParam)) /
                              static_cast<float>(WHEEL_DELTA);
        const float before = scrollDip_;
        ScrollTo(scrollDip_ - notches * kRowDip);
        if (scrollDip_ != before) Paint();
        return 0;
    }
    case WM_MOUSELEAVE:
        trackingMouse_ = false;
        if (hoverRow_ >= 0) {
            hoverRow_ = -1;
            Paint();
        }
        return 0;
    case WM_DPICHANGED: {
        const auto* target = reinterpret_cast<const RECT*>(lParam);
        SetWindowPos(hwnd_, nullptr, target->left, target->top, target->right - target->left,
                     target->bottom - target->top, SWP_NOZORDER | SWP_NOACTIVATE);
        if (device_) surface_.Detach(*device_);
        // The native field does not follow a DPI change on its own. The menu was
        // placed and sized in the old one, so it is dismissed instead of moved,
        // and its surface is rebuilt at the new DPI on the next open.
        if (device_) menuSurface_.Detach(*device_);
        ApplyEditFont();
        PlaceEdit();
        CloseMenu();
        Paint();
        return 0;
    }
    default:
        break;
    }
    return DefWindowProcW(hwnd_, message, wParam, lParam);
}

// The field window. It owns the EDIT, so it is the parent that receives
// WM_CTLCOLOREDIT, and its own client never shows because the control fills it.
LRESULT CALLBACK NetworkPanel::FieldProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
    auto* self = reinterpret_cast<NetworkPanel*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));

    switch (message) {
    case WM_ERASEBKGND:
        return 1;
    case WM_ACTIVATE:
        // The field host is a top-level window of its own, and typing in it makes
        // it the foreground (measured), so a click on another application
        // deactivates this window and never the panel: the click-away check has
        // to be armed from here or the panel outlives the click.
        if (self && LOWORD(wParam) == WA_INACTIVE) self->ArmHideCheck();
        break;
    case WM_CTLCOLOREDIT:
    case WM_CTLCOLORSTATIC:
        // A disabled EDIT asks with WM_CTLCOLORSTATIC. Answering both keeps the
        // dark pill under the text while an attempt runs instead of letting the
        // default brush paint the system's light control background there.
        if (self) return self->EditColour(reinterpret_cast<HDC>(wParam));
        break;
    default:
        break;
    }
    return DefWindowProcW(hwnd, message, wParam, lParam);
}

// The menu window. It never activates, so the pointer moves over it without
// moving the foreground: the panel keeps the keyboard, Escape is answered there,
// and the panel's click-away check never sees the menu as another window. The
// capture taken on press is what turns a release outside the menu into a
// dismissal instead of a release no window ever sees.
LRESULT CALLBACK NetworkPanel::MenuProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
    auto* self = reinterpret_cast<NetworkPanel*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (!self) return DefWindowProcW(hwnd, message, wParam, lParam);

    switch (message) {
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT paint{};
        BeginPaint(hwnd, &paint);
        EndPaint(hwnd, &paint);
        return 0;
    }
    case WM_MOUSEACTIVATE:
        // Activating this window would hand the foreground to it and deactivate
        // the panel, which closes on that.
        return MA_NOACTIVATE;
    case WM_MOUSEMOVE: {
        if (!self->menuTrackingMouse_) {
            TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE, hwnd, 0};
            self->menuTrackingMouse_ = TrackMouseEvent(&track) != FALSE;
        }
        const float dpi = self->DpiOf(hwnd);
        const float xDip = static_cast<float>(static_cast<short>(LOWORD(lParam))) * 96.0f / dpi;
        const float yDip = static_cast<float>(static_cast<short>(HIWORD(lParam))) * 96.0f / dpi;
        self->MenuHover(self->MenuItemAt(xDip, yDip));
        return 0;
    }
    case WM_MOUSELEAVE:
        self->menuTrackingMouse_ = false;
        self->MenuHover(-1);
        return 0;
    case WM_LBUTTONDOWN:
        SetCapture(hwnd);
        return 0;
    case WM_LBUTTONUP: {
        const float dpi = self->DpiOf(hwnd);
        const float xDip = static_cast<float>(static_cast<short>(LOWORD(lParam))) * 96.0f / dpi;
        const float yDip = static_cast<float>(static_cast<short>(HIWORD(lParam))) * 96.0f / dpi;
        // Both outcomes hide the window, and hiding it releases the capture; the
        // row is read before that, while the menu still knows which one it is.
        const int item = self->MenuItemAt(xDip, yDip);
        if (item >= 0) {
            self->RunMenuItem(item);
        } else {
            self->CloseMenu();
        }
        return 0;
    }
    case WM_RBUTTONDOWN:
        // A second menu button over the first menu is a click outside it.
        self->CloseMenu();
        return 0;
    default:
        break;
    }
    return DefWindowProcW(hwnd, message, wParam, lParam);
}

// Borderless and dark, like the field the panel paints behind it. A field
// disabled for an attempt keeps its text but shows it dim, so the form reads as
// busy instead of as a light rectangle dropped into the dark pill.
LRESULT NetworkPanel::EditColour(HDC dc) {
    const bool enabled = !edit_ || IsWindowEnabled(edit_);
    SetTextColor(dc, ToColorRef(enabled ? th::Text : th::TextDim));
    SetBkColor(dc, ToColorRef(th::GroupBg));
    // Never answer with a hollow brush: the control would erase no background
    // and leave whatever was painted there before behind the text.
    if (!editBrush_) editBrush_ = CreateSolidBrush(ToColorRef(th::GroupBg));
    return reinterpret_cast<LRESULT>(editBrush_ ? editBrush_ : GetStockObject(NULL_BRUSH));
}

// Subclass of the native field. The form claims Enter and Escape and nothing
// else: characters, IME, WM_PASTE, WM_CUT, WM_COPY, WM_CONTEXTMENU, selection
// and the caret are the EDIT's own business and always reach it below.
LRESULT CALLBACK NetworkPanel::EditProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
    // The panel comes from the control's own storage. Even when that is missing
    // the message is forwarded, so typing never depends on it.
    auto* self = reinterpret_cast<NetworkPanel*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));

    if (self) {
        if (message == WM_KEYDOWN) {
            if (wParam == VK_RETURN) {
                self->SubmitForm();
                return 0;
            }
            if (wParam == VK_ESCAPE) {
                self->CancelForm();
                return 0;
            }
        } else if (message == WM_CHAR &&
                   (wParam == L'\r' || wParam == L'\n' || wParam == 27)) {
            // The handled keys would otherwise insert and beep.
            return 0;
        }
    }

    // Unconditional. g_editProc was captured before the subclass was installed,
    // so there is no fallback path that could swallow a character.
    return CallWindowProcW(g_editProc, hwnd, message, wParam, lParam);
}

} // namespace bruma::shell
