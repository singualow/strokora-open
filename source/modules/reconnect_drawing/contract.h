#pragma once

#include "runtime/game/contract/objects.h"
#include <functional>
#include <optional>
#include <string>

namespace Strokora::Game::ReconnectDrawing {

struct Backend {
    std::function<bool()> isReady;
    std::function<std::optional<std::string>()> tick;
    std::function<void()> reset;
    std::function<bool()> shouldIgnorePause;
    enum class Drawing { Block = -1, Original, Scoped };
    std::function<Drawing(Events::DrawModuleRef)> beginDrawing;
    std::function<void(bool)> endDrawing;
};

}
