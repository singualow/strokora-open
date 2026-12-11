#pragma once

#include <functional>
#include <utility>

namespace Strokora::Game::Capabilities {

class Undo {
public:
    class Scope {
    public:
        Scope() noexcept = default;
        explicit Scope(std::function<void()> release) noexcept
            : _release(std::move(release)) {}
        Scope(const Scope&) = delete;
        Scope& operator=(const Scope&) = delete;
        Scope(Scope&& other) noexcept
            : _release(std::move(other._release)) {
            other._release = {};
        }
        Scope& operator=(Scope&&) = delete;
        ~Scope() { if (_release) _release(); }

    private:
        std::function<void()> _release;
    };

    virtual ~Undo() = default;
    [[nodiscard]] virtual Scope begin() noexcept = 0;
};

}
