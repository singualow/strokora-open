#include "runtime/failure.h"

namespace Strokora::Game::Events {
const char* hookPointName(HookPoint point) noexcept {
    switch (point) {
    case HookPoint::MultiEraserActivate: return "MultiEraserActivate";
    case HookPoint::MultiEraserUpdate: return "MultiEraserUpdate";
    case HookPoint::MinPlayers: return "MinPlayers";
    case HookPoint::PersistentIntSet: return "PersistentIntSet";
    case HookPoint::GameShortcutInput: return "GameShortcutInput";
    case HookPoint::TryAddPoint: return "TryAddPoint";
    case HookPoint::CreateNewLine: return "CreateNewLine";
    case HookPoint::CreateNewFill: return "CreateNewFill";
    case HookPoint::FinishLine: return "FinishLine";
    case HookPoint::FinishDrawable: return "FinishDrawable";
    case HookPoint::ExecuteClear: return "ExecuteClear";
    case HookPoint::UndoAdd: return "UndoAdd";
    case HookPoint::DrawUndo: return "DrawUndo";
    case HookPoint::DrawRedo: return "DrawRedo";
    case HookPoint::ScrollBrushUpdate: return "ScrollBrushUpdate";
    case HookPoint::PaletteUpdate: return "PaletteUpdate";
    case HookPoint::ActivateTool: return "ActivateTool";
    case HookPoint::ComicActivateTool: return "ComicActivateTool";
    case HookPoint::FinishShape: return "FinishShape";
    case HookPoint::ShapeUpdate: return "ShapeUpdate";
    case HookPoint::LineIntersectsItself: return "LineIntersectsItself";
    case HookPoint::ScissorPointerEnter: return "ScissorPointerEnter";
    case HookPoint::EraseDrawable: return "EraseDrawable";
    case HookPoint::LoadBlockedLines: return "LoadBlockedLines";
    case HookPoint::GetPrimaryDown: return "GetPrimaryDown";
    case HookPoint::GetAnyPressure: return "GetAnyPressure";
    case HookPoint::GamePaused: return "GamePaused";
    case HookPoint::DrawSurfaceHit: return "DrawSurfaceHit";
    case HookPoint::ChainCanDraw: return "ChainCanDraw";
    case HookPoint::DrawCanDraw: return "DrawCanDraw";
    case HookPoint::SyncCanDraw: return "SyncCanDraw";
    case HookPoint::BuildSyncDrawing: return "BuildSyncDrawing";
    case HookPoint::BuildComicDrawing: return "BuildComicDrawing";
    case HookPoint::BeginComicSubmission: return "BeginComicSubmission";
    case HookPoint::ReceiveSyncLine: return "ReceiveSyncLine";
    case HookPoint::LayerPreventDraw: return "LayerPreventDraw";
    case HookPoint::GetOwnedDrawables: return "GetOwnedDrawables";
    case HookPoint::GetLayerOwnedDrawables:
        return "GetLayerOwnedDrawables";
    case HookPoint::BuildDrawing: return "BuildDrawing";
    case HookPoint::SubmitChainDrawing:
        return "SubmitChainDrawing";
    case HookPoint::DrawWorldCoords:
        return "DrawWorldCoords";
    case HookPoint::LobbyPlayerNameSet:
        return "LobbyPlayerNameSet";
    case HookPoint::PlayerListNameSet:
        return "PlayerListNameSet";
    case HookPoint::PlayerAvatarHeadInit:
        return "PlayerAvatarHeadInit";
    case HookPoint::LobbyChatAddText:
        return "LobbyChatAddText";
    case HookPoint::DrawUpdate: return "DrawUpdate";
    case HookPoint::FillSelectedColor: return "FillSelectedColor";
    case HookPoint::SendDrawingMessage: return "SendDrawingMessage";
    case HookPoint::BuildLobbyDrawing: return "BuildLobbyDrawing";
    case HookPoint::SaveSketchbook: return "SaveSketchbook";
    case HookPoint::EndingAccolades: return "EndingAccolades";
    case HookPoint::BeginVirtualSubmission: return "BeginVirtualSubmission";
    case HookPoint::SketchSave: return "SketchSave";
    case HookPoint::SketchDuplicate: return "SketchDuplicate";
    case HookPoint::SketchSaveExit: return "SketchSaveExit";
    case HookPoint::SketchFileSaved: return "SketchFileSaved";
    case HookPoint::RepairDrawingLines: return "RepairDrawingLines";
    case HookPoint::FillPointerEnter: return "FillPointerEnter";
    case HookPoint::AppQuit: return "AppQuit";
    }
    return "Unknown";
}

}

