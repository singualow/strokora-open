#pragma once

#include "runtime/contract/lifecycle.h"
#include "runtime/contract/presentation.h"

namespace Strokora::Game {

class WindowRuntime {
public:
    virtual ~WindowRuntime() = default;
    virtual void tick(bool inputAvailable) = 0;
    virtual void publishInputMessage(std::uint32_t message, std::uintptr_t word, std::intptr_t value) = 0;
    virtual Core::Result setGameMouseBlocked(bool blocked, bool finishReleasedStroke) = 0;
    virtual bool isOverlayActive(OverlayKind kind) const = 0;
    virtual bool isOverlayHit(OverlayKind kind, float x, float y) const = 0;
};

}
