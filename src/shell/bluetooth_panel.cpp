#include "shell/bluetooth_panel.h"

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
constexpr UINT_PTR kHideCheckTimerId = 0x4C42;
// Short enough that a click outside still feels like the cause, long enough that
// the foreground has settled out of the staging state of a handover.
constexpr UINT kHideCheckMs = 120;

// The pairing spinner's own clock: roughly 60 frames per second, so the arc
// turns smoothly instead of once per bar tick.
constexpr UINT_PTR kSpinnerTimerId = 0x4C43;
constexpr UINT kSpinnerIntervalMs = 16;

// Windows' list of nearby devices is the scan; re-reading it this often is what
// makes a device that comes into range appear without a user gesture, and a
// device that leaves disappear.
constexpr ULONGLONG kScanIntervalMs = 1500;
} // namespace

using Microsoft::WRL::ComPtr;
namespace th = ui::theme;
using core::i18n::Format;
using core::i18n::Tr;
using core::i18n::TrMark;
using core::i18n::TrN;

namespace {

constexpr wchar_t kClassName[] = L"BrumaBluetooth";

// The context menu: a top-level popup of its own, because a
// WS_EX_NOREDIRECTIONBITMAP window never composes its children and the menu
// needs a surface. Non-activating, so the panel keeps the foreground and Escape
// keeps arriving there.
constexpr wchar_t kMenuClassName[] = L"BrumaBluetoothMenu";

// Panel geometry, in DIPs. The layout owns every rect; these are the tokens the
// paint uses inside one row.
constexpr float kWidthDip = 300.0f;
constexpr float kRadius = 12.0f;
constexpr float kRowRadius = 8.0f;
constexpr float kStrokeWidth = 1.0f;
constexpr float kGapDip = th::BarMarginY;
constexpr float kRowInset = 12.0f;
constexpr float kIconDip = 16.0f;
constexpr float kIconGap = 10.0f;
constexpr float kDotRadius = 3.0f;

// Switch in the header: 36x20 track, 8 DIP knob inset 2 DIP. The target is
// taller than the track so it clears the 26 DIP minimum.
constexpr float kSwitchRadius = 10.0f;
constexpr float kSwitchKnobRadius = 8.0f;
constexpr float kSwitchInset = 2.0f;

// The pairing spinner: one 270-degree arc on a 7 DIP radius, one turn per
// kSpinnerPeriodMs of wall time, so a revolution reads as busy, not as a strobe.
constexpr float kSpinnerRadius = 7.0f;
constexpr float kSpinnerStroke = 2.0f;
constexpr ULONGLONG kSpinnerPeriodMs = 1200;

// Context menu, in DIPs: one 30 DIP row between 4 DIP of padding, so the row's
// hover fill never touches the rounded border.
constexpr float kMenuWidthDip = 150.0f;
constexpr float kMenuRowDip = 30.0f;
constexpr float kMenuPad = 4.0f;
constexpr float kMenuRadius = 8.0f;
constexpr float kMenuTextInset = 8.0f;
constexpr float kMenuHeightDip = kMenuPad * 2.0f + kMenuRowDip;

constexpr const wchar_t* kMenuLabels[] = {TrMark(L"Remove device")};
constexpr int kMenuItemCount = 1;

bool InsideDip(const D2D1_RECT_F& rect, float x, float y) {
    return x >= rect.left && x <= rect.right && y >= rect.top && y <= rect.bottom;
}

// One menu row, inset by the menu's padding on both sides. The whole row is the
// target, not only its label.
D2D1_RECT_F MenuRowRect(float widthDip, int index) {
    const float top = kMenuPad + static_cast<float>(index) * kMenuRowDip;
    return D2D1::RectF(kMenuPad, top, widthDip - kMenuPad, top + kMenuRowDip);
}

} // namespace

