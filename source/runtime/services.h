#pragma once

#include "runtime/game/contract/capability.h"
#include "runtime/game/contract/ui.h"
#include "runtime/game/contract/subscriptions.h"
#include <typeinfo>

namespace Strokora::Game::Capabilities {
class Hooks; class Input; class Undo; class Brush; class Pressure;
class Palette; class Scissors; class Shapes; class Immersive;
class Chain; class Canvas; class Privacy; class Ui; class Shortcuts;
}

namespace Strokora::Game::Internal {

class ModuleBackendServices {
public:
    virtual ~ModuleBackendServices() = default;
    virtual void* resolve(Core::ModuleId owner, const std::type_info& type) noexcept = 0;
};

struct CapabilityAccess {
    ModuleBackendServices* moduleBackends = nullptr;
    Capabilities::Hooks* hooks = nullptr;
    Capabilities::Input* input = nullptr;
    Capabilities::Undo* undo = nullptr;
    Capabilities::Brush* brush = nullptr;
    Capabilities::Pressure* pressure = nullptr;
    Capabilities::Palette* palette = nullptr;
    Capabilities::Scissors* scissors = nullptr;
    Capabilities::Shapes* shapes = nullptr;
    Capabilities::Immersive* immersive = nullptr;
    Capabilities::Chain* chain = nullptr;
    Capabilities::Canvas* canvas = nullptr;
    Capabilities::Privacy* privacy = nullptr;
    Capabilities::Ui* ui = nullptr;
    Capabilities::Shortcuts* shortcuts = nullptr;
};

}
