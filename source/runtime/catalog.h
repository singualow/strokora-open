#pragma once

#include "runtime/module.h"
#include <array>
#include <memory>

namespace Strokora::Game::Internal {

using ModuleDescriptorFactory = Core::ModuleDescriptor (*)() noexcept;
using ModuleFactory = std::unique_ptr<Core::IModule> (*)(const Core::ModuleServices&);

struct ModuleFactoryEntry {
    Core::ModuleId id{};
    ModuleDescriptorFactory manifest = nullptr;
    ModuleFactory create = nullptr;
};

const std::array<ModuleFactoryEntry, Core::ConModuleCount>&
builtinModuleFactories() noexcept;

}
