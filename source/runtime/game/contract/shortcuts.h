#pragma once

#include "runtime/game/contract/input.h"
#include "runtime/contract/lifecycle.h"

namespace Strokora::Game {

class ShortcutSource {
public:
    virtual ~ShortcutSource() = default;
    virtual ShortcutBinding shortcut(ShortcutId id) const = 0;
};

class ShortcutEditor : public ShortcutSource {
public:
    virtual ShortcutSnapshot shortcutSnapshot() const = 0;
    virtual Core::Result setShortcut(ShortcutId id, ShortcutBinding binding) = 0;
    virtual Core::Result resetShortcuts() = 0;
};

}
