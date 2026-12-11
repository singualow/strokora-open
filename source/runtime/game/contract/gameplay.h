#pragma once

namespace Strokora::Game::Capabilities {
class Chain {
public:
    virtual ~Chain() = default;
    virtual void tryHostSkipChainPresentation() = 0;
};
}
