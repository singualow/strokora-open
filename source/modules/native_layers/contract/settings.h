#pragma once

#include "runtime/contract/settings.h"

namespace Strokora::Game::NativeLayerSettings {

inline constexpr Core::SettingKey<bool> ConEnabled{{1}}, ConPanelEnabled{{2}}, ConCollapsed{{3}};
inline constexpr Core::SettingKey<int> ConDefaultLayer{{4}};
inline constexpr int ConDefaultLayerId = 2;
inline constexpr char ConCollapsedStorageKey[] = "STROKORA_VirtualLayerPanelCollapsed";

inline std::vector<Core::SettingDefinition> definitions() {
    const auto owner = Core::ModuleIds::ConNativeLayers;
    return {
        {owner, ConEnabled.id, "STROKORA_PluginConfig_native_layers.enabled", Core::SettingType::Boolean, true, 0, 1,
            "原生图层控制", "控制原生图层窗口和图层快捷键"},
        {owner, ConPanelEnabled.id, "STROKORA_PluginConfig_native_layers.panel_enabled", Core::SettingType::Boolean, true, 0, 1,
            "启用图层控制窗", "显示原生图层控制窗及最小化后的图层编号"},
        {owner, ConCollapsed.id, ConCollapsedStorageKey, Core::SettingType::Boolean, false, 0, 1,
            "最小化图层控制窗", "与图层窗口展开或收起快捷键共用状态"},
        {owner, ConDefaultLayer.id, "STROKORA_PluginConfig_native_layers.default_layer", Core::SettingType::Integer,
            ConDefaultLayerId, 1, 3, "默认图层", "进入画板或开始新的绘画回合时选择的原生图层"}};
}

}
