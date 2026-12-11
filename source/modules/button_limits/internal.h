#pragma once

#include "runtime/module.h"
#include <functional>
#include <memory>

namespace Strokora::Game::ButtonLimits {

struct Backend {
    std::function<bool()> ready;
    std::function<Core::Result(bool)> apply;
    explicit operator bool() const { return ready && apply && ready(); }
};
std::unique_ptr<Core::IModule> createModule(Backend backend);

}
