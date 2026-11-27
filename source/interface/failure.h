#pragma once

#include <string>
#include <string_view>

namespace Strokora::Ui {

struct StartupFailureText {
    std::string title;
    std::string detail;
};

inline StartupFailureText startupFailureText(std::string_view status) {
    const auto newline = status.find('\n');
    if (newline != std::string_view::npos && newline != 0)
        return {std::string(status.substr(0, newline)), std::string(status.substr(newline + 1))};

    StartupFailureText text;
    constexpr std::string_view ConRegistration = "插件注册失败：";
    constexpr std::string_view ConInitialization = "插件初始化失败：";
    if (status.substr(0, ConRegistration.size()) == ConRegistration) {
        text.title = "模块注册失败";
        status.remove_prefix(ConRegistration.size());
    } else if (status.substr(0, ConInitialization.size()) == ConInitialization) {
        text.title = "模块初始化失败";
        status.remove_prefix(ConInitialization.size());
    } else if (status.find("Mono") != std::string_view::npos) {
        text.title = "运行环境连接失败";
    } else {
        text.title = "运行环境初始化失败";
    }
    text.detail = status.empty() ? "未取得更具体原因" : std::string(status);
    text.detail += "\n\n请退出游戏后，将此提示反馈给开发者";
    return text;
}

}
