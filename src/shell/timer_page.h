#pragma once
#include <string>

#include "core/timers.h"
#include "platform/timers.h"
#include "shell/island_page.h"

namespace bruma::shell {

// The island's timer widget: every timer as a row with its ring (a click on it pauses
// or resumes), the time left, -1 / +1 minute and a cross; a ringing one shows Snooze
// instead and the island opens on it. Below the rows is where a new one is made: the
// time is typed like a microwave's keypad, a chip starts a common length at once, and
// an optional label can be typed. Every rect comes from ui::ComputeTimerLayout.
class TimerPage : public IslandPage {
public:
    bool Create(IDWriteFactory* factory, platform::TimerService& service);

    const wchar_t* Glyph() const override { return ui::theme::glyph::Timer; }
    bool Present() const override { return !service_->Set().Items().empty(); }
    bool Live() const override;
    bool Urgent() const override { return service_->Set().AnyRinging(); }
    float HeightDip() const override;
    bool Dirty() const override;
    void Opened() override;
    void Paint(ID2D1DeviceContext* context, const IslandPalette& palette, int hover) override;
    int HitAt(float x, float y) const override;
    PageReaction Click(int control) override;
    PageReaction Typed(wchar_t ch) override;

private:
    enum class Field { Time, Label };

    bool ComposerShown() const;
    // What the page shows now, as one number: it changes when a displayed second does
    // or a ringing row flips its flash, and not otherwise.
    unsigned long long Signature() const;
    PageReaction StartFromComposer();
    PageReaction StartMinutes(int minutes);

    platform::TimerService* service_ = nullptr;
    IDWriteFactory* factory_ = nullptr;

    Microsoft::WRL::ComPtr<IDWriteTextFormat> big_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> time_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> small_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> chip_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> hint_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> field_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> start_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> icons_;
    Microsoft::WRL::ComPtr<ID2D1StrokeStyle> round_;

    core::TimeEntry entry_; // the time being typed, in hours, minutes and seconds
    std::wstring label_;  // the label being typed
    Field focus_ = Field::Time;

    unsigned long long paintedSignature_ = ~0ull;
    unsigned paintedRevision_ = ~0u;
};

} // namespace bruma::shell
