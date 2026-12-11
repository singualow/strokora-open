#pragma once

#include "modules/native_layers/contract/model.h"
#include <algorithm>
#include <cmath>
#include <memory>
#include <mutex>

namespace Strokora::Ui::Overlay {

struct LayerOverlayFrame {
    std::shared_ptr<const Game::Capabilities::LayerSelectorModel> model;
    std::uint64_t layout = 0;
    bool inputAvailable = true;
};

class LayerOverlayState final {
public:
    using Model = Game::Capabilities::LayerSelectorModel;
    using Command = Game::Capabilities::LayerCommand;

    void publish(Model model) {
        auto value = std::make_shared<const Model>(std::move(model));
        std::lock_guard<std::mutex> lock(_mutex);
        if (!_frame.model || !sameLayout(*_frame.model, *value)) invalidateLocked();
        _frame.model = std::move(value);
    }

    LayerOverlayFrame snapshot() const {
        std::lock_guard<std::mutex> lock(_mutex);
        return _frame;
    }

    void reset() noexcept {
        std::lock_guard<std::mutex> lock(_mutex);
        invalidateLocked();
        _frame.model.reset();
    }

    void invalidateLayout() noexcept {
        std::lock_guard<std::mutex> lock(_mutex);
        invalidateLocked();
    }

    void setInputAvailable(bool available) noexcept {
        std::lock_guard<std::mutex> lock(_mutex);
        if (_frame.inputAvailable == available) return;
        _frame.inputAvailable = available;
        invalidateLocked();
    }

    void observeViewport(float width, float height, float dpi) noexcept {
        std::lock_guard<std::mutex> lock(_mutex);
        if (_width == width && _height == height && _dpi == dpi) return;
        _width = width; _height = height; _dpi = dpi;
        invalidateLocked();
    }

    bool publishBounds(const LayerOverlayFrame& frame, float left, float top, float right, float bottom) noexcept {
        std::lock_guard<std::mutex> lock(_mutex);
        if (!matchesLocked(frame) || !validViewportLocked() || !_frame.inputAvailable || !frame.model->isVisible ||
            !frame.model->isDrawingAvailable || !std::isfinite(left) || !std::isfinite(top) ||
            !std::isfinite(right) || !std::isfinite(bottom) || left >= right || top >= bottom) return false;
        _left = left; _top = top; _right = right; _bottom = bottom; _active = true;
        return true;
    }

    void clearBounds(const LayerOverlayFrame& frame) noexcept {
        std::lock_guard<std::mutex> lock(_mutex);
        if (matchesLocked(frame)) _active = false;
    }

    Command bind(const LayerOverlayFrame& frame, Command command) const noexcept {
        std::lock_guard<std::mutex> lock(_mutex);
        if (!command || !matchesLocked(frame) || !validViewportLocked() || !_frame.inputAvailable ||
            !frame.model->isDrawingAvailable || !frame.model->isVisible) return {};
        command.generation = frame.model->generation;
        command.revision = frame.model->revision;
        command.layoutVersion = frame.layout;
        return command;
    }

    static bool acknowledgesReorder(const LayerOverlayFrame& before, const Command& move, const LayerOverlayFrame& after) {
        if (!before.model || !after.model || !before.inputAvailable || !after.inputAvailable ||
            !before.model->virtualBoard || !before.model->isVisible || !before.model->isDrawingAvailable ||
            move.type != Game::Capabilities::LayerCommandType::Reorder || move.layerId == move.value ||
            move.layoutVersion != before.layout || after.layout != before.layout + 1 ||
            move.generation != before.model->generation || move.revision != before.model->revision ||
            after.model->revision != move.revision + 1 || before.model->selectedLayerId != after.model->selectedLayerId)
            return false;
        Model expected = *before.model;
        auto& rows = expected.layers;
        const auto find = [&](int id) {
            return std::find_if(rows.begin(), rows.end(), [id](const auto& row) { return row.id == id; });
        };
        const auto source = find(move.layerId), target = find(move.value);
        if (source == rows.end() || target == rows.end()) return false;
        if (source < target)
            std::rotate(source, source + 1, target + 1);
        else
            std::rotate(target, source, source + 1);
        if (rows.size() != after.model->layers.size()) return false;
        for (std::size_t i = 0; i < rows.size(); ++i) {
            rows[i].shortcut = before.model->layers[i].shortcut;
            const auto& accepted = after.model->layers[i];
            if (rows[i].isVisible != accepted.isVisible || rows[i].opacity != accepted.opacity ||
                rows[i].locked != accepted.locked)
                return false;
        }
        return sameLayout(expected, *after.model);
    }

