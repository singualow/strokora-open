#include "runtime/defaults.h"

namespace Strokora::SwitchDefaults {

constexpr SwitchConfig makeSwitchConfig() noexcept {
    SwitchConfig config{};


    config.enhancements.nativeLayers.advanced.numberShortcuts = true;
    config.enhancements.nativeLayers.advanced.reverseNumberShortcuts = false;

    config.enhancements.canvasTransform.enabled = true;

    config.enhancements.penPressure.enabled = true;
    config.enhancements.penPressure.advanced.optimizeStart = true;
    config.enhancements.penPressure.advanced.optimizeEnd = false;
    config.enhancements.penPressure.advanced.fillEndGap = true;
    config.enhancements.penPressure.advanced.ignoreSingleClick = true;

    config.enhancements.immersiveMode.enabled = true;

    config.enhancements.minimumPlayers.enabled = true;
    config.enhancements.reconnectDrawing.enabled = true;
    config.enhancements.brushControls.enabled = true;
    config.enhancements.straightLines.enabled = true;

    config.enhancements.colorMixing.enabled = true;
    config.enhancements.colorMixing.advanced.emptyFallback = Game::ColorPickFallback::Background;
    config.enhancements.colorMixing.advanced.keyboardPick = true;
    config.enhancements.colorMixing.advanced.modifyDropper = true;
    config.enhancements.colorMixing.advanced.optimizeGameDropper = true;

    config.enhancements.colorMixing.advanced.quickPalette = true;

    config.enhancements.dragScissors.enabled = true;
    config.enhancements.freePolygon.enabled = true;
    config.enhancements.hostSkip.enabled = true;


    config.settings.mousePassthrough.enabled = false;
    config.settings.rightClickAction = RightClickAction::None;
    config.settings.roomPrivacy.enabled = false;
    config.settings.namePrivacy.enabled = false;
    config.settings.levelUnlock.enabled = false;
    config.settings.buttonLimits.enabled = true;

    return config;
}

constexpr SwitchConfig ConCompiledSwitches = makeSwitchConfig();

const SwitchConfig RuntimeSwitches = ConCompiledSwitches;

}
