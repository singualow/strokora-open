#pragma once

#include "runtime/game/contract/objects.h"

#include <functional>

namespace Strokora::Game::LobbyFullscreen {

inline constexpr const char* ConSuspendedReason =
    "全屏画画时暂时不能用，退出茶绘或关闭全屏后恢复";
inline constexpr const char* ConConfirmation =
    "打开后，在茶绘里可以画到画板外面。\n\n"
    "在茶绘里使用时，画布缩放、矢量填色、拖动颜色涂色、"
    "快捷取色和右键打开菜单会暂时不能用。快速唤出调色盘还能用。\n\n"
    "离开茶绘，或关掉这个功能，它们就会恢复。开关还开着时，"
    "再进茶绘会自动启用。重启游戏后，需要重新打开。\n\n"
    "画板外画的东西，可能填不上色，在缩略图和导出的图片里也可能看不全。";

bool isActive() noexcept;

struct Backend {
    std::function<bool()> ready;
    std::function<int(bool)> tick;
    std::function<bool()> activate;
    std::function<void()> reset;
    std::function<int(Events::DrawModuleRef, Events::Vector2&)> point;
};

}
