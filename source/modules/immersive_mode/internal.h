#pragma once

#include "runtime/module.h"

#include <array>
#include <functional>

namespace Strokora::Game::ImmersiveSettings {

inline constexpr Core::SettingKey<bool> ConKeepTools{{1}};
inline constexpr Core::SettingKey<bool> ConBlockChat{{2}};
inline constexpr Core::SettingKey<bool> ConHidePlugin{{3}};

inline const std::array<Core::SettingDefinition, 3>& definitions() {
    static const std::array<Core::SettingDefinition, 3> values{{
    {Core::ModuleIds::ConImmersiveMode, ConKeepTools.id,
        "STROKORA_PluginConfig_immersive_mode.keep_tools", Core::SettingType::Boolean, true, 0, 1,
        "启用左侧工具栏", "保留左侧画笔工具，可以继续点击或使用快捷键"},
    {Core::ModuleIds::ConImmersiveMode, ConBlockChat.id,
        "STROKORA_PluginConfig_immersive_mode.block_chat", Core::SettingType::Boolean, true, 0, 1,
        "屏蔽游戏聊天", "隐藏聊天消息，并阻止回车键打开聊天输入框"},
    {Core::ModuleIds::ConImmersiveMode, ConHidePlugin.id,
        "STROKORA_PluginConfig_immersive_mode.hide_plugin", Core::SettingType::Boolean, true, 0, 1,
        "隐藏插件界面", "隐藏插件窗口与图层面板，只保留计时和显示按钮"},
    }};
    return values;
}

inline bool defaultValue(Core::SettingKey<bool> key) {
    for (const auto& definition : definitions())
        if (definition.id == key.id) return std::get<bool>(definition.defaultValue);
    return false;
}

struct Options {
    bool keepTools = defaultValue(ConKeepTools);
    bool blockChat = defaultValue(ConBlockChat);

    Core::Result apply(Core::SettingId key, const Core::SettingValue& proposed,
            const std::function<bool(bool, bool)>& applyToGame) {
        const auto* value = std::get_if<bool>(&proposed);
        if (!value) return Core::Result::failure("沉浸模式配置类型错误");
        if (key == ConHidePlugin.id) return Core::Result::ok();
        bool nextKeep = keepTools, nextBlock = blockChat;
        if (key == ConKeepTools.id) nextKeep = *value;
        else if (key == ConBlockChat.id) nextBlock = *value;
        else return Core::Result::failure("未知的沉浸模式配置");
        if (!applyToGame(nextBlock, nextKeep)) return Core::Result::failure("无法应用沉浸模式配置");
        keepTools = nextKeep;
        blockChat = nextBlock;
        return Core::Result::ok();
    }
};

}
