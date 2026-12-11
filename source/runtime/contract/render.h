#pragma once

#include "runtime/contract/presentation.h"

namespace Strokora::Game {

class RenderHost {
public:
    virtual ~RenderHost() = default;
    virtual void present(RenderFrame frame) = 0;
    virtual void overlay() = 0;
    virtual bool shouldSuppressModuleUi() const = 0;
};

}
