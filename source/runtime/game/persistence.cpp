#include "runtime/game/persistence.h"
#include "runtime/game/adapter.h"

namespace Strokora::Game::Internal {

PersistenceService::Backend makeGamePersistenceBackend(MonoApi& game) {
    PersistenceService::Backend backend;
    backend.hasKey = [&game](std::string_view key) {
        return game.persistenceHasKey(key);
    };
    backend.loadInt = [&game](std::string_view key, int fallback) {
        return game.persistenceLoadInt(key, fallback);
    };
    backend.loadString = [&game](std::string_view key) {
        return game.persistenceLoadString(key);
    };
    backend.storeInt = [&game](std::string_view key, int value) {
        return game.persistenceStoreInt(key, value);
    };
    backend.storeString =
        [&game](std::string_view key, std::string_view value) {
            return game.persistenceStoreString(key, value);
        };
    backend.flush = [&game] { return game.persistenceFlush(); };
    backend.applyRoomPrivacy = [&game](bool isHidden) {
        return game.applyNativeRoomPrivacy(isHidden);
    };
    return backend;
}

}
