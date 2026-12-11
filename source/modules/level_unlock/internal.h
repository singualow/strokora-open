#pragma once

#include "runtime/module.h"

#include <functional>
#include <memory>

namespace Strokora::Game::LevelUnlock {

struct Backend {
    std::function<bool()> isReady;
    std::function<Core::Result(bool)> apply;
    explicit operator bool() const { return isReady && apply && isReady(); }
};
std::unique_ptr<Core::IModule> createModule(Backend backend);

}
