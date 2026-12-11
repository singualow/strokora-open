#pragma once

#include "runtime/module.h"

namespace Strokora::Game::FillManagement {

bool isEnabled() noexcept;
bool isOptimizationEnabled() noexcept;
bool isClickTargetEnabled() noexcept;
int gapTolerance() noexcept;

}

namespace Strokora::Game::FillSettings {
inline constexpr Core::SettingKey<bool> ConEnabled{{1}}, ConVector{{2}}, ConDrag{{3}};
inline constexpr Core::SettingKey<int> ConGapTolerance{{4}};
inline constexpr Core::SettingKey<bool> ConClickTarget{{5}};
inline constexpr Core::SettingKey<bool> ConCursorPreview{{6}};
inline constexpr int ConDefaultGapTolerance = 40, ConMaximumGapTolerance = 100;
inline std::vector<Core::SettingDefinition> definitions() {
    const auto owner = Core::ModuleIds::ConFillManagement;
    return {
        {owner, ConEnabled.id, "STROKORA_PluginConfig_fill_management.enabled", Core::SettingType::Boolean, true, 0, 1, "油漆桶涂色优化", "管理矢量填色和颜色拖动"},
        {owner, ConVector.id, "STROKORA_PluginConfig_fill_management.vector", Core::SettingType::Boolean, true, 0, 1, "矢量填色", "点击线条围成的区域即可填色。线条有小缺口时，可调高缺口容差。"},
        {owner, ConDrag.id, "STROKORA_PluginConfig_fill_management.drag", Core::SettingType::Boolean, true, 0, 1, "拖动颜色涂色", "把调色盘里的颜色拖到画布，松开后填色"},
        {owner, ConCursorPreview.id, "STROKORA_PluginConfig_fill_management.cursor_preview", Core::SettingType::Boolean, true, 0, 1, "油漆桶光标实时预览", "光标倒漆部分实时显示当前绘画颜色"},
        {owner, ConClickTarget.id, "STROKORA_PluginConfig_fill_management.click_target", Core::SettingType::Boolean, true, 0, 1, "修复游戏自身填色漂移", "点击时重新选择目标，避免给旧的高亮图元上色"},
        {owner, ConGapTolerance.id, "STROKORA_PluginConfig_fill_management.gap_tolerance", Core::SettingType::Integer, ConDefaultGapTolerance, 0, ConMaximumGapTolerance, "缺口容差", "调高可封闭更大缺口，0 不额外补缝"}};
}
}
