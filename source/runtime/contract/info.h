#pragma once

#include <cstdint>
#include <string>

namespace Strokora::Game {

enum class RuntimeState : std::uint8_t { Starting, Ready, Failed };

class RuntimeInfoSource {
public:
    virtual ~RuntimeInfoSource() = default;
    virtual RuntimeState startupState() const noexcept = 0;
    virtual std::string statusText() const = 0;
    virtual std::string currentSceneText() const = 0;
};

}
