#pragma once

#include <windows.h>

#include <cstdio>
#include <string>

namespace Strokora::Platform::Windows {

inline std::string formatDllCreationTime(FILETIME creationTime) {
    if (creationTime.dwLowDateTime == 0 && creationTime.dwHighDateTime == 0)
        return {};

    SYSTEMTIME utc{}, local{};
    TIME_ZONE_INFORMATION beijing{};
    beijing.Bias = -8 * 60;
    if (!FileTimeToSystemTime(&creationTime, &utc) ||
        !SystemTimeToTzSpecificLocalTime(&beijing, &utc, &local) ||
        local.wYear > 9999) {
        return {};
    }
    char timestamp[32]{};
    std::snprintf(timestamp, sizeof(timestamp), "%04u/%02u/%02u %02u:%02u",
        static_cast<unsigned int>(local.wYear), static_cast<unsigned int>(local.wMonth),
        static_cast<unsigned int>(local.wDay), static_cast<unsigned int>(local.wHour),
        static_cast<unsigned int>(local.wMinute));
    return timestamp;
}

inline std::string runtimeDllCreationTime(HMODULE module) {
    if (!module)
        return {};
    std::wstring path(32768, L'\0');
    const DWORD length = GetModuleFileNameW(module, path.data(), static_cast<DWORD>(path.size()));
    if (length == 0 || length >= path.size())
        return {};
    WIN32_FILE_ATTRIBUTE_DATA attributes{};
    if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &attributes))
        return {};
    return formatDllCreationTime(attributes.ftCreationTime);
}

}
