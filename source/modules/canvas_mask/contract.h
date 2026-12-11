#pragma once

namespace Strokora::Game::CanvasMask {

struct Backend {
    virtual ~Backend() = default;
    virtual void updateMask(bool toggle) = 0;
};

}
