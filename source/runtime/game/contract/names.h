#pragma once

#include "runtime/game/contract/objects.h"
#include "runtime/game/contract/context.h"

namespace Strokora::Game::Events {

class LobbyPlayerNameSetContext final : public HookInvocation {
public:
    static constexpr HookPoint ConHookPoint =
        HookPoint::LobbyPlayerNameSet;
    LobbyPlayerNameSetContext(
        PlayerNameOwnerRef target,
        ManagedStringRef playerName,
        bool self)
        : owner(target), name(playerName), isSelf(self) {}
    PlayerNameOwnerRef owner;
    ManagedStringRef name;
    bool isSelf = false;
};

class PlayerListNameSetContext final : public HookInvocation {
public:
    static constexpr HookPoint ConHookPoint =
        HookPoint::PlayerListNameSet;
    PlayerListNameSetContext(
        PlayerNameOwnerRef target,
        ManagedStringRef playerName,
        bool self)
        : owner(target), name(playerName), isSelf(self) {}
    PlayerNameOwnerRef owner;
    ManagedStringRef name;
    bool isSelf = false;
};

class PlayerAvatarHeadInitContext final : public HookInvocation {
public:
    static constexpr HookPoint ConHookPoint =
        HookPoint::PlayerAvatarHeadInit;
    PlayerAvatarHeadInitContext(
        PlayerNameOwnerRef target,
        ManagedStringRef playerName,
        bool self)
        : owner(target), name(playerName), isSelf(self) {}
    PlayerNameOwnerRef owner;
    ManagedStringRef name;
    bool isSelf = false;
};

class LobbyChatAddTextContext final : public HookInvocation {
public:
    static constexpr HookPoint ConHookPoint =
        HookPoint::LobbyChatAddText;
    LobbyChatAddTextContext(
        PlayerNameOwnerRef target,
        ManagedStringRef playerName)
        : owner(target), name(playerName) {}
    PlayerNameOwnerRef owner;
    ManagedStringRef name;
};

}