bool BluetoothPanel::Create(gfx::Device& device, HINSTANCE instance,
                            platform::Bluetooth& bluetooth) {
    device_ = &device;
    bluetooth_ = &bluetooth;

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
    if (!make(th::UiFont, 13.0f, DWRITE_TEXT_ALIGNMENT_LEADING, row_)) return false;
    if (!make(th::UiFont, 11.0f, DWRITE_TEXT_ALIGNMENT_LEADING, state_)) return false;
    if (!make(th::UiFont, 13.0f, DWRITE_TEXT_ALIGNMENT_CENTER, message_)) return false;
    if (!make(th::UiFont, 13.0f, DWRITE_TEXT_ALIGNMENT_CENTER, button_)) return false;
    if (!make(th::UiFont, th::TextSize, DWRITE_TEXT_ALIGNMENT_LEADING, menuItem_)) return false;
    if (!make(th::IconFont, kIconDip, DWRITE_TEXT_ALIGNMENT_CENTER, icons_)) return false;

    // A long device name trims with an ellipsis instead of wrapping into the row
    // below, and the same for the state line and the reason line.
    row_->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    state_->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    message_->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    menuItem_->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    const DWRITE_TRIMMING trimming{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
    if (SUCCEEDED(dwrite_->CreateEllipsisTrimmingSign(row_.Get(), ellipsis_.GetAddressOf()))) {
        row_->SetTrimming(&trimming, ellipsis_.Get());
        state_->SetTrimming(&trimming, ellipsis_.Get());
        message_->SetTrimming(&trimming, ellipsis_.Get());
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
    hwnd_ = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOREDIRECTIONBITMAP,
                            kClassName, L"BrumaBluetooth", WS_POPUP, 0, 0, 0, 0, nullptr,
                            nullptr, instance, this);
    if (!hwnd_) return false;

    // The menu is created once, kept hidden, and re-placed on every open.
    menu_ = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOACTIVATE, kMenuClassName,
                            L"", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, instance, this);
    if (!menu_) return false;
    SetWindowLongPtrW(menu_, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
    return true;
}

float BluetoothPanel::Dpi() const { return DpiOf(hwnd_); }

float BluetoothPanel::DpiOf(HWND hwnd) const {
    const UINT dpi = hwnd ? GetDpiForWindow(hwnd) : 0;
    return dpi ? static_cast<float>(dpi) : 96.0f;
}

float BluetoothPanel::WidthDip() const {
    RECT client{};
    if (!hwnd_ || !GetClientRect(hwnd_, &client)) return kWidthDip;
    return client.right > 0 ? static_cast<float>(client.right) * 96.0f / Dpi() : kWidthDip;
}

bool BluetoothPanel::AdapterOn() const {
    return adapter_ == core::BluetoothAdapterState::On;
}

bool BluetoothPanel::Attempting() const { return session_.Attempting(); }

bool BluetoothPanel::MessageShown() const {
    if (session_.ScanOpen()) return session_.phase == core::PairingPhase::Failed;
    return noticeText_[0] != L'\0';
}

const std::vector<core::BluetoothDeviceInfo>& BluetoothPanel::Rows() const {
    return session_.ScanOpen() ? session_.discovered : devices_;
}

int BluetoothPanel::RowCount() const {
    if (session_.ScanOpen()) return static_cast<int>(session_.discovered.size());
    // With the radio off, or with no adapter, no row is shown: the notice owns
    // the body and a stale paired row would read as reachable.
    if (core::NoticeFor(adapter_, devices_.size()) != core::BluetoothNotice::None) return 0;
    return static_cast<int>(devices_.size());
}

ui::BluetoothPanelLayout BluetoothPanel::Layout() const {
    ui::BluetoothPanelInput input;
    input.widthDip = WidthDip();
    input.rowCount = RowCount();
    input.scanOpen = session_.ScanOpen();
    input.message = MessageShown();
    return ui::ComputeBluetoothPanelLayout(input);
}

void BluetoothPanel::Reload() {
    devices_.clear();
    if (bluetooth_) devices_ = bluetooth_->Devices();

    const int total = static_cast<int>(devices_.size());
    wcsncpy_s(countText_, TrN(total, L"{0} device|{0} devices").c_str(), _TRUNCATE);
}

void BluetoothPanel::Refresh() {
    if (!visible_) return;
    SyncAdapter();
    // A scan answer lands asynchronously and is what the platform reports as a
    // change, so the scan view follows it here too: the rows appear as soon as
    // Windows answers instead of every scan interval.
    SyncScan();
    Reload();
    ResizeToHeight();
    Paint();
}

void BluetoothPanel::SyncAdapter() {
    if (!bluetooth_) return;

    const core::BluetoothAdapterState adapter = bluetooth_->Adapter();
    if (adapter == adapter_) return;

    adapter_ = adapter;
    // A radio that just went off cannot feed a scan: the scan view goes back to
    // the list instead of showing stale nearby rows over a dead adapter.
    if (!AdapterOn()) {
        session_.Cancel();
        noticeText_[0] = L'\0';
        noticeIsError_ = false;
        scrollDip_ = 0.0f;
        hoverRow_ = -1;
    }
}

void BluetoothPanel::SyncOperation() {
    if (!bluetooth_) return;

    const platform::DeviceOperationStatus status = bluetooth_->Operation();
    if (status.operation == platform::DeviceOperation::None ||
        status.state == platform::OperationState::Running) {
        return;
    }

    if (status.operation == platform::DeviceOperation::Pairing) {
        // Only the session that started the attempt reacts to its outcome. A
        // result for a session the user left is just a reason to re-read.
        if (session_.phase == core::PairingPhase::Pairing) {
            if (status.state == platform::OperationState::Succeeded) {
                session_.Succeed();
            } else {
                session_.Fail(status.failure);
            }
        }
    } else {
        std::wstring name;
        for (const core::BluetoothDeviceInfo& device : devices_) {
            if (device.id == status.id) {
                name = device.name;
                break;
            }
        }

        // The sentence is Windows' answer, not the attempt's: a removal that ends
        // with the device still paired says so. AlreadyUnpaired used to map to
        // success and clear the line while the row stayed, which is exactly the
        // "Remove device does nothing" the panel was reported for.
        const std::wstring sentence = core::RemovalSentence(status.removal, name);
        wcsncpy_s(noticeText_, sentence.c_str(), _TRUNCATE);
        noticeIsError_ = status.removal != core::RemovalOutcome::Removed;
    }

    // Acknowledged once: the same result must not be applied on the next tick.
    bluetooth_->ClearOperation();
    // The device list moved (a pairing was added or removed): read it now so the
    // panel does not wait for the next visible cadence.
    bluetooth_->RefreshNow();
    Reload();
    ResizeToHeight();
    Paint();
}

void BluetoothPanel::Tick() {
    if (!visible_) return;

    SyncAdapter();
    SyncOperation();
    // A landed scan answer is a change the platform reports, and it is folded in
    // by Refresh(); this covers the ticks where it arrived between them.
    SyncScan();

    if (session_.phase == core::PairingPhase::Scanning) {
        const ULONGLONG now = GetTickCount64();
        if (scanRequested_ || now - lastScanMs_ >= kScanIntervalMs) {
            scanRequested_ = false;
            lastScanMs_ = now;
            ScanNow();
        }
    }

    SyncSpinnerTimer();
}

void BluetoothPanel::ScanNow() {
    if (!bluetooth_ || !AdapterOn()) return;

    // The scan runs off the UI thread — advertisements answer in a third of a
    // second, the inquiry at the end of its half-minute window — so this only asks
    // for one, and SyncScan puts whatever Windows answered on screen.
    if (!bluetooth_->Scanning()) bluetooth_->StartScan();
    SyncScan();
}

void BluetoothPanel::SyncScan() {
    // Only the scan view has nearby rows, and an attempt owns them until it ends:
    // replacing the list under a pending device would lose the row the spinner
    // belongs to.
    if (!bluetooth_ || !session_.ScanOpen() || Attempting()) return;

    // The paired list is the authority on what is already paired, and it moves
    // while an inquiry runs (the user can pair from Windows' own notification).
    std::vector<core::BluetoothDeviceInfo> found =
        core::WithoutPaired(bluetooth_->Discovered(), devices_);
    core::NormalizeDevices(found);

    if (core::SameDevices(session_.discovered, found)) return;

    // The scan is the truth: replacing what the session holds is what makes a
    // device that left the range disappear.
    session_.ReplaceDiscovered(std::move(found));
    if (hoverRow_ >= static_cast<int>(session_.discovered.size())) hoverRow_ = -1;
    scrollDip_ = Layout().ClampScroll(scrollDip_, RowCount());
    ResizeToHeight();
    Paint();
}

void BluetoothPanel::BeginScan() {
    if (!AdapterOn()) return;

    // A scan view that opens starts from nothing: what an earlier visit found is
    // not what is in the air now.
    if (bluetooth_) bluetooth_->StopScan();

    session_.BeginScan();
    scanRequested_ = true;
    lastScanMs_ = 0;
    scrollDip_ = 0.0f;
    hoverRow_ = -1;
    noticeText_[0] = L'\0';
    noticeIsError_ = false;
    ResizeToHeight();
    Paint();
}

void BluetoothPanel::CancelScan() {
    session_.Cancel();
    // The radio stops searching: a scan nobody is looking at is a radio left busy.
    if (bluetooth_) bluetooth_->StopScan();
    scrollDip_ = 0.0f;
    hoverRow_ = -1;
    // The attempt itself belongs to Windows and cannot be revoked here; leaving
    // the scan view is the user's decision and a late result only refreshes the
    // list.
    SyncSpinnerTimer();
    ResizeToHeight();
    Paint();
}

void BluetoothPanel::ToggleAdapter() {
    if (!bluetooth_ || adapter_ == core::BluetoothAdapterState::Unavailable) return;

    bluetooth_->SetAdapterOn(!AdapterOn());
    // The read-back is the truth: Windows can accept the call and end elsewhere.
    SyncAdapter();
    Reload();
    ResizeToHeight();
    Paint();
}

void BluetoothPanel::RemoveDevice(const core::BluetoothDeviceInfo& device) {
    if (!bluetooth_) return;

    if (!bluetooth_->Unpair(device.id)) {
        wcsncpy_s(noticeText_,
                  Format(Tr(L"Could not remove {0}"), {std::wstring_view(device.name).substr(0, 100)}).c_str(),
                  _TRUNCATE);
        noticeIsError_ = true;
        ResizeToHeight();
        Paint();
        return;
    }

    // The removal runs on a worker: say so on the line the list already uses, so
    // the click is not silent and the panel does not look inert.
    wcsncpy_s(noticeText_,
              Format(Tr(L"Removing {0}\u2026"), {std::wstring_view(device.name).substr(0, 100)}).c_str(),
              _TRUNCATE);
    noticeIsError_ = false;
    ResizeToHeight();
    Paint();
}

void BluetoothPanel::ResizeToHeight() {
    if (!visible_ || !hwnd_) return;

    RECT client{};
    if (!GetClientRect(hwnd_, &client)) return;
    const int heightPx = MulDiv(static_cast<int>(Layout().heightDip), static_cast<int>(Dpi()), 96);
    if (client.bottom == heightPx) return;

    SetWindowPos(hwnd_, nullptr, 0, 0, client.right, heightPx,
                 SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
}

void BluetoothPanel::ScrollTo(float offsetDip) {
    scrollDip_ = Layout().ClampScroll(offsetDip, RowCount());
}

void BluetoothPanel::ScrollThumbTo(float yDip) {
    const ui::BluetoothPanelLayout layout = Layout();
    const D2D1_RECT_F track = layout.ScrollTrack();
    const D2D1_RECT_F thumb = layout.ScrollThumb(scrollDip_);
    const float trackHeight = track.bottom - track.top;
    const float thumbHeight = thumb.bottom - thumb.top;
    const float travel = trackHeight - thumbHeight;
    if (travel <= 0.0f) return;

    const float top = std::clamp(yDip - dragOffsetDip_, track.top, track.top + travel);
    ScrollTo((top - track.top) / travel * layout.scrollMaxDip);
}

int BluetoothPanel::RowAt(float xDip, float yDip) const {
    return Layout().RowAt(xDip, yDip, scrollDip_, RowCount());
}

bool BluetoothPanel::Show(float dpi, const RECT& iconPx, const RECT& barPx) {
    if (!hwnd_ || !device_) return false;

    // A previous visit does not survive a reopen: no scan view, no status line,
    // and no finished result left for this session to apply.
    session_.Cancel();
    noticeText_[0] = L'\0';
    noticeIsError_ = false;
    hoverRow_ = -1;
    scrollDip_ = 0.0f;
    if (bluetooth_) {
        bluetooth_->ClearOperation();
        // Opening reads the list: the panel must show Windows' state now, not
        // the state it cached before it was closed.
        bluetooth_->RefreshNow();
    }
    Reload();
    adapter_ = bluetooth_ ? bluetooth_->Adapter() : core::BluetoothAdapterState::Unavailable;

    const auto px = [dpi](float dip) {
        return MulDiv(static_cast<int>(dip), static_cast<int>(dpi), 96);
    };

    const int widthPx = px(kWidthDip);
    const int heightPx = px(Layout().heightDip);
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
    visible_ = true;
    Paint();
    visible_ = surface_.Valid();
    motion_.Prepare(*device_, surface_, PanelMotion::PivotFor(iconPx, left, widthPx));
    SetWindowPos(hwnd_, HWND_TOPMOST, left, top, widthPx, heightPx,
                 SWP_NOACTIVATE | SWP_SHOWWINDOW);
    // The panel is a flyout: taking the foreground is what gives it the
    // click-away that closes it and the keyboard for Escape. AttachThreadInput is
    // behind platform::BringToFront because a process that does not own the
    // foreground is refused.
    platform::BringToFront(hwnd_);
    SyncSpinnerTimer();
    if (visible_) motion_.Open(hwnd_, *device_, surface_);
    return visible_;
}

void BluetoothPanel::Hide() {
    if (!visible_) return;

    if (draggingThumb_) {
        ReleaseCapture();
        draggingThumb_ = false;
    }

    // A scan view that closes takes its scan with it: the radio must not keep
    // searching for a panel that is not on screen.
    if (session_.ScanOpen() && bluetooth_) bluetooth_->StopScan();

    visible_ = false;
    if (!motion_.Close(hwnd_, *device_, surface_)) ShowWindow(hwnd_, SW_HIDE);
    CloseMenu();
    // Nothing on screen is left to turn, so the spinner's clock stops with the
    // window: a hidden panel must not keep a timer awake.
    SyncSpinnerTimer();
    hoverRow_ = -1;
}

void BluetoothPanel::ArmHideCheck() {
    if (!visible_ || !hwnd_) return;
    SetTimer(hwnd_, kHideCheckTimerId, kHideCheckMs, nullptr);
}

void BluetoothPanel::HideIfOutside() {
    if (!visible_) return;

    const HWND foreground = GetForegroundWindow();
    // A handover with no window on top yet says nothing; the next click that
    // matters arms another check.
    if (!foreground) return;
    if (GetAncestor(foreground, GA_ROOT) == hwnd_) return;

    // The desktop window that holds the foreground for a moment while a click is
    // still being routed is not a click on another application.
    wchar_t cls[64] = L"";
    GetClassNameW(foreground, cls, 64);
    if (wcscmp(cls, L"ForegroundStaging") == 0) return;

    Hide();
}

// One place starts and stops the spinner's clock, and it reads the state instead
// of the event: it runs exactly while the panel is on screen and an attempt is
// in progress, so a start can never outlive the attempt that caused it.
void BluetoothPanel::SyncSpinnerTimer() {
    if (!hwnd_) return;

    const bool running = visible_ && Attempting();
    if (running == spinnerTimerOn_) return;

    if (running) {
        // The angle is measured from here, so every attempt starts at rest.
        spinnerStart_ = GetTickCount64();
        spinnerTimerOn_ = SetTimer(hwnd_, kSpinnerTimerId, kSpinnerIntervalMs, nullptr) != 0;
        if (!spinnerTimerOn_) {
            core::Log(L"bluetooth panel: the spinner timer could not start");
        }
    } else {
        KillTimer(hwnd_, kSpinnerTimerId);
        spinnerTimerOn_ = false;
    }
}

// Built once, around the origin: a 270-degree clockwise arc, so the quarter gap
// shows the rotation instead of a closed ring. DrawSpinner moves it onto the
// title and turns it there.
ID2D1PathGeometry* BluetoothPanel::SpinnerArc() {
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

void BluetoothPanel::DrawSpinner(ID2D1DeviceContext* context, ID2D1Brush* brush,
                                 const D2D1_RECT_F& area) {
    ID2D1PathGeometry* arc = SpinnerArc();
    if (!context || !brush || !arc) return;

    // Trailing end of the title line, clear of the text: the progress sits where
    // the eye already is instead of in a control that must stay clickable.
    const D2D1_POINT_2F center =
        D2D1::Point2F(area.right - kSpinnerRadius - 4.0f,
                      (area.top + area.bottom) * 0.5f);

    D2D1::Matrix3x2F base;
    context->GetTransform(&base);
    // One turn per period of wall time counted from the attempt's start: a timer
    // that fires late costs frames, never speed.
    const ULONGLONG elapsed = GetTickCount64() - spinnerStart_;
    const float angle = 360.0f * static_cast<float>(elapsed % kSpinnerPeriodMs) /
                        static_cast<float>(kSpinnerPeriodMs);
    const D2D1::Matrix3x2F turn = D2D1::Matrix3x2F::Rotation(angle) *
                                  D2D1::Matrix3x2F::Translation(center.x, center.y);
    context->SetTransform(turn * base);
    context->DrawGeometry(arc, brush, kSpinnerStroke);
    context->SetTransform(base);
}

void BluetoothPanel::Paint() {
    if (!device_ || !hwnd_) return;

    RECT client{};
    GetClientRect(hwnd_, &client);
    if (client.right <= 0 || client.bottom <= 0) return;

    if (!surface_.Valid()) {
        if (!surface_.Attach(*device_, hwnd_, client.right, client.bottom, Dpi())) return;
    } else if (!surface_.Resize(*device_, client.right, client.bottom)) {
        return;
    }

    const ui::BluetoothPanelLayout layout = Layout();
    const bool scanOpen = session_.ScanOpen();
    const core::BluetoothNotice notice =
        scanOpen ? core::BluetoothNotice::None : core::NoticeFor(adapter_, devices_.size());

    surface_.Draw(*device_, [&](ID2D1DeviceContext* context, float width, float) {
        ComPtr<ID2D1SolidColorBrush> background, border, hover, group, text, dim, accent, danger;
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
            ui::RoundedRect(D2D1::RectF(half, half, width - half, layout.heightDip - half),
                            kRadius);
        ui::FillPill(context, background.Get(), panel);
        ui::StrokePill(context, border.Get(), panel, kStrokeWidth);

        const bool on = AdapterOn();

        // Header: the title, the device count and the adapter switch. The count
        // is dropped while the scan view is open: it counts the other list.
        ui::DrawGlyph(context, L"Bluetooth", title_.Get(), text.Get(), layout.title);
        if (!scanOpen) {
            ui::DrawGlyph(context, countText_, count_.Get(), dim.Get(),
                          D2D1::RectF(layout.title.left, layout.header.top,
                                      layout.switchTrack.left - 10.0f, layout.header.bottom));
        }

        // The switch is drawn even without an adapter: it is the header's only
        // control and a hole there would read as a missing feature. Off and
        // unavailable both show the dark track.
        ui::FillPill(context, on ? accent.Get() : group.Get(),
                     ui::RoundedRect(layout.switchTrack, kSwitchRadius));
        const float knobInset = kSwitchInset + kSwitchKnobRadius;
        const float knobX =
            on ? layout.switchTrack.right - knobInset : layout.switchTrack.left + knobInset;
        ui::DrawDot(context, on ? text.Get() : dim.Get(),
                    D2D1::Point2F(knobX, (layout.switchTrack.top + layout.switchTrack.bottom) * 0.5f),
                    kSwitchKnobRadius);

        // Scan view: what Windows is doing, and why it failed last time.
        if (scanOpen) {
            wchar_t scanTitle[160] = L"";
            if (session_.phase == core::PairingPhase::Scanning) {
                wcsncpy_s(scanTitle, Tr(L"Searching for devices\u2026"), _TRUNCATE);
            } else {
                wcsncpy_s(scanTitle,
                          Format(Tr(L"Pairing {0}\u2026"),
                                 {std::wstring_view(session_.pendingName).substr(0, 100)})
                              .c_str(),
                          _TRUNCATE);
            }
            D2D1_RECT_F titleRect = layout.scanTitle;
            if (Attempting()) titleRect.right -= 24.0f;
            ui::DrawGlyph(context, scanTitle, state_.Get(), text.Get(), titleRect);
            if (Attempting()) DrawSpinner(context, accent.Get(), layout.scanTitle);
        }

        if (MessageShown()) {
            const wchar_t* line =
                scanOpen ? core::PairFailureText(session_.failure) : noticeText_;
            const bool error = scanOpen || noticeIsError_;
            ui::DrawGlyph(context, line, state_.Get(), error ? danger.Get() : dim.Get(),
                          layout.message);
        }

        // The body. One row per device, clipped to the viewport so a partly
        // visible row is cut instead of bleeding into the footer.
        const std::vector<core::BluetoothDeviceInfo>& rows = Rows();
        context->PushAxisAlignedClip(layout.list, D2D1_ANTIALIAS_MODE_ALIASED);

        if (notice != core::BluetoothNotice::None) {
            ui::DrawGlyph(context, core::NoticeText(notice), message_.Get(), dim.Get(),
                          layout.list);
        } else if (scanOpen && rows.empty()) {
            // Only while Windows has reported nothing yet: an empty scan is a
            // real answer, not a broken list.
            ui::DrawGlyph(context, Tr(L"No nearby devices yet"), message_.Get(), dim.Get(),
                          layout.list);
        } else {
            for (int i = 0; i < static_cast<int>(rows.size()); ++i) {
                const D2D1_RECT_F row = layout.Row(i, scrollDip_);
                if (row.bottom <= layout.list.top || row.top >= layout.list.bottom) continue;

                // Hover only where a click does something: the scan rows pair, a
                // paired row is a target only for the context menu.
                if (scanOpen && !Attempting() && i == hoverRow_) {
                    ui::FillPill(context, hover.Get(), ui::RoundedRect(row, kRowRadius));
                }

                const core::BluetoothDeviceInfo& device = rows[static_cast<size_t>(i)];
                const float midY = (row.top + row.bottom) * 0.5f;

                const D2D1_RECT_F icon =
                    D2D1::RectF(row.left + kRowInset, midY - kIconDip * 0.5f,
                                row.left + kRowInset + kIconDip, midY + kIconDip * 0.5f);
                ui::DrawGlyph(context, th::glyph::Bluetooth, icons_.Get(),
                              scanOpen ? dim.Get() : text.Get(), icon);

                const float textLeft = icon.right + kIconGap;
                const bool linked = !scanOpen && device.connected;
                const float textRight = row.right - kRowInset - (linked ? 14.0f : 0.0f);

                ui::DrawGlyph(context, device.name.c_str(), row_.Get(), text.Get(),
                              D2D1::RectF(textLeft, row.top + 4.0f, textRight, row.top + 23.0f));
                ui::DrawGlyph(context,
                              scanOpen ? Tr(L"Ready to pair") : core::DeviceStateText(device),
                              state_.Get(), dim.Get(),
                              D2D1::RectF(textLeft, row.top + 23.0f, textRight, row.bottom - 4.0f));

                if (linked) {
                    ui::DrawDot(context, accent.Get(),
                                D2D1::Point2F(row.right - kRowInset - kDotRadius, midY),
                                kDotRadius);
                }
            }
        }
        context->PopAxisAlignedClip();

        if (layout.scrollMaxDip > 0.0f) {
            ui::FillPill(context, group.Get(),
                         ui::RoundedRect(layout.ScrollTrack(), 1.5f));
            ui::FillPill(context, dim.Get(),
                         ui::RoundedRect(layout.ScrollThumb(scrollDip_), 1.5f));
        }

        // Footer: the body's one action. In the paired list it opens the scan
        // view and is inert with the radio off; in the scan view it is Cancel and
        // stays live for the whole attempt.
        const bool pairEnabled = scanOpen || on;
        ui::FillPill(context, scanOpen ? group.Get() : (on ? accent.Get() : group.Get()),
                     ui::RoundedRect(layout.button, kRowRadius));
        ui::DrawGlyph(context, scanOpen ? Tr(L"Cancel") : Tr(L"Pair new device"), button_.Get(),
                      scanOpen ? text.Get() : (pairEnabled ? background.Get() : dim.Get()),
                      layout.button);
    });
}

void BluetoothPanel::OpenMenu(const core::BluetoothDeviceInfo& device, POINT pointerPx) {
    if (!menu_ || !device_) return;

    menuDevice_ = device;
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

void BluetoothPanel::CloseMenu() {
    // A hidden window keeps the mouse capture: measured on this machine,
    // GetCapture() still answered the menu after ShowWindow(SW_HIDE). The menu
    // takes the capture on press, so hiding it without releasing left every
    // later click going to a window nobody can see — the switch, "Pair new
    // device" and the rows all dead until the panel was closed and reopened,
    // which is exactly the "the window is blocked after a removal" report.
    if (menu_ && GetCapture() == menu_) ReleaseCapture();

    if (!menuOpen_) return;

    menuOpen_ = false;
    menuHover_ = -1;
    menuTrackingMouse_ = false;
    menuDevice_ = {};
    if (menu_) ShowWindow(menu_, SW_HIDE);
}

void BluetoothPanel::MenuPaint() {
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

void BluetoothPanel::MenuHover(int index) {
    if (index == menuHover_) return;
    menuHover_ = index;
    MenuPaint();
}

int BluetoothPanel::MenuItemAt(float xDip, float yDip) const {
    RECT client{};
    if (!menu_ || !GetClientRect(menu_, &client)) return -1;
    const float widthDip = static_cast<float>(client.right) * 96.0f / DpiOf(menu_);

    for (int i = 0; i < kMenuItemCount; ++i) {
        if (InsideDip(MenuRowRect(widthDip, i), xDip, yDip)) return i;
    }
    return -1;
}

void BluetoothPanel::RunMenuItem(int index) {
    const core::BluetoothDeviceInfo device = menuDevice_;
    CloseMenu();

    switch (index) {
    case 0:
        RemoveDevice(device);
        return;
    default:
        return;
    }
}

LRESULT CALLBACK BluetoothPanel::WndProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
    if (message == WM_NCCREATE) {
        const auto* create = reinterpret_cast<const CREATESTRUCTW*>(lParam);
        auto* self = static_cast<BluetoothPanel*>(create->lpCreateParams);
        self->hwnd_ = hwnd;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    }

    auto* self = reinterpret_cast<BluetoothPanel*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (!self) return DefWindowProcW(hwnd, message, wParam, lParam);
    return self->Handle(message, wParam, lParam);
}

LRESULT BluetoothPanel::Handle(UINT message, WPARAM wParam, LPARAM lParam) {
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
        if (LOWORD(wParam) == WA_INACTIVE) ArmHideCheck();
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
            // queue can still arrive: painting is decided by the state.
            if (Attempting()) Paint();
            return 0;
        }
        break;
    case WM_KEYDOWN:
        if (wParam == VK_ESCAPE) {
            // The menu is the topmost thing on screen: Escape dismisses it first
            // and leaves the body exactly as it was.
            if (menuOpen_) {
                CloseMenu();
            } else if (session_.ScanOpen()) {
                CancelScan();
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

        const ui::BluetoothPanelLayout layout = Layout();
        const int next = RowAt(xDip, yDip);
        const bool hoverable = session_.ScanOpen() && !Attempting() &&
                               InsideDip(layout.list, xDip, yDip);
        const int wanted = hoverable ? next : -1;
        if (wanted != hoverRow_) {
            hoverRow_ = wanted;
            Paint();
        }
        return 0;
    }
    case WM_LBUTTONDOWN: {
        // A click on the panel is a click outside the menu, which dismisses it;
        // the click then does its normal job below.
        CloseMenu();

        const float dpi = Dpi();
        const ui::BluetoothPanelLayout layout = Layout();
        const float xDip = static_cast<float>(static_cast<short>(LOWORD(lParam))) * 96.0f / dpi;
        const float yDip = static_cast<float>(static_cast<short>(HIWORD(lParam))) * 96.0f / dpi;

        // The switch sits in the header, above the body, so it wins any overlap.
        if (InsideDip(layout.switchHit, xDip, yDip)) {
            ToggleAdapter();
            return 0;
        }

        const D2D1_RECT_F track = layout.ScrollTrack();
        const D2D1_RECT_F thumb = layout.ScrollThumb(scrollDip_);
        if (thumb.right > thumb.left) {
            // Grab the thumb anywhere in the wider band, not only its 3 DIP width.
            const D2D1_RECT_F hit = layout.ScrollHit();
            if (xDip >= hit.left && xDip <= hit.right && yDip >= thumb.top &&
                yDip <= thumb.bottom) {
                SetCapture(hwnd_);
                draggingThumb_ = true;
                dragOffsetDip_ = yDip - thumb.top;
                return 0;
            }
        }

        if (InsideDip(layout.button, xDip, yDip)) {
            if (session_.ScanOpen()) {
                CancelScan();
            } else {
                BeginScan();
            }
            return 0;
        }

        if (!session_.ScanOpen()) return 0;

        // The list is inert for the whole attempt: Cancel is the only control.
        if (Attempting()) return 0;

        const int row = RowAt(xDip, yDip);
        if (row < 0) return 0;

        const core::BluetoothDeviceInfo& device =
            session_.discovered[static_cast<size_t>(row)];
        if (!session_.BeginPair(device.id, device.name)) return 0;

        // The platform refuses only when no attempt could start (no radio, or
        // another attempt already running); that is a failure the user can see,
        // not a silent no-op.
        if (!bluetooth_ || !bluetooth_->Pair(device.id)) {
            session_.Fail(core::PairFailure::ConnectionFailed);
        }

        SyncSpinnerTimer();
        ResizeToHeight();
        Paint();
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
        // Right click is the paired row's menu and nothing else: the scan view
        // has one action already, and the panel itself never closes on it.
        CloseMenu();
        if (session_.ScanOpen() || draggingThumb_) return 0;

        const float dpi = Dpi();
        const float xDip = static_cast<float>(static_cast<short>(LOWORD(lParam))) * 96.0f / dpi;
        const float yDip = static_cast<float>(static_cast<short>(HIWORD(lParam))) * 96.0f / dpi;

        const int row = RowAt(xDip, yDip);
        if (row < 0) return 0;

        POINT pointer{};
        if (GetCursorPos(&pointer)) OpenMenu(devices_[static_cast<size_t>(row)], pointer);
        return 0;
    }
    case WM_CAPTURECHANGED:
        // Capture taken away by another window: keep the scroll, drop the drag.
        draggingThumb_ = false;
        return 0;
    case WM_MOUSEWHEEL: {
        // One row per notch. Wheel messages may never reach a no-activate window,
        // which is why dragging the scrollbar exists.
        const float notches = static_cast<float>(GET_WHEEL_DELTA_WPARAM(wParam)) /
                              static_cast<float>(WHEEL_DELTA);
        const float before = scrollDip_;
        ScrollTo(scrollDip_ - notches * Layout().rowDip);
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
        if (device_) {
            surface_.Detach(*device_);
            menuSurface_.Detach(*device_);
        }
        // The menu was placed and sized in the old DPI: it is dismissed instead of
        // moved, and its surface is rebuilt at the new DPI on the next open.
        CloseMenu();
        ResizeToHeight();
        Paint();
        return 0;
    }
    default:
        break;
    }
    return DefWindowProcW(hwnd_, message, wParam, lParam);
}

// The menu window. It never activates, so the pointer moves over it without
// moving the foreground: the panel keeps the keyboard, Escape is answered there,
// and the panel's click-away check never sees the menu as another window. The
// capture taken on press is what turns a release outside into a dismissal.
LRESULT CALLBACK BluetoothPanel::MenuProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
    auto* self = reinterpret_cast<BluetoothPanel*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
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

} // namespace bruma::shell
