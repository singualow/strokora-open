#pragma once

#include "runtime/game/bindings/contract.h"

namespace Strokora::Game::Bindings {

enum class NativeMethod {
#define STROKORA_NATIVE_METHOD(ID, ...) ID,
#include "runtime/game/bindings/methods.inc"
#undef STROKORA_NATIVE_METHOD
#define STROKORA_EXTERNAL_METHOD(ID, ...) ID,
#include "runtime/game/bindings/external.inc"
#undef STROKORA_EXTERNAL_METHOD
    Count
};
inline constexpr MethodContract ConNativeMethods[]{
#define STROKORA_NATIVE_METHOD(ID, ...) method("Assembly-CSharp", __VA_ARGS__),
#include "runtime/game/bindings/methods.inc"
#undef STROKORA_NATIVE_METHOD
#define STROKORA_EXTERNAL_METHOD(ID, ...) method(__VA_ARGS__),
#include "runtime/game/bindings/external.inc"
#undef STROKORA_EXTERNAL_METHOD
};
enum class NativeField {
#define STROKORA_NATIVE_FIELD(ID, ...) ID,
#include "runtime/game/bindings/fields.inc"
#undef STROKORA_NATIVE_FIELD
    Count
};
inline constexpr FieldContract ConNativeFields[]{
#define STROKORA_NATIVE_FIELD(ID, ...) {"Assembly-CSharp", __VA_ARGS__},
#include "runtime/game/bindings/fields.inc"
#undef STROKORA_NATIVE_FIELD
};

inline constexpr auto ConByteMappingLookup = method("mscorlib", "System.Collections.Generic.Dictionary<System.Byte,System.Byte>",
    "TryGetValue", "System.Boolean", false, "System.Byte", "System.Byte&");

}
