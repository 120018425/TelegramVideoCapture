#pragma once

#include <string>
#include <windows.h>

namespace tvc {
namespace ipc {

inline std::wstring MakeEventName(const wchar_t* kind, DWORD processId) {
    wchar_t name[160] = {};
    _snwprintf_s(
        name,
        _countof(name),
        _TRUNCATE,
        L"Local\\TelegramVideoCapture_%s_%lu",
        kind,
        processId);
    return name;
}

inline std::wstring ReadyEvent(DWORD processId) {
    return MakeEventName(L"Ready", processId);
}

inline std::wstring UnloadEvent(DWORD processId) {
    return MakeEventName(L"Unload", processId);
}

inline std::wstring UnloadedEvent(DWORD processId) {
    return MakeEventName(L"Unloaded", processId);
}

constexpr DWORD kReadyWaitMilliseconds = 10000;
constexpr DWORD kUnloadWaitMilliseconds = 15000;

} // namespace ipc
} // namespace tvc
