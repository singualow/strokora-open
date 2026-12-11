#pragma once
#include "runtime/game/contract/objects.h"
#include <functional>
namespace Strokora::Game::StraightLines {
struct Backend {
    std::function<bool()> ready;
    std::function<bool(Events::DrawModuleRef)> begin;
    std::function<bool(Events::DrawModuleRef)> straighten;
    std::function<void()> reset;
};
}
