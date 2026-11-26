#pragma once
#include "core/weather.h"
#include "platform/weather.h"
#include "shell/island_page.h"

namespace bruma::shell {

// The island's weather widget: the temperature and condition now, a row of stats
// (feels like, humidity, wind, today's high and low), the next hours and the next
// days. It only shows; nothing on it is clicked. The tab's icon is the current
// condition. Every rect comes from ui::ComputeWeatherLayout.
class WeatherPage : public IslandPage {
public:
    bool Create(IDWriteFactory* factory, platform::WeatherService& service);

    const wchar_t* Glyph() const override;
    bool GlyphIsSymbol() const override { return true; }
    bool Present() const override { return service_->Current().valid; }
    bool Live() const override { return false; }
    float HeightDip() const override;
    bool Dirty() const override { return service_->Current() != painted_; }
    void Paint(ID2D1DeviceContext* context, const IslandPalette& palette, int hover) override;
    int HitAt(float, float) const override { return -1; }
    PageReaction Click(int) override { return PageReaction::None; }

private:
    platform::WeatherService* service_ = nullptr;

    Microsoft::WRL::ComPtr<IDWriteTextFormat> temperature_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> bigSymbol_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> condition_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> place_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> label_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> value_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> cellSymbol_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> cellValue_;

    core::Weather painted_;
};

} // namespace bruma::shell
