#include "host/failure.h"

#include "host/prompt.h"

namespace Strokora::Platform::Windows {

bool showPluginPrompt(std::wstring_view message) noexcept {
    try {
        const std::wstring text(message);
        return showErrorPrompt(text.c_str(), L"插件提示") != 0;
    } catch (...) {
        return false;
    }
}


std::wstring pluginHookFailureMessage(std::wstring_view summary) {
    const auto titleEnd = summary.find(L'\n');
    if (titleEnd == std::wstring_view::npos)
        return std::wstring(summary);
    std::wstring message(summary.substr(0, titleEnd));
    message += L"，请退出游戏后反馈此提示。";
    const auto entryEnd = summary.find(L'\n', titleEnd + 1);
    message += L"\n\n";
    if (entryEnd == std::wstring_view::npos) {
        message += summary.substr(titleEnd + 1);
        return message;
    }
    message += summary.substr(titleEnd + 1, entryEnd - titleEnd - 1);
    const auto footer = summary.find(L"\n\n", entryEnd + 1);
    std::wstring reason(summary.substr(entryEnd + 1,
        footer == std::wstring_view::npos ? footer : footer - entryEnd - 1));
    if (!reason.empty()) {
        message += L"\n\n";
        message += reason;
        if (reason.back() != L'。')
            message += L'。';
    }
    return message;
}

}