    bool isCurrent(const Command& command) const noexcept {
        std::lock_guard<std::mutex> lock(_mutex);
        return command && _frame.model && validViewportLocked() && _frame.inputAvailable && _frame.model->isVisible &&
               _frame.model->isDrawingAvailable && command.generation == _frame.model->generation &&
               command.layoutVersion == _frame.layout;
    }

    bool isActive() const noexcept {
        std::lock_guard<std::mutex> lock(_mutex);
        return _active && _frame.inputAvailable;
    }
    bool isHit(float x, float y) const noexcept {
        std::lock_guard<std::mutex> lock(_mutex);
        return _active && _frame.inputAvailable && x >= _left && y >= _top && x < _right && y < _bottom;
    }

private:
    static bool sameLayout(const Model& left, const Model& right) noexcept {
        if (left.generation != right.generation || left.isVisible != right.isVisible ||
            left.isDrawingAvailable != right.isDrawingAvailable ||
            left.isSelectedLayerVisible != right.isSelectedLayerVisible || left.status.empty() != right.status.empty() ||
            left.hasStatusError != right.hasStatusError ||
            left.isNumberShortcutsEnabled != right.isNumberShortcutsEnabled ||
            left.toggleShortcut != right.toggleShortcut || left.virtualBoard != right.virtualBoard ||
            left.opacityEditorLayerId != right.opacityEditorLayerId || left.layers.size() != right.layers.size()) return false;
        const bool leftHint = !left.isVisible && left.isDrawingAvailable && left.isShowExpandHint;
        const bool rightHint = !right.isVisible && right.isDrawingAvailable && right.isShowExpandHint;
        if (leftHint != rightHint || (leftHint &&
            (left.isExpandHintAnchorValid != right.isExpandHintAnchorValid ||
             left.isExpandHintTopLeft != right.isExpandHintTopLeft ||
             left.expandHintAnchor.centerX != right.expandHintAnchor.centerX ||
             left.expandHintAnchor.centerY != right.expandHintAnchor.centerY ||
             left.expandHintAnchor.viewportWidth != right.expandHintAnchor.viewportWidth ||
             left.expandHintAnchor.viewportHeight != right.expandHintAnchor.viewportHeight ||
             left.expandHintAnchor.isBadgeCenter != right.expandHintAnchor.isBadgeCenter ||
             left.expandHintAnchor.isBadgeTopLeft != right.expandHintAnchor.isBadgeTopLeft))) return false;
        for (std::size_t index = 0; index < left.layers.size(); ++index) {
            const auto& a = left.layers[index]; const auto& b = right.layers[index];
            if (a.id != b.id || a.name != b.name || a.shortcut != b.shortcut) return false;
        }
        return true;
    }
    bool matchesLocked(const LayerOverlayFrame& frame) const noexcept {
        return frame.model && _frame.model && frame.layout == _frame.layout &&
            frame.model->generation == _frame.model->generation;
    }
    bool validViewportLocked() const noexcept {
        return std::isfinite(_width) && std::isfinite(_height) && std::isfinite(_dpi) &&
            _width > 0 && _height > 0 && _dpi > 0;
    }
    void invalidateLocked() noexcept { ++_frame.layout; _active = false; }

    mutable std::mutex _mutex;
    LayerOverlayFrame _frame;
    bool _active = false;
    float _left = 0, _top = 0, _right = 0, _bottom = 0;
    float _width = 0, _height = 0, _dpi = 0;
};

}
