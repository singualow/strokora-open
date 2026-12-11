#pragma once

#include "runtime/game/contract/input.h"

#include <array>

namespace Strokora::Ui::SettingsModel {

struct ShortcutDescription {
    Game::ShortcutId id;
    const char* title;
};

inline constexpr std::array<ShortcutDescription, Game::ConShortcutCount>
    ConShortcutDescriptions{{
        {Game::ShortcutId::ToggleUi,
         "显示或隐藏插件"},
        {Game::ShortcutId::StraightLine,
         "快速绘制直线"},
        {Game::ShortcutId::TogglePressure,
         "开关压感画笔"},
        {Game::ShortcutId::ToggleLayerPanel,
         "展开或收起图层"},
        {Game::ShortcutId::LoadBrushSlot1,
         "使用画笔一"},
        {Game::ShortcutId::LoadBrushSlot2,
         "使用画笔二"},
        {Game::ShortcutId::LoadBrushSlot3,
         "使用画笔三"},
        {Game::ShortcutId::SaveBrushSlot1,
         "保存画笔一"},
        {Game::ShortcutId::SaveBrushSlot2,
         "保存画笔二"},
        {Game::ShortcutId::SaveBrushSlot3,
         "保存画笔三"},
        {Game::ShortcutId::ToggleImmersive,
         "开关沉浸绘画"},
        {Game::ShortcutId::HostSkip,
         "快捷键跳过作品展示"},
        {Game::ShortcutId::ToggleQuickPalette,
         "打开或关闭调色盘"},
        {Game::ShortcutId::HoldColorPicker,
         "使用键盘取色"},
        {Game::ShortcutId::ToggleCanvasMask, "一键遮挡接龙展示的画布"},
    }};

inline const char* gameShortcutName(std::uint8_t action) noexcept {
    constexpr std::array<const char*, 15> ConNames{{
        "画笔", "增大画笔", "清空画布", "形状工具", "取色器",
        "设置背景色", "油漆桶", "聊天", "橡皮擦", "减小画笔",
        "撤销", "重做", "像素直线", "内容管理", "多重橡皮擦",
    }};
    return action < ConNames.size() ? ConNames[action] : "游戏操作";
}

}
