#pragma once

#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>
#include <utility>
#include <vector>

namespace Strokora::Game::Capabilities {

inline constexpr char ConHiddenLayerMessage[] = "当前图层处于隐藏状态";

enum class LayerEditResult : std::int32_t {
    Applied = 0, Unchanged = 1, Rejected = 2,
    Stale = 3, Unavailable = 4, PublishedFault = 5,
    Busy = 6, Failed = 7,
};

struct LayerEntry {
    int id = 0;
    std::string name;
    bool isVisible = true;
    char shortcut = '\0';
    std::uint64_t drawableCount = 0;
    int opacity = 100;
    bool locked = false;
};

struct LayerDocumentSnapshot {
    std::uint64_t generation = 0;
    std::uint64_t revision = 0;
    std::uint64_t drawableRevision = 0;
    int selectedLayerId = 0;
    std::vector<LayerEntry> layers;
};

inline bool decodeLayerDocumentSnapshot(
    const std::vector<std::int64_t>& values, LayerDocumentSnapshot& destination) {
    if (values.size() != 14 || values[0] != 2 || values[1] <= 0 || values[2] <= 0 || values[3] < 1 || values[3] > 3 || values[10] <= 0) return false;
    LayerDocumentSnapshot result;
    result.generation = static_cast<std::uint64_t>(values[1]);
    result.revision = static_cast<std::uint64_t>(values[2]);
    result.selectedLayerId = static_cast<int>(values[3]);
    result.drawableRevision = static_cast<std::uint64_t>(values[10]);
    for (std::size_t offset = 4; offset < 10; offset += 2) {
        const auto id = values[offset], visible = values[offset + 1];
        if (id != static_cast<std::int64_t>((offset - 4) / 2 + 1) || visible < 0 || visible > 1) return false;
        const auto count = values[11 + (offset - 4) / 2];
        if (count < 0 || count > std::numeric_limits<int>::max()) return false;
        LayerEntry entry;
        entry.id = static_cast<int>(id);
        entry.isVisible = visible != 0;
        entry.drawableCount = static_cast<std::uint64_t>(count);
        result.layers.push_back(std::move(entry));
    }
    destination = std::move(result);
    return true;
}

enum class LayerCommandType : std::uint8_t {
    None = 0, Select = 1, Add = 2, ToggleVisibility = 3, Lock = 4, Opacity = 5, Move = 6, Delete = 7, Clear = 8, Reorder = 9,
    ToggleOpacityEditor = 10,
};

struct LayerCommand {
    LayerCommandType type = LayerCommandType::None;
    int layerId = 0;
    std::uint64_t generation = 0;
    std::uint64_t revision = 0;
    std::uint64_t layoutVersion = 0;
    int value = 0;

    explicit operator bool() const noexcept {
        return type != LayerCommandType::None;
    }
};

struct LayerHintAnchor {
    std::uint16_t centerX = 0;
    std::uint16_t centerY = 0;
    std::uint32_t viewportWidth = 0;
    std::uint32_t viewportHeight = 0;
    bool isBadgeTopLeft = false;
    bool isBadgeCenter = false;
};

struct LayerSelectorModel {
    std::uint64_t generation = 0;
    std::uint64_t revision = 0;
    bool isVisible = false;
    bool isDrawingAvailable = false;
    bool isNumberShortcutsEnabled = true;
    bool isShowExpandHint = false;
    bool isExpandHintAnchorValid = false;
    bool isExpandHintTopLeft = false;
    LayerHintAnchor expandHintAnchor;
    int selectedLayerId = 0;
    bool isSelectedLayerVisible = true;
    std::uint64_t hiddenDrawWarningSequence = 0;
    bool hasStatusError = false;
    std::string status;
    std::string toggleShortcut;
    std::vector<LayerEntry> layers;
    bool virtualBoard = false;
    int opacityEditorLayerId = 0;
};

}
