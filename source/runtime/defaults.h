#pragma once

#include "modules/color_mixing/contract.h"
#include <cstdint>

namespace Strokora::SwitchDefaults {

enum class RightClickAction : std::uint8_t {
    None,
    Toggle,
};

struct ToggleConfig {
    bool enabled = false;
};

struct NativeLayersAdvancedConfig {
    bool numberShortcuts = false;
    bool reverseNumberShortcuts = false;
};

struct NativeLayersConfig {
    NativeLayersAdvancedConfig advanced;
};

struct PenPressureAdvancedConfig {
    bool optimizeStart = false;
    bool optimizeEnd = false;
    bool fillEndGap = false;
    bool ignoreSingleClick = false;
};

struct PenPressureConfig : ToggleConfig {
    PenPressureAdvancedConfig advanced;
};

struct ColorMixingAdvancedConfig {
    bool quickPalette = false;
    Game::ColorPickFallback emptyFallback = Game::ColorPickFallback::Background;
    bool keyboardPick = false;
    bool modifyDropper = false;
    bool optimizeGameDropper = false;
};

struct ColorMixingConfig : ToggleConfig {
    ColorMixingAdvancedConfig advanced;
};

struct EnhancementsConfig {
    NativeLayersConfig nativeLayers;
    ToggleConfig canvasTransform;
    PenPressureConfig penPressure;
    ToggleConfig immersiveMode;
    ToggleConfig minimumPlayers;
    ToggleConfig reconnectDrawing;
    ToggleConfig brushControls;
    ToggleConfig straightLines;
    ColorMixingConfig colorMixing;
    ToggleConfig dragScissors;
    ToggleConfig freePolygon;
    ToggleConfig hostSkip;
};

struct SettingsConfig {
    ToggleConfig mousePassthrough;
    RightClickAction rightClickAction = RightClickAction::None;
    ToggleConfig roomPrivacy;
    ToggleConfig namePrivacy;
    ToggleConfig levelUnlock;
    ToggleConfig buttonLimits;
};

struct SwitchConfig {
    EnhancementsConfig enhancements;
    SettingsConfig settings;
};

extern const SwitchConfig RuntimeSwitches;

inline const bool& CanvasTransformEnabled =
    RuntimeSwitches.enhancements.canvasTransform.enabled;
inline const bool& PenPressureEnabled =
    RuntimeSwitches.enhancements.penPressure.enabled;
inline const bool& ImmersiveModeEnabled =
    RuntimeSwitches.enhancements.immersiveMode.enabled;
inline const bool& MinimumPlayersEnabled =
    RuntimeSwitches.enhancements.minimumPlayers.enabled;
inline const bool& ReconnectDrawingEnabled =
    RuntimeSwitches.enhancements.reconnectDrawing.enabled;
inline const bool& BrushControlsEnabled =
    RuntimeSwitches.enhancements.brushControls.enabled;
inline const bool& StraightLinesEnabled =
    RuntimeSwitches.enhancements.straightLines.enabled;
inline const bool& ColorMixingEnabled =
    RuntimeSwitches.enhancements.colorMixing.enabled;
inline const bool& QuickPaletteEnabled =
    RuntimeSwitches.enhancements.colorMixing.advanced.quickPalette;
inline const bool& DragScissorsEnabled =
    RuntimeSwitches.enhancements.dragScissors.enabled;
inline const bool& FreePolygonEnabled =
    RuntimeSwitches.enhancements.freePolygon.enabled;
inline const bool& HostSkipEnabled =
    RuntimeSwitches.enhancements.hostSkip.enabled;
inline const bool& MousePassthroughEnabled =
    RuntimeSwitches.settings.mousePassthrough.enabled;
inline const bool ClickToggleEnabled =
    RuntimeSwitches.settings.rightClickAction == RightClickAction::Toggle;
inline const bool& RoomPrivacyEnabled =
    RuntimeSwitches.settings.roomPrivacy.enabled;
inline const bool& NamePrivacyEnabled =
    RuntimeSwitches.settings.namePrivacy.enabled;
inline const bool& LevelUnlockEnabled =
    RuntimeSwitches.settings.levelUnlock.enabled;
inline const bool& ButtonLimitsEnabled =
    RuntimeSwitches.settings.buttonLimits.enabled;
inline const bool& VirtualLayerNumberShortcuts =
    RuntimeSwitches.enhancements.nativeLayers.advanced.numberShortcuts;
inline const bool& VirtualLayerReverseNumberShortcuts =
    RuntimeSwitches.enhancements.nativeLayers.advanced.reverseNumberShortcuts;
inline const bool& PenPressureOptimizeStart =
    RuntimeSwitches.enhancements.penPressure.advanced.optimizeStart;
inline const bool& PenPressureOptimizeEnd =
    RuntimeSwitches.enhancements.penPressure.advanced.optimizeEnd;
inline const bool& PenPressureFillEndGap =
    RuntimeSwitches.enhancements.penPressure.advanced.fillEndGap;
inline const bool& PenPressureIgnoreSingleClick =
    RuntimeSwitches.enhancements.penPressure.advanced.ignoreSingleClick;
inline const bool& ColorMixingModifyDropper =
    RuntimeSwitches.enhancements.colorMixing.advanced.modifyDropper;
inline const bool& ColorMixingOptimizeGameDropper =
    RuntimeSwitches.enhancements.colorMixing.advanced.optimizeGameDropper;
inline const bool& ColorMixingKeyboardPick =
    RuntimeSwitches.enhancements.colorMixing.advanced.keyboardPick;

}
