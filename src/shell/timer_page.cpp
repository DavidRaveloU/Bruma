#include "shell/timer_page.h"

#include <windows.h>

#include <algorithm>
#include <cmath>

#include "core/i18n.h"
#include "core/timers.h"
#include "ui/primitives.h"
#include "ui/timer_layout.h"

namespace bruma::shell {

using Microsoft::WRL::ComPtr;
namespace th = ui::theme;
using core::i18n::Format;
using core::i18n::Tr;

namespace {

// Control ids: a kind plus a row (or chip) number, or a fixed id for the composer.
constexpr int kRing = 16;   // + row
constexpr int kMinus = 32;  // + row
constexpr int kPlus = 48;   // + row
constexpr int kSnooze = 64; // + row
constexpr int kRemove = 80; // + row
constexpr int kDisplay = 320;
constexpr int kSegment = 330; // + hours, minutes, seconds
constexpr int kLabel = 321;
constexpr int kStart = 322;
constexpr int kPreset = 400; // + chip

constexpr long long kStepMs = 60 * 1000;
constexpr long long kSnoozeMs = 5 * 60 * 1000;
constexpr float kRowRadius = 10.0f;
constexpr float kFieldRadius = 8.0f;
constexpr float kRingRadius = 17.0f;
constexpr float kRingWidth = 3.0f;
constexpr float kFieldPad = 10.0f;

bool Inside(const D2D1_RECT_F& rect, float x, float y) {
    return x >= rect.left && x < rect.right && y >= rect.top && y < rect.bottom;
}

D2D1_POINT_2F Centre(const D2D1_RECT_F& rect) {
    return D2D1::Point2F((rect.left + rect.right) * 0.5f, (rect.top + rect.bottom) * 0.5f);
}

// The clock time a timer ends at, "14:32", in the user's time zone.
std::wstring EndClock(long long endMs) {
    ULARGE_INTEGER ticks;
    ticks.QuadPart = static_cast<unsigned long long>(endMs) * 10000ULL;
    FILETIME utc{ticks.LowPart, ticks.HighPart};
    FILETIME local{};
    SYSTEMTIME st{};
    if (!FileTimeToLocalFileTime(&utc, &local) || !FileTimeToSystemTime(&local, &st)) return {};
    wchar_t text[16];
    swprintf_s(text, L"%02d:%02d", st.wHour, st.wMinute);
    return text;
}

} // namespace

bool TimerPage::Create(IDWriteFactory* factory, platform::TimerService& service) {
    service_ = &service;
    factory_ = factory;
    return MakeIslandFormat(factory, th::UiFont, 20.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD,
                            DWRITE_TEXT_ALIGNMENT_CENTER, big_) &&
           MakeIslandFormat(factory, th::UiFont, 20.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD,
                            DWRITE_TEXT_ALIGNMENT_LEADING, time_) &&
           MakeIslandFormat(factory, th::UiFont, 11.0f, DWRITE_FONT_WEIGHT_NORMAL,
                            DWRITE_TEXT_ALIGNMENT_LEADING, small_) &&
           MakeIslandFormat(factory, th::UiFont, 11.0f, DWRITE_FONT_WEIGHT_NORMAL,
                            DWRITE_TEXT_ALIGNMENT_CENTER, chip_) &&
           MakeIslandFormat(factory, th::UiFont, 10.0f, DWRITE_FONT_WEIGHT_NORMAL,
                            DWRITE_TEXT_ALIGNMENT_CENTER, hint_) &&
           MakeIslandFormat(factory, th::UiFont, 12.0f, DWRITE_FONT_WEIGHT_NORMAL,
                            DWRITE_TEXT_ALIGNMENT_LEADING, field_) &&
           MakeIslandFormat(factory, th::UiFont, 13.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD,
                            DWRITE_TEXT_ALIGNMENT_CENTER, start_) &&
           MakeIslandFormat(factory, th::IconFont, 12.0f, DWRITE_FONT_WEIGHT_NORMAL,
                            DWRITE_TEXT_ALIGNMENT_CENTER, icons_);
}

bool TimerPage::ComposerShown() const {
    return service_->Set().Items().size() < core::TimerSet::kMaxTimers;
}

bool TimerPage::Live() const {
    for (const core::Timer& timer : service_->Set().Items()) {
        if (timer.ringing || !timer.paused) return true; // running, or ringing
    }
    return false;
}

float TimerPage::HeightDip() const {
    return ui::ComputeTimerLayout(static_cast<int>(service_->Set().Items().size()),
                                  ComposerShown())
        .heightDip;
}

unsigned long long TimerPage::Signature() const {
    const core::TimerSet& set = service_->Set();
    const long long now = platform::TimerService::NowMs();
    unsigned long long signature = set.Items().size();
    for (const core::Timer& timer : set.Items()) {
        const long long seconds = (set.Remaining(timer, now) + 999) / 1000;
        // A ringing row flashes twice a second.
        const unsigned flash = timer.ringing ? 1u + static_cast<unsigned>((now / 500) & 1) : 0u;
        signature = signature * 1099511628211ULL + static_cast<unsigned long long>(seconds) * 7u +
                    timer.id * 131u + flash;
    }
    return signature;
}

bool TimerPage::Dirty() const {
    return Signature() != paintedSignature_ || service_->Set().Revision() != paintedRevision_;
}

void TimerPage::Opened() {
    focus_ = Field::Time;
}

int TimerPage::HitAt(float x, float y) const {
    const core::TimerSet& set = service_->Set();
    const ui::TimerLayout layout =
        ui::ComputeTimerLayout(static_cast<int>(set.Items().size()), ComposerShown());

    for (int i = 0; i < layout.rowCount; ++i) {
        const ui::TimerRowRects& r = layout.row[i];
        if (!Inside(r.row, x, y)) continue;
        if (Inside(r.remove, x, y)) return kRemove + i;
        if (Inside(r.ring, x, y)) return kRing + i;
        if (set.Items()[static_cast<size_t>(i)].ringing) {
            if (Inside(r.snooze, x, y)) return kSnooze + i;
        } else {
            if (Inside(r.minus, x, y)) return kMinus + i;
            if (Inside(r.plus, x, y)) return kPlus + i;
        }
        return -1;
    }
    if (layout.hasComposer) {
        const ui::TimerComposerRects& c = layout.composer;
        for (int i = 0; i < 3; ++i) {
            if (Inside(c.segment[i], x, y)) return kSegment + i;
        }
        if (Inside(c.display, x, y)) return kDisplay;
        for (int i = 0; i < ui::kTimerPresets; ++i) {
            if (Inside(c.preset[i], x, y)) return kPreset + i;
        }
        if (Inside(c.labelField, x, y)) return kLabel;
        if (Inside(c.start, x, y)) return kStart;
    }
    return -1;
}

PageReaction TimerPage::StartFromComposer() {
    const long long ms = entry_.DurationMs();
    if (ms <= 0) return PageReaction::None;
    if (service_->Set().Add(label_, ms, platform::TimerService::NowMs()) == 0) {
        return PageReaction::None;
    }
    entry_.Clear();
    label_.clear();
    focus_ = Field::Time;
    return PageReaction::Repaint;
}

PageReaction TimerPage::StartMinutes(int minutes) {
    if (service_->Set().Add(label_, minutes * kStepMs, platform::TimerService::NowMs()) == 0) {
        return PageReaction::None;
    }
    label_.clear();
    return PageReaction::Repaint;
}

PageReaction TimerPage::Click(int control) {
    core::TimerSet& set = service_->Set();
    const long long now = platform::TimerService::NowMs();

    if (control == kDisplay) {
        focus_ = Field::Time;
        return PageReaction::Repaint;
    }
    if (control >= kSegment && control < kSegment + 3) {
        entry_.Select(control - kSegment);
        focus_ = Field::Time;
        return PageReaction::Repaint;
    }
    if (control == kLabel) {
        focus_ = Field::Label;
        return PageReaction::Repaint;
    }
    if (control == kStart) return StartFromComposer();
    if (control >= kPreset && control < kPreset + ui::kTimerPresets) {
        return StartMinutes(ui::kTimerPresetMinutes[control - kPreset]);
    }

    // The rest act on one row: the kind is the range, the row is the offset.
    const int kind = control & ~15;
    const size_t row = static_cast<size_t>(control & 15);
    if (row >= set.Items().size()) return PageReaction::None;
    const core::Timer timer = set.Items()[row];

    switch (kind) {
    case kRing:
        if (timer.ringing) set.Remove(timer.id);
        else if (timer.paused) set.Resume(timer.id, now);
        else set.Pause(timer.id, now);
        break;
    case kMinus: set.AddTime(timer.id, -kStepMs, now); break;
    case kPlus: set.AddTime(timer.id, kStepMs, now); break;
    case kSnooze: set.Snooze(timer.id, kSnoozeMs, now); break;
    case kRemove: set.Remove(timer.id); break;
    default: return PageReaction::None;
    }
    return PageReaction::Repaint;
}

PageReaction TimerPage::Typed(wchar_t ch) {
    if (ch == 9) {
        focus_ = focus_ == Field::Time ? Field::Label : Field::Time;
        return PageReaction::Repaint;
    }
    if (!ComposerShown()) return PageReaction::None;
    if (ch == 13) return StartFromComposer();
    if (ch == 8) {
        if (focus_ == Field::Time) {
            if (entry_.Empty()) return PageReaction::None;
            entry_.Backspace();
            return PageReaction::Repaint;
        }
        if (label_.empty()) return PageReaction::None;
        label_.pop_back();
        return PageReaction::Repaint;
    }
    if (ch < 32 && ch != 0) return PageReaction::None;

    const bool digit = ch >= L'0' && ch <= L'9';
    const bool separator = ch == L' ' || ch == L':' || ch == L'.' || ch == L',';
    // Typing a letter while the time is focused means the user wants the label.
    if (focus_ == Field::Time && !digit && !separator) focus_ = Field::Label;
    if (focus_ == Field::Time) {
        return entry_.Type(ch) ? PageReaction::Repaint : PageReaction::None;
    }
    if (label_.size() >= core::TimerSet::kMaxLabel) return PageReaction::None;
    label_ += ch;
    return PageReaction::Repaint;
}

void TimerPage::Paint(ID2D1DeviceContext* context, const IslandPalette& palette, int hover) {
    const core::TimerSet& set = service_->Set();
    const long long now = platform::TimerService::NowMs();
    const ui::TimerLayout layout =
        ui::ComputeTimerLayout(static_cast<int>(set.Items().size()), ComposerShown());

    if (!round_) {
        ComPtr<ID2D1Factory> factory;
        context->GetFactory(factory.GetAddressOf());
        if (factory) {
            factory->CreateStrokeStyle(D2D1::StrokeStyleProperties(D2D1_CAP_STYLE_ROUND,
                                                                  D2D1_CAP_STYLE_ROUND,
                                                                  D2D1_CAP_STYLE_ROUND),
                                       nullptr, 0, round_.GetAddressOf());
        }
    }

    const auto drawText = [&](const std::wstring& value, IDWriteTextFormat* format,
                              const D2D1_RECT_F& rect, ID2D1Brush* brush) {
        context->DrawText(value.c_str(), static_cast<UINT32>(value.size()), format, rect, brush,
                          D2D1_DRAW_TEXT_OPTIONS_CLIP);
    };
    const auto chip = [&](const D2D1_RECT_F& rect, const std::wstring& value, bool hot,
                          bool enabled) {
        const bool lit = hot && enabled;
        if (enabled) {
            ui::FillPill(context, lit ? palette.hoverBg.Get() : palette.track.Get(),
                         ui::RoundedRect(rect, (rect.bottom - rect.top) * 0.5f));
        }
        drawText(value, chip_.Get(), rect, lit ? palette.text.Get() : palette.dim.Get());
    };

    for (int i = 0; i < layout.rowCount; ++i) {
        const ui::TimerRowRects& r = layout.row[i];
        const core::Timer& timer = set.Items()[static_cast<size_t>(i)];
        const long long remaining = set.Remaining(timer, now);
        const bool flash = timer.ringing && ((now / 500) & 1) == 0;

        if (timer.ringing) {
            palette.danger->SetOpacity(flash ? 0.22f : 0.10f);
            ui::FillPill(context, palette.danger.Get(), ui::RoundedRect(r.row, kRowRadius));
            palette.danger->SetOpacity(1.0f);
        }

        // The ring: the share left, from 12 o'clock; a click on it pauses or resumes.
        const D2D1_POINT_2F centre = Centre(r.ring);
        if (hover == kRing + i) ui::DrawDot(context, palette.hoverBg.Get(), centre, kRingRadius);
        ID2D1Brush* tone = timer.ringing ? palette.danger.Get()
                                         : (timer.paused ? palette.dim.Get() : palette.accent.Get());
        context->DrawEllipse(D2D1::Ellipse(centre, kRingRadius, kRingRadius), palette.track.Get(),
                             kRingWidth);
        ui::DrawRing(context, round_.Get(), centre, kRingRadius,
                 timer.ringing ? 1.0f : set.Fraction(timer, now), tone, kRingWidth);
        const wchar_t* glyph = timer.ringing ? th::glyph::Check
                                             : (timer.paused ? th::glyph::Play : th::glyph::Pause);
        ui::DrawGlyph(context, glyph, icons_.Get(),
                      timer.ringing ? palette.danger.Get() : palette.text.Get(), r.ring);

        drawText(core::FormatRemaining(remaining), time_.Get(), r.time,
                 timer.ringing ? palette.danger.Get()
                               : (timer.paused ? palette.dim.Get() : palette.text.Get()));

        // Under the time: the label, then how it stands (when it ends, paused, up).
        std::wstring status;
        if (timer.ringing) status = Tr(L"time's up");
        else if (timer.paused) status = Tr(L"paused");
        else status = Format(Tr(L"ends {0}"), {EndClock(timer.endMs)});
        const std::wstring caption = timer.label.empty() ? status : timer.label + L" · " + status;
        drawText(caption, small_.Get(), r.label, palette.dim.Get());

        if (timer.ringing) {
            chip(r.snooze, Tr(L"Snooze 5m"), hover == kSnooze + i, true);
        } else {
            chip(r.minus, Tr(L"−1m"), hover == kMinus + i, remaining > kStepMs + 1000);
            chip(r.plus, Tr(L"+1m"), hover == kPlus + i, true);
        }

        const bool onRemove = hover == kRemove + i;
        if (onRemove) {
            ui::DrawDot(context, palette.hoverBg.Get(), Centre(r.remove),
                        (r.remove.right - r.remove.left) * 0.5f);
        }
        ui::DrawGlyph(context, th::glyph::Dismiss, icons_.Get(),
                      onRemove ? palette.text.Get() : palette.dim.Get(), r.remove);
    }

    if (layout.hasComposer) {
        const ui::TimerComposerRects& c = layout.composer;

        // The time typed so far in three parts, the one taking the digits selected like
        // highlighted text.
        ui::FillPill(context, hover == kDisplay ? palette.hoverBg.Get() : palette.track.Get(),
                     ui::RoundedRect(c.display, kRowRadius));
        if (focus_ == Field::Time) {
            ui::StrokePill(context, palette.accent.Get(), ui::RoundedRect(c.display, kRowRadius),
                           1.5f);
        }
        const wchar_t units[3] = {L'h', L'm', L's'};
        for (int i = 0; i < 3; ++i) {
            const bool selected = focus_ == Field::Time && entry_.Active() == i;
            if (selected) {
                ui::FillPill(context, palette.accentSoft.Get(),
                             ui::RoundedRect(c.segment[i], kRowRadius * 0.6f));
            } else if (hover == kSegment + i) {
                ui::FillPill(context, palette.hoverBg.Get(),
                             ui::RoundedRect(c.segment[i], kRowRadius * 0.6f));
            }
            wchar_t shown[8];
            swprintf_s(shown, L"%02d%c", entry_.Value(i), units[i]);
            drawText(shown, big_.Get(), c.segment[i],
                     entry_.Digits(i).empty() && !selected ? palette.dim.Get() : palette.text.Get());
        }

        // How to type a time, then what the keys do once there is one.
        drawText(entry_.Empty() && focus_ == Field::Time
                     ? Tr(L"Type each part, Space for the next  ·  1 12 43 makes 1h 12m 43s")
                     : Tr(L"Enter starts it  ·  Backspace deletes  ·  Tab for the label"),
                 hint_.Get(), c.hint, palette.dim.Get());

        for (int i = 0; i < ui::kTimerPresets; ++i) {
            chip(c.preset[i], Format(Tr(L"{0}m"), {std::to_wstring(ui::kTimerPresetMinutes[i])}),
                 hover == kPreset + i, true);
        }

        // The label field, with a caret while it has the keyboard.
        ui::FillPill(context, hover == kLabel ? palette.hoverBg.Get() : palette.track.Get(),
                     ui::RoundedRect(c.labelField, kFieldRadius));
        if (focus_ == Field::Label) {
            ui::StrokePill(context, palette.accent.Get(), ui::RoundedRect(c.labelField, kFieldRadius),
                           1.5f);
        }
        D2D1_RECT_F text = c.labelField;
        text.left += kFieldPad;
        text.right -= kFieldPad;
        drawText(label_.empty() ? Tr(L"Label (optional)") : label_, field_.Get(), text,
                 label_.empty() ? palette.dim.Get() : palette.text.Get());
        if (focus_ == Field::Label && factory_) {
            float width = 0.0f;
            ComPtr<IDWriteTextLayout> measured;
            DWRITE_TEXT_METRICS metrics{};
            if (!label_.empty() &&
                SUCCEEDED(factory_->CreateTextLayout(label_.c_str(),
                                                     static_cast<UINT32>(label_.size()),
                                                     field_.Get(), 10000.0f, 100.0f,
                                                     measured.GetAddressOf())) &&
                SUCCEEDED(measured->GetMetrics(&metrics))) {
                width = metrics.widthIncludingTrailingWhitespace;
            }
            const float x = std::min(text.left + width + 1.0f, text.right);
            const float mid = (c.labelField.top + c.labelField.bottom) * 0.5f;
            context->DrawLine(D2D1::Point2F(x, mid - 7.0f), D2D1::Point2F(x, mid + 7.0f),
                              palette.accent.Get(), 1.0f);
        }

        const bool canStart = entry_.DurationMs() > 0;
        ui::FillPill(context, canStart ? palette.accent.Get() : palette.accentSoft.Get(),
                     ui::RoundedRect(c.start, kRowRadius));
        if (canStart && hover == kStart) {
            ui::FillPill(context, palette.shine.Get(), ui::RoundedRect(c.start, kRowRadius));
        }
        drawText(Tr(L"Start"), start_.Get(), c.start,
                 canStart ? palette.background.Get() : palette.dim.Get());
    }

    paintedSignature_ = Signature();
    paintedRevision_ = set.Revision();
}

} // namespace bruma::shell