namespace Strokora::Game {
namespace {

const char* failureLocation(const HookFailure& failure) noexcept {
    switch (failure.location) {
    case HookFailureLocation::GameHook: return Events::hookPointName(failure.point);
    case HookFailureLocation::Registry: return "Hook 注册表";
    case HookFailureLocation::Bindings: return "Hook 绑定";
    case HookFailureLocation::Threads: return "线程处理";
    case HookFailureLocation::Transaction: return "Hook 安装事务";
    case HookFailureLocation::Present: return "IDXGISwapChain::Present";
    case HookFailureLocation::ResizeBuffers: return "IDXGISwapChain::ResizeBuffers";
    case HookFailureLocation::WindowClass: return "渲染探测窗口注册";
    case HookFailureLocation::CaptureWindow: return "渲染探测窗口";
    case HookFailureLocation::D3dDevice: return "D3D11 设备";
    case HookFailureLocation::DeviceCapture: return "游戏渲染设备捕获";
    case HookFailureLocation::WindowProcedure: return "游戏窗口回调";
    default: return "未知入口";
    }
}

const char* failureReason(HookFailureReason reason) noexcept {
    switch (reason) {
    case HookFailureReason::TargetMissing:
        return "未找到所需游戏函数入口，可能未适配当前游戏版本";
    case HookFailureReason::SignatureMismatch:
        return "游戏函数签名不兼容，已拒绝安装，可能未适配当前游戏版本";
    case HookFailureReason::ResolverMissing:
        return "游戏函数入口解析器不可用，无法安装核心 Hook";
    case HookFailureReason::RegistryOwned:
        return "Hook 注册表已有其他实例使用，无法重复安装";
    case HookFailureReason::InvalidBinding:
        return "Hook 绑定参数无效，已中止安装";
    case HookFailureReason::BindingConflict:
        return "Hook 绑定或目标入口重复，无法安全安装";
    case HookFailureReason::OperationAllocation:
        return "Hook 安装所需资源分配失败";
    case HookFailureReason::UnsupportedTarget:
        return "Detours 无法接驳此函数入口";
    case HookFailureReason::ThreadSnapshot:
        return "无法取得完整的游戏线程列表，已中止安装";
    case HookFailureReason::ThreadOpen:
        return "无法打开或检查游戏线程，已中止安装";
    case HookFailureReason::ThreadAccessDenied:
        return "无法取得游戏线程的操作权限，已中止安装";
    case HookFailureReason::ThreadEnlist:
        return "无法将游戏线程纳入安全安装事务，已中止安装";
    case HookFailureReason::ThreadStateChanged:
        return "游戏线程状态持续变化，无法安全安装 Hook";
    case HookFailureReason::TransactionBusy:
        return "另一个 Hook 安装事务正在进行，无法启动本次安装";
    case HookFailureReason::TransactionBegin:
        return "无法启动 Hook 安装事务";
    case HookFailureReason::TransactionCommit:
        return "Hook 安装事务提交失败，未完成安装";
    case HookFailureReason::TransactionAbort:
        return "Hook 安装事务撤回失败";
    case HookFailureReason::AccessDenied:
        return "系统拒绝了 Hook 安装所需的访问权限";
    case HookFailureReason::WindowClass:
        return "无法注册渲染探测窗口，不能定位渲染入口";
    case HookFailureReason::CaptureWindow:
        return "无法创建渲染探测窗口，不能定位渲染入口";
    case HookFailureReason::D3dDevice:
        return "无法创建 D3D11 探测设备，不能定位渲染入口";
    case HookFailureReason::DeviceCaptureTimeout:
        return "等待游戏渲染设备超时，未捕获到可用的游戏窗口和设备";
    case HookFailureReason::WindowProcedure:
        return "无法安装游戏窗口回调，输入与主线程调度不可用";
    case HookFailureReason::OriginalUnavailable:
        return "渲染 Hook 安装后原始调用入口不可用，无法安全启用";
    default:
        return "Hook 安装失败，未取得更具体原因";
    }
}

}

std::string describeHookFailure(const HookFailure& failure) {
    std::string message = failure.scope == HookFailureScope::Graphics
        ? "渲染挂载失败" : "核心加载失败";
    message += "\n";
    bool hasMissingName = false;
    if (failure.reason == HookFailureReason::TargetMissing || failure.reason == HookFailureReason::SignatureMismatch) {
        for (unsigned index = 0; index <= static_cast<unsigned>(Events::HookPoint::AppQuit); ++index) {
            if (((failure.missingTargetMask | failure.signatureMismatchMask) & (std::uint64_t{1} << index)) == 0)
                continue;
            if (hasMissingName)
                message += ' ';
            message += Events::hookPointName(static_cast<Events::HookPoint>(index));
            hasMissingName = true;
        }
    }
    if (!hasMissingName)
        message += failureLocation(failure);
    message += "\n";
    message += failure.reason == HookFailureReason::SignatureMismatch && failure.missingTargetMask != 0
        ? "部分游戏函数入口缺失，且存在签名不兼容，已拒绝安装"
        : failureReason(failure.reason);
    if (failure.rollbackFailed && failure.reason != HookFailureReason::TransactionAbort)
        message += "，随后撤回事务也失败";
    message += "\n\n请退出游戏后，将此提示反馈给开发者";
    return message;
}

}
