#pragma once

#include "runtime/contract/settings.h"

namespace Strokora::Game::StrokeSmoothing {

inline constexpr Core::SettingKey<int> ConStrength{{1}};
inline constexpr int ConDefaultStrength = 50;

inline Core::SettingDefinition strengthDefinition() {
    return {Core::ModuleIds::ConStrokeSmoothing, ConStrength.id,
        "STROKORA_PluginConfig_stroke_smoothing.strength", Core::SettingType::Integer,
        ConDefaultStrength, 0, 100, "平滑强度（%）", {}};
}

}
