#pragma once
#include "runtime/game/contract/objects.h"
#include <functional>

namespace Strokora::Game::LassoErase {
struct Backend {
    std::function<bool()> ready;
    std::function<bool(Events::MultiEraserRef)> activate;
    std::function<bool(Events::DrawModuleRef, Events::DrawableRef)> eraseBatchItem;
    std::function<bool(Events::MultiEraserRef, bool)> update;
    std::function<void()> reset;
    std::function<void()> restore;
};
}
