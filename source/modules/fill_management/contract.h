#pragma once
#include "runtime/module.h"
#include "runtime/game/contract/objects.h"
#include <functional>

namespace Strokora::Game::FillManagement {
using namespace Events;
struct Backend {
    std::function<bool()> ready;
    std::function<void()> reset;
    std::function<float(DrawModuleRef, bool)> tick;
    std::function<bool(DrawModuleRef, Vector2)> fill;
    std::function<bool(DrawModuleRef)> central;
    std::function<bool(SelectiveFillableRef)> suppressRecolor;
    std::function<ExistingLinesRef(DrawModuleRef, ExistingLinesRef)> boundaries;
    std::function<void(SelectiveFillableRef)> recolored;
    std::function<void()> stop;
    std::function<bool(SelectiveFillableRef)> suppressPublishedHover;
    std::function<void(DrawModuleRef, int, bool)> toolTransition;
    std::function<void(DrawModuleRef, bool)> toolHistory;
};

float tolerancePixelsPerUnit() noexcept;
}
