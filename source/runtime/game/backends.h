#pragma once

#include "runtime/services.h"
#include <memory>

namespace Strokora::Game::Internal {
class MonoApi;
class UiService;
class ModuleManager;
class PersistenceService;
std::unique_ptr<ModuleBackendServices> makeModuleBackends(MonoApi& game, UiService& ui, ModuleManager& modules,PersistenceService& persistence);
}
