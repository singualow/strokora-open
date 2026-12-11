#pragma once
#include "runtime/game/contract/input.h"
#include <string_view>
namespace Strokora::Game::Internal {
ShortcutSnapshot decodeGameShortcuts(std::string_view serialized);
}
