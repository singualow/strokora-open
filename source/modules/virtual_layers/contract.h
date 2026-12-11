#pragma once

#include "runtime/contract/settings.h"
#include "runtime/game/contract/drawing.h"
#include "modules/native_layers/contract/model.h"
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace Strokora::Game::VirtualLayers {
using namespace Events;

enum class Output : int {
    Submit = 1,
    Save,
    Duplicate,
    Exit
};
struct SavedDrawingTag;
struct RepairListTag;
using RepairListRef = ObjectRef<RepairListTag>;
class RepairContext final : public HookInvocation {
  public:
    static constexpr HookPoint ConHookPoint = HookPoint::RepairDrawingLines;
    explicit RepairContext(RepairListRef value) : missing(value) {
    }
    RepairListRef missing;
};
using SavedDrawingRef = ObjectRef<SavedDrawingTag>;
template <HookPoint Point> class OutputContext final : public HookInvocation {
  public:
    static constexpr HookPoint ConHookPoint = Point;
    explicit OutputContext(DrawModuleRef value) : module(value) {
    }
    DrawModuleRef module;
};
class SavedContext final : public HookInvocation {
  public:
    static constexpr HookPoint ConHookPoint = HookPoint::SketchFileSaved;
    explicit SavedContext(SavedDrawingRef value) : drawing(value) {
    }
    SavedDrawingRef drawing;
};
struct Backend {
    std::function<bool()> ready;
    std::function<void()> tick, stop;
    std::function<std::int64_t()> ticket;
    std::function<bool(bool, std::int64_t)> configure;
    std::function<std::vector<std::int64_t>()> panel;
    std::function<std::string()> status;
    std::function<bool(std::int64_t, std::int64_t, int, int, int)> edit;
    std::function<DrawModuleRef()> current;
    std::function<bool(DrawModuleRef, Output)> begin;
    std::function<void(SavedDrawingRef)> saved;
    std::function<void(DrawModuleRef, DrawableRef)> finished;
    std::function<void(DrawModuleRef)> history;
    std::function<bool(DrawModuleRef, DrawableRef)> contains;
    std::function<DrawableListRef(DrawModuleRef, DrawableListRef)> filter;
    std::function<DrawingListRef(DrawModuleRef, bool)> output;
    std::function<DrawingListRef(DrawModuleRef, bool, bool)> comicOutput;
    std::function<bool(SyncControllerRef, PartyMessageRef)> suppress;
    std::function<bool()> blocked;
    std::function<bool()> textFocused;
    std::function<bool(ChainPlayerRef, int)> matchesSubmission;
    std::function<void(DrawModuleRef)> started;
    std::function<void(RepairListRef)> repair;
    std::function<std::pair<bool, bool>()> numberKeys;
    std::function<bool()> layerControlsEnabled;
    std::function<bool(bool)> submitMaster;
    std::function<bool(DrawModuleRef)> pointerOverSurface;
    std::function<std::pair<bool, bool>()> panelVisibility;
    std::function<void(bool)> setCollapsed;
    std::function<bool(Capabilities::LayerHintAnchor&)> hintAnchor;
};
struct Layer {
    int id;
    bool visible;
    int opacity;
    bool locked;
    std::uint64_t drawableCount = 0;
};
struct State {
    std::int64_t ticket = 0, generation = 0, revision = 0;
    bool preferred = false, pending = false;
    bool hasError = false;
    int selected = 0;
    std::vector<Layer> layers;
    std::string status;
};
inline constexpr Core::SettingKey<bool> ConEnabled{{1}};
State state();
enum class SwitchSetting { Virtual, Master };
using SwitchRequest = std::function<bool(SwitchSetting, bool, std::int64_t)>;
bool request(SwitchSetting setting, bool enabled, std::int64_t ticket);
void applyMaster(bool enabled);
bool owns(DrawModuleRef module) noexcept;
bool clearing() noexcept;
bool editing() noexcept;
}
