#pragma once

#include "runtime/defaults.h"

namespace Strokora::Game {

enum class ConfigKey : std::uint8_t {
    PenPressureOptimizeStart,
    PenPressureOptimizeEnd,
    PenPressureFillEndGap,
    PenPressureIgnoreSingleClick,
    VirtualLayerNumberShortcuts,
    VirtualLayerReverseNumberShortcuts,
    ColorMixingModifyDropper,
    ColorMixingOptimizeGameDropper,
    ColorMixingKeyboardPick,
    ColorMixingEmptyFallback,
};

inline const ColorPickFallback& DefaultColorPickFallback =
    SwitchDefaults::RuntimeSwitches.enhancements.colorMixing.advanced.emptyFallback;
inline const bool& ColorMixingModifyDropper =
    SwitchDefaults::ColorMixingModifyDropper;
inline const bool& ColorMixingOptimizeGameDropper =
    SwitchDefaults::ColorMixingOptimizeGameDropper;
inline const bool& ColorMixingKeyboardPick =
    SwitchDefaults::ColorMixingKeyboardPick;

}
