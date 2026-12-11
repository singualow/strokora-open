#pragma once
#include "runtime/module.h"
#include "runtime/defaults.h"

namespace Strokora::Game::ColorMixing {

bool isEnabled() noexcept;
inline constexpr Core::SettingKey<bool> ConQuickPalette{{1}};
inline constexpr Core::SettingKey<bool> ConRightClickPick{{2}};
inline Core::SettingDefinition rightClickDefinition() {
    return {Core::ModuleIds::ConColorMixing, ConRightClickPick.id, "STROKORA_PluginConfig_color_mixing.right_click_pick",
        Core::SettingType::Boolean, true, 0, 1,
        "使用鼠标右键快速取色", "在画布上按住鼠标右键取色，拖动时混合经过的颜色"};
}
inline Core::SettingDefinition paletteDefinition() {
    return {Core::ModuleIds::ConColorMixing, ConQuickPalette.id, "STROKORA_PluginConfig_color_mixing.quick_palette",
        Core::SettingType::Boolean, Strokora::SwitchDefaults::QuickPaletteEnabled, 0, 1,
        "快速唤出调色盘", "在当前画笔位置快速打开游戏自带调色盘"};
}

}
