#pragma once

#include "runtime/game/contract/objects.h"

namespace Strokora::Game::Capabilities {

using namespace Events;

class Brush {
public:
    virtual ~Brush() = default;
    virtual bool isBrushSize(PersistentIntRef object) const noexcept = 0;
    virtual void rememberBrushValue(int value) noexcept = 0;
    virtual bool setBrushRangeEnabled(bool isEnabled) = 0;
    virtual int brushSize() = 0;
    virtual void setBrushSize(int value) = 0;
    virtual void configureBrushSlider(ScrollBrushRef object) = 0;
    virtual void applyBrushToCurrentLine(DrawModuleRef module) = 0;
    virtual int loadBrushSlot(int slot, int defaultValue) = 0;
    virtual void saveBrushSlot(int slot, int value) = 0;
};

}
