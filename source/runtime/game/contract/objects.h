#pragma once

#include <cstdint>
#include <type_traits>

namespace Strokora::Game::Events {

template <typename Tag>
class ObjectRef {
public:
    constexpr ObjectRef() noexcept = default;
    explicit constexpr ObjectRef(void* value) noexcept : _value(value) {}

    constexpr void* get() const noexcept { return _value; }
    explicit constexpr operator bool() const noexcept {
        return _value != nullptr;
    }

    friend constexpr bool operator==(
        ObjectRef left, ObjectRef right) noexcept {
        return left._value == right._value;
    }
    friend constexpr bool operator!=(
        ObjectRef left, ObjectRef right) noexcept {
        return !(left == right);
    }

private:
    void* _value = nullptr;
};

struct PersistentIntTag;
struct ScrollBrushTag;
struct MultiEraserTag;
using MultiEraserRef = ObjectRef<MultiEraserTag>;
struct PaletteManagerTag;
struct DrawModuleTag;
struct DrawableTag;
struct UndoSystemTag;
struct UndoEventTag;
struct ShapeCreatorTag;
struct PolylinePointsTag;
struct SelectiveLineEraseTag;
struct SelectiveFillableTag;
struct PointerEventTag;
struct CollisionMatrixTag;
struct ExistingLinesTag;
struct DrawableListTag;
struct DrawingListTag;
struct ChainPlayerTag;
struct PlayerNameOwnerTag;
struct ManagedStringTag;
struct SyncControllerTag;
struct PartyMessageTag;

using PersistentIntRef = ObjectRef<PersistentIntTag>;
using ScrollBrushRef = ObjectRef<ScrollBrushTag>;
using PaletteManagerRef = ObjectRef<PaletteManagerTag>;
using DrawModuleRef = ObjectRef<DrawModuleTag>;
using DrawableRef = ObjectRef<DrawableTag>;
using UndoSystemRef = ObjectRef<UndoSystemTag>;
using UndoEventRef = ObjectRef<UndoEventTag>;
using ShapeCreatorRef = ObjectRef<ShapeCreatorTag>;
using PolylinePointsRef = ObjectRef<PolylinePointsTag>;
using SelectiveLineEraseRef = ObjectRef<SelectiveLineEraseTag>;
using SelectiveFillableRef = ObjectRef<SelectiveFillableTag>;
using PointerEventRef = ObjectRef<PointerEventTag>;
using CollisionMatrixRef = ObjectRef<CollisionMatrixTag>;
using ExistingLinesRef = ObjectRef<ExistingLinesTag>;
using DrawableListRef = ObjectRef<DrawableListTag>;
using DrawingListRef = ObjectRef<DrawingListTag>;
using ChainPlayerRef = ObjectRef<ChainPlayerTag>;
using PlayerNameOwnerRef = ObjectRef<PlayerNameOwnerTag>;
using ManagedStringRef = ObjectRef<ManagedStringTag>;
using SyncControllerRef = ObjectRef<SyncControllerTag>;
using PartyMessageRef = ObjectRef<PartyMessageTag>;

struct Vector2 {
    float x = 0.0f;
    float y = 0.0f;
};

static_assert(sizeof(Vector2) == sizeof(float) * 2,
              "Vector2 must remain ABI compatible");
static_assert(std::is_standard_layout_v<Vector2>,
              "Vector2 must remain standard layout");
static_assert(std::is_trivially_copyable_v<Vector2>,
              "Vector2 must remain trivially copyable");

}
