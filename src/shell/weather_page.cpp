#include "shell/weather_page.h"

#include <string>

#include "core/i18n.h"
#include "ui/primitives.h"
#include "ui/weather_layout.h"

namespace bruma::shell {

namespace th = ui::theme;
using core::i18n::Format;
using core::i18n::Tr;

namespace {

constexpr float kBoxRadius = 12.0f;
constexpr float kCellRadius = 8.0f;
// Monochrome sun, cloud and rain come from this face; the bar's own text face has none.
constexpr wchar_t kSymbolFont[] = L"Segoe UI Symbol";

ui::WeatherLayout LayoutFor(const core::Weather& weather) {
    return ui::ComputeWeatherLayout(weather.details, weather.hourCount, weather.dayCount);
}

// "9 AM" / "09": the hour in the user's own style.
std::wstring HourLabel(int hour) {
    SYSTEMTIME time{};
    time.wHour = static_cast<WORD>(hour);
    wchar_t text[32] = L"";
    if (GetTimeFormatEx(LOCALE_NAME_USER_DEFAULT, TIME_NOMINUTESORSECONDS, &time, nullptr, text, 32) == 0) {
        return std::to_wstring(hour);
    }
    return text;
}

// "Thu": the weekday of a date in the user's own language.
std::wstring DayLabel(const core::Date& date) {
    SYSTEMTIME time{};
    time.wYear = static_cast<WORD>(date.year);
    time.wMonth = static_cast<WORD>(date.month);
    time.wDay = static_cast<WORD>(date.day);
    wchar_t text[32] = L"";
    if (GetDateFormatEx(LOCALE_NAME_USER_DEFAULT, 0, &time, L"ddd", text, 32, nullptr) == 0) {
        return L"";
    }
    return text;
}

std::wstring WindText(const core::Weather& weather) {
    return Format(weather.fahrenheit ? Tr(L"{0} mph") : Tr(L"{0} km/h"), {std::to_wstring(weather.wind)});
}

} // namespace

bool WeatherPage::Create(IDWriteFactory* factory, platform::WeatherService& service) {
    service_ = &service;
    return MakeIslandFormat(factory, th::UiFont, 34.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD,
                            DWRITE_TEXT_ALIGNMENT_LEADING, temperature_) &&
           MakeIslandFormat(factory, kSymbolFont, 32.0f, DWRITE_FONT_WEIGHT_NORMAL,
                            DWRITE_TEXT_ALIGNMENT_CENTER, bigSymbol_) &&
           MakeIslandFormat(factory, th::UiFont, 14.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD,
                            DWRITE_TEXT_ALIGNMENT_LEADING, condition_) &&
           MakeIslandFormat(factory, th::UiFont, 11.0f, DWRITE_FONT_WEIGHT_NORMAL,
                            DWRITE_TEXT_ALIGNMENT_LEADING, place_) &&
           MakeIslandFormat(factory, th::UiFont, 10.0f, DWRITE_FONT_WEIGHT_NORMAL,
                            DWRITE_TEXT_ALIGNMENT_CENTER, label_) &&
           MakeIslandFormat(factory, th::UiFont, 13.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD,
                            DWRITE_TEXT_ALIGNMENT_CENTER, value_) &&
           MakeIslandFormat(factory, kSymbolFont, 18.0f, DWRITE_FONT_WEIGHT_NORMAL,
                            DWRITE_TEXT_ALIGNMENT_CENTER, cellSymbol_) &&
           MakeIslandFormat(factory, th::UiFont, 12.0f, DWRITE_FONT_WEIGHT_NORMAL,
                            DWRITE_TEXT_ALIGNMENT_CENTER, cellValue_);
}

const wchar_t* WeatherPage::Glyph() const {
    const core::Weather weather = service_->Current();
    return weather.valid ? core::WeatherSymbol(weather.code, weather.day) : L"\u2600";
}

float WeatherPage::HeightDip() const {
    return LayoutFor(service_->Current()).heightDip;
}

void WeatherPage::Paint(ID2D1DeviceContext* context, const IslandPalette& palette, int) {
    const core::Weather weather = service_->Current();
    painted_ = weather;
    if (!weather.valid) return;
    const ui::WeatherLayout layout = LayoutFor(weather);

    const auto text = [&](const std::wstring& value, IDWriteTextFormat* format,
                          const D2D1_RECT_F& rect, ID2D1Brush* brush) {
        context->DrawText(value.c_str(), static_cast<UINT32>(value.size()), format, rect, brush,
                          D2D1_DRAW_TEXT_OPTIONS_CLIP);
    };

    // Now.
    text(core::WeatherSymbol(weather.code, weather.day), bigSymbol_.Get(), layout.symbol,
         palette.accent.Get());
    text(core::FormatTemperature(weather.temperature), temperature_.Get(), layout.temperature,
         palette.text.Get());
    text(core::WeatherDescription(weather.code), condition_.Get(), layout.condition,
         palette.text.Get());
    text(weather.place, place_.Get(), layout.place, palette.dim.Get());

    // Feels like, humidity, wind, and today's range.
    if (layout.hasStats) {
        const std::wstring range =
            weather.dayCount > 0 ? core::FormatTemperature(weather.days[0].high) + L"/" +
                                       core::FormatTemperature(weather.days[0].low)
                                 : L"\u2014";
        const wchar_t* labels[ui::kWeatherStats] = {Tr(L"Feels like"), Tr(L"Humidity"), Tr(L"Wind"), Tr(L"Today")};
        const std::wstring values[ui::kWeatherStats] = {
            core::FormatTemperature(weather.feelsLike), std::to_wstring(weather.humidity) + L"%",
            WindText(weather), range};
        for (int i = 0; i < ui::kWeatherStats; ++i) {
            text(labels[i], label_.Get(), layout.stat[i].label, palette.dim.Get());
            text(values[i], value_.Get(), layout.stat[i].value, palette.text.Get());
        }
    }

    // The next hours: the first is now, lit.
    if (layout.hourCount > 0) {
        ui::FillPill(context, palette.track.Get(), ui::RoundedRect(layout.hoursBox, kBoxRadius));
        for (int i = 0; i < layout.hourCount; ++i) {
            const core::WeatherHour& hour = weather.hours[static_cast<size_t>(i)];
            const ui::WeatherCell& cell = layout.hour[i];
            if (i == 0) {
                ui::FillPill(context, palette.accentSoft.Get(), ui::RoundedRect(cell.whole, kCellRadius));
            }
            text(i == 0 ? Tr(L"Now") : HourLabel(hour.hour), label_.Get(), cell.label,
                 i == 0 ? palette.text.Get() : palette.dim.Get());
            text(core::WeatherSymbol(hour.code, hour.day), cellSymbol_.Get(), cell.symbol,
                 palette.text.Get());
            text(core::FormatTemperature(hour.temperature), cellValue_.Get(), cell.value,
                 palette.text.Get());
        }
    }

    // The next days: today first, lit, with the high and the low.
    if (layout.dayCount > 0) {
        ui::FillPill(context, palette.track.Get(), ui::RoundedRect(layout.daysBox, kBoxRadius));
        for (int i = 0; i < layout.dayCount; ++i) {
            const core::WeatherDay& day = weather.days[static_cast<size_t>(i)];
            const ui::WeatherCell& cell = layout.day[i];
            if (i == 0) {
                ui::FillPill(context, palette.accentSoft.Get(), ui::RoundedRect(cell.whole, kCellRadius));
            }
            text(i == 0 ? Tr(L"Today") : DayLabel(day.date), label_.Get(), cell.label,
                 i == 0 ? palette.text.Get() : palette.dim.Get());
            text(core::WeatherSymbol(day.code, true), cellSymbol_.Get(), cell.symbol,
                 palette.text.Get());
            text(core::FormatTemperature(day.high) + L"/" + core::FormatTemperature(day.low),
                 cellValue_.Get(), cell.value, palette.text.Get());
        }
    }
}

} // namespace bruma::shell
