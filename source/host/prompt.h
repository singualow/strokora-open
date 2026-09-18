#pragma once

#include "resources/resources.h"

#include <windows.h>

namespace Strokora::Platform::Windows {

class PromptWindowIcons final {
public:
    explicit PromptWindowIcons(const wchar_t* caption) noexcept
        : _caption(caption), _previous(_current) {
        HMODULE module = nullptr;
        if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                reinterpret_cast<LPCWSTR>(&onWindowEvent), &module)) {
            _small = loadIcon(module, SM_CXSMICON, SM_CYSMICON);
            _large = loadIcon(module, SM_CXICON, SM_CYICON);
        }
        _current = this;
        if (_small || _large) {
            _hook = SetWindowsHookExW(
                WH_CBT, &onWindowEvent, nullptr, GetCurrentThreadId());
        }
    }

    ~PromptWindowIcons() noexcept {
        if (_hook)
            UnhookWindowsHookEx(_hook);
        _current = _previous;
        if (_small)
            DestroyIcon(_small);
        if (_large)
            DestroyIcon(_large);
    }

    PromptWindowIcons(const PromptWindowIcons&) = delete;
    PromptWindowIcons& operator=(const PromptWindowIcons&) = delete;

private:
    static HICON loadIcon(HMODULE module, int width, int height) noexcept {
        return static_cast<HICON>(LoadImageW(module,
            MAKEINTRESOURCEW(STROKORA_RESOURCE_LAUNCHER_ICON), IMAGE_ICON,
            GetSystemMetrics(width), GetSystemMetrics(height), 0));
    }

    static LRESULT CALLBACK onWindowEvent(
            int code, WPARAM wordParameter, LPARAM longParameter) noexcept {
        auto* icons = _current;
        if (code == HCBT_ACTIVATE && icons && !icons->_applied) {
            const HWND window = reinterpret_cast<HWND>(wordParameter);
            wchar_t className[32]{};
            wchar_t caption[64]{};
            if (GetClassNameW(window, className, ARRAYSIZE(className)) > 0 &&
                lstrcmpW(className, L"#32770") == 0 &&
                GetWindowTextW(window, caption, ARRAYSIZE(caption)) > 0 &&
                lstrcmpW(caption, icons->_caption) == 0) {
                icons->_applied = true;
                SendMessageW(window, WM_SETICON, ICON_SMALL,
                    reinterpret_cast<LPARAM>(icons->_small
                        ? icons->_small : icons->_large));
                SendMessageW(window, WM_SETICON, ICON_BIG,
                    reinterpret_cast<LPARAM>(icons->_large
                        ? icons->_large : icons->_small));
            }
        }
        return CallNextHookEx(icons ? icons->_hook : nullptr,
            code, wordParameter, longParameter);
    }

    inline static thread_local PromptWindowIcons* _current = nullptr;
    const wchar_t* _caption;
    PromptWindowIcons* _previous;
    HHOOK _hook = nullptr;
    HICON _small = nullptr;
    HICON _large = nullptr;
    bool _applied = false;
};

inline int showErrorPrompt(const wchar_t* message, const wchar_t* caption) {
    const PromptWindowIcons icons(caption);
    return MessageBoxW(nullptr, message, caption,
        MB_OK | MB_ICONERROR | MB_SETFOREGROUND);
}

}
