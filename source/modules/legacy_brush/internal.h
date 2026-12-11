#pragma once

#include "runtime/module.h"
#include <functional>

namespace Strokora::Game::LegacyBrush {
struct Backend {
    std::function<bool()> ready;
    std::function<Core::Result(bool)> apply;
};
}
