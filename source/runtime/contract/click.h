#pragma once

namespace Strokora::Game {

class RightClickPolicy {
public:
    virtual ~RightClickPolicy() = default;
    virtual bool shouldToggleOnRightClick() const = 0;
    virtual bool isRightClickReserved() const = 0;
    virtual bool consumeRightClickToggleSuppression() = 0;
};

}
