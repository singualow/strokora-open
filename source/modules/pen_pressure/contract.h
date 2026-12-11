#pragma once

#include "runtime/game/contract/objects.h"

namespace Strokora::Game::Capabilities {

using namespace Events;

class Pressure {
public:
    struct StrokeOptions {
        bool optimizeStart = true;
        bool optimizeEnd = true;
        bool fillEndGap = true;
        bool ignoreSingleClick = false;
    };

    enum class FinishResult { Native = 0, NativeWithoutPoint = 1, Completed = 2 };

    virtual ~Pressure() = default;
    virtual bool isPenPressureEnabled() = 0;
    virtual void togglePenPressure() = 0;
    virtual float readRawPressure() = 0;
    virtual void beginPressureStroke(
        DrawModuleRef module,
        StrokeOptions options) = 0;
    virtual bool isPressureStrokeActive(DrawModuleRef module) = 0;
    virtual FinishResult buildPressureStroke(
        DrawModuleRef module,
        bool addFinishingPoint) = 0;
    virtual void commitPressureUndo(DrawModuleRef module) = 0;
    virtual void cancelPressureStroke() = 0;
    virtual void finishEnhancedStroke() = 0;
    virtual void tickPressureStrokes() = 0;
    virtual bool recordSyncDrawingLine(DrawModuleRef module, PartyMessageRef message) = 0;
    virtual bool flushPressureStrokes(bool finishActive = false) = 0;
    virtual void stopPressureWork() = 0;
    virtual void resetPressureSession() = 0;
    virtual float addPressureSample(
        DrawModuleRef module,
        Vector2 point,
        float pressure) = 0;
    virtual void setLastPointThickness(
        DrawModuleRef module,
        float factor) = 0;
};

}
