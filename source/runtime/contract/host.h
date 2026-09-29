#pragma once

namespace Strokora::Game {

class LifecycleHost {
public:
    virtual ~LifecycleHost() = default;
    virtual void notifySceneStartupComplete() = 0;
    virtual void beginShutdown() = 0;
    virtual void disableRuntimeHooks() = 0;
};

}
