#pragma once

#include <string>
#include <windows.h>

namespace tvc {

std::wstring GetModuleDirectory(HMODULE module);
std::wstring GetProcessFileName();
std::wstring GetLocalAppDataDirectory();
std::wstring JoinPath(const std::wstring& left, const std::wstring& right);
bool CreateDirectories(const std::wstring& path);
std::wstring GetProcessProductVersion();
std::wstring GetEnvironmentString(const wchar_t* name);

} // namespace tvc
