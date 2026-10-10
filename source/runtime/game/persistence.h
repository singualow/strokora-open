#pragma once
#include "runtime/persistence.h"
namespace Strokora::Game::Internal {
class MonoApi;
PersistenceService::Backend makeGamePersistenceBackend(MonoApi& game);
}
