#pragma once

#include "runtime/game/contract/objects.h"

namespace Strokora::Game::Capabilities {

using namespace Events;

class Shapes {
public:
    virtual ~Shapes() = default;
    virtual void setPolygonMinimumDistance(
        ShapeCreatorRef creator,
        float distance) = 0;
};

}
