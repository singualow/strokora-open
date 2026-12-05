#pragma once

#include <string>
#include <string_view>

namespace Strokora::Platform::Windows {

bool showPluginPrompt(std::wstring_view message) noexcept;
std::wstring pluginHookFailureMessage(std::wstring_view summary);

}
