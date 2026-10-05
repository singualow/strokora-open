#pragma once

#include "runtime/game/contract/hooks.h"
#include <cstdint>
#include <string>

namespace Strokora::Game {

enum class HookFailureScope : std::uint8_t { Core, Graphics };

enum class HookFailureLocation : std::uint8_t {
    Unknown,
    GameHook,
    Registry,
    Bindings,
    Threads,
    Transaction,
    Present,
    ResizeBuffers,
    WindowClass,
    CaptureWindow,
    D3dDevice,
    DeviceCapture,
    WindowProcedure,
};

enum class HookFailureReason : std::uint8_t {
    Unknown,
    TargetMissing,
    ResolverMissing,
    RegistryOwned,
    InvalidBinding,
    BindingConflict,
    OperationAllocation,
    UnsupportedTarget,
    ThreadSnapshot,
    ThreadOpen,
    ThreadAccessDenied,
    ThreadEnlist,
    ThreadStateChanged,
    TransactionBusy,
    TransactionBegin,
    TransactionCommit,
    TransactionAbort,
    AccessDenied,
    WindowClass,
    CaptureWindow,
    D3dDevice,
    DeviceCaptureTimeout,
    WindowProcedure,
    OriginalUnavailable,
    SignatureMismatch,
};

struct HookFailure {
    HookFailureScope scope = HookFailureScope::Core;
    HookFailureLocation location = HookFailureLocation::Unknown;
    Events::HookPoint point{};
    HookFailureReason reason = HookFailureReason::Unknown;
    std::uint64_t missingTargetMask = 0;
    std::uint64_t signatureMismatchMask = 0;
    bool rollbackFailed = false;
};

std::string describeHookFailure(const HookFailure& failure);

}
