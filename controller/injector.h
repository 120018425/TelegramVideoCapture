#pragma once

#include <string>
#include <windows.h>

namespace tvc {

struct TelegramProcess {
    DWORD processId = 0;
    std::wstring path;
    std::wstring version;
};

bool FindTelegramProcess(TelegramProcess& process);
bool IsProcessRunning(DWORD processId);
bool IsPayloadLoaded(DWORD processId);
bool InjectPayload(
    const TelegramProcess& process,
    const std::wstring& payloadPath,
    std::wstring& error);
bool UnloadPayload(DWORD processId, std::wstring& error);
std::wstring WindowsError(DWORD error);

} // namespace tvc
