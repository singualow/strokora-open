#pragma once

#include "runtime/game/contract/objects.h"

namespace Strokora::Game::Capabilities {

using namespace Events;

class Scissors {
public:
    enum class EraseResult { NotGrouped = 0, Completed = 1, Failed = 2 };

    virtual ~Scissors() = default;
    virtual bool readScissorTarget(
        SelectiveLineEraseRef eraser,
        DrawModuleRef& module,
        DrawableRef& drawable) = 0;
    virtual EraseResult deletePressureGroup(
        DrawModuleRef module,
        DrawableRef drawable) = 0;
    virtual bool commitCapturedUndo(DrawModuleRef module) = 0;
    virtual void deleteDrawable(
        DrawModuleRef module,
        DrawableRef drawable) = 0;
};

}
