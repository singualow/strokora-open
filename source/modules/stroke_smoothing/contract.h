#pragma once

#include "runtime/game/contract/objects.h"

#include <functional>

namespace Strokora::Game::StrokeSmoothing {

struct Backend {
    std::function<bool()> ready;
    std::function<bool(Events::DrawModuleRef, int strengthPercent)> begin;
    std::function<bool(Events::DrawModuleRef, bool observeAppend)> observe;
    std::function<void()> reset;
};

}
