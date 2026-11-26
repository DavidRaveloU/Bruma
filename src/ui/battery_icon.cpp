#include "ui/battery_icon.h"

#include <algorithm>

#include <wrl/client.h>

namespace bruma::ui {

namespace {

constexpr float kNubWidth = 2.0f;
constexpr float kNubHeightShare = 0.4f;
constexpr float kStroke = 1.2f;
constexpr float kFillInset = 2.2f;
constexpr float kBodyRadius = 2.6f;

// The bolt as points in a unit square, top to bottom.
constexpr D2D1_POINT_2F kBolt[] = {{0.62f, 0.0f}, {0.12f, 0.58f}, {0.46f, 0.58f},
                                   {0.36f, 1.0f}, {0.88f, 0.38f}, {0.54f, 0.38f}};

} // namespace

BatteryParts ComputeBatteryParts(const D2D1_RECT_F& slot, int percent) {
    BatteryParts parts;
    const float midY = (slot.top + slot.bottom) * 0.5f;
    const float height = slot.bottom - slot.top;

    parts.body = D2D1::RectF(slot.left, slot.top, slot.right - kNubWidth, slot.bottom);
    const float nubHalf = height * kNubHeightShare * 0.5f;
    parts.nub = D2D1::RectF(parts.body.right, midY - nubHalf, slot.right, midY + nubHalf);

    // The charge is a share of the room inside the outline. Any charge shows at least
    // a sliver, so a battery at 1% does not look empty.
    const float innerLeft = parts.body.left + kFillInset;
    const float innerRight = parts.body.right - kFillInset;
    const float clamped = static_cast<float>(std::clamp(percent, 0, 100)) / 100.0f;
    float fillRight = innerLeft + (innerRight - innerLeft) * clamped;
    if (percent > 0) fillRight = std::max(fillRight, innerLeft + 1.5f);
    if (percent <= 0) fillRight = innerLeft;
    parts.fill = D2D1::RectF(innerLeft, parts.body.top + kFillInset, fillRight,
                             parts.body.bottom - kFillInset);

    // A square centred on the body, as tall as the slot.
    const float cx = (parts.body.left + parts.body.right) * 0.5f;
    parts.bolt = D2D1::RectF(cx - height * 0.5f, slot.top, cx + height * 0.5f, slot.bottom);
    return parts;
}

void DrawBatteryIcon(ID2D1DeviceContext* context, const D2D1_RECT_F& slot,
                     const core::BatteryState& state, ID2D1Brush* outline, ID2D1Brush* fill,
                     ID2D1Brush* warn, ID2D1Brush* halo) {
    const BatteryParts parts = ComputeBatteryParts(slot, state.percent);

    Microsoft::WRL::ComPtr<ID2D1Factory> factory;
    context->GetFactory(factory.GetAddressOf());
    Microsoft::WRL::ComPtr<ID2D1PathGeometry> bolt;
    const auto makeBolt = [&](const D2D1_RECT_F& box) {
        if (!factory || FAILED(factory->CreatePathGeometry(bolt.ReleaseAndGetAddressOf()))) {
            return false;
        }
        Microsoft::WRL::ComPtr<ID2D1GeometrySink> sink;
        if (FAILED(bolt->Open(sink.GetAddressOf()))) return false;
        const float w = box.right - box.left;
        const float h = box.bottom - box.top;
        const auto at = [&](const D2D1_POINT_2F& p) {
            return D2D1::Point2F(box.left + p.x * w, box.top + p.y * h);
        };
        sink->BeginFigure(at(kBolt[0]), D2D1_FIGURE_BEGIN_FILLED);
        for (size_t i = 1; i < sizeof(kBolt) / sizeof(kBolt[0]); ++i) sink->AddLine(at(kBolt[i]));
        sink->EndFigure(D2D1_FIGURE_END_CLOSED);
        return SUCCEEDED(sink->Close());
    };

    if (!state.present) {
        // A desktop: the lone bolt, the sign that power comes from the wall.
        if (makeBolt(parts.bolt)) context->FillGeometry(bolt.Get(), outline);
        return;
    }

    const D2D1_ROUNDED_RECT body = D2D1::RoundedRect(parts.body, kBodyRadius, kBodyRadius);
    context->DrawRoundedRectangle(body, outline, kStroke);
    context->FillRoundedRectangle(D2D1::RoundedRect(parts.nub, 1.0f, 1.0f), outline);
    if (parts.fill.right > parts.fill.left) {
        ID2D1Brush* charge = state.Low() && !state.charging ? warn : fill;
        context->FillRoundedRectangle(D2D1::RoundedRect(parts.fill, 1.0f, 1.0f), charge);
    }
    if (state.charging && makeBolt(parts.bolt)) {
        context->DrawGeometry(bolt.Get(), halo, 2.0f);
        context->FillGeometry(bolt.Get(), outline);
    }
}

} // namespace bruma::ui
