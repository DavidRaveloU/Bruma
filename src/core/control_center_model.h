#pragma once
#include <array>

namespace bruma::core {

enum class ControlId { Wifi, Bluetooth, DarkMode, Mic, Quiet, Brightness, Volume };

// A tile is a toggle with a label; a slider spans the whole row.
enum class ControlKind { Tile, Slider };

// One module of the Control Center, sized in grid cells. The grid is
// kControlColumns wide; ui::ComputeControlCenterLayout turns cells into DIPs.
struct ControlModule {
    ControlId id;
    ControlKind kind;
    int cols;
    int rows;
};

constexpr int kControlColumns = 4;

// The modules the Control Center shows, in placement order. Settings persistence
// will replace this with a saved order later.
inline constexpr std::array<ControlModule, 7> DefaultControls() {
    return {{{ControlId::Wifi, ControlKind::Tile, 2, 1},
             {ControlId::Bluetooth, ControlKind::Tile, 2, 1},
             {ControlId::DarkMode, ControlKind::Tile, 2, 1},
             {ControlId::Mic, ControlKind::Tile, 2, 1},
             {ControlId::Quiet, ControlKind::Tile, kControlColumns, 1},
             {ControlId::Brightness, ControlKind::Slider, kControlColumns, 1},
             {ControlId::Volume, ControlKind::Slider, kControlColumns, 1}}};
}

} // namespace bruma::core
