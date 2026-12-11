#pragma once

#include "runtime/module.h"
#include "runtime/config.h"
#include "runtime/game/contract/gameplay.h"

namespace Strokora::Game {

class GameModule : public Core::IModule {
public:
    virtual Core::Result configChanged(ConfigKey, bool) {
        return Core::Result::failure("module has no configurable value");
    }
    virtual Core::Result integerConfigChanged(ConfigKey, int) {
        return Core::Result::failure("module has no integer configurable value");
    }
};

}
