#pragma once

#include "runtime/contract/lifecycle.h"

namespace Strokora::Game::Capabilities {

class Privacy {
public:
    virtual ~Privacy() = default;
    virtual Core::Result setRoomCodeHidden(bool isHidden) = 0;
    virtual Core::Result setNameHidden(bool isHidden) = 0;
};

}
