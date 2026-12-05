#pragma once

#include "runtime/contract/host.h"
#include "runtime/contract/render.h"
#include "runtime/contract/window.h"
#include "runtime/contract/click.h"
#include "runtime/contract/info.h"
#include "runtime/game/contract/shortcuts.h"

namespace Strokora::Platform::Windows::Hooks {

struct RuntimeViews {
    Game::WindowRuntime& window;
    Game::RenderHost& render;
    Game::LifecycleHost& lifecycle;
    const Game::RuntimeInfoSource& info;
    const Game::ShortcutSource& shortcuts;
    Game::RightClickPolicy& rightClick;
};

}
