#pragma once

#include <string>

namespace tvc {

bool LogInitialize(const std::wstring& filePath);
void Log(const wchar_t* format, ...);
void LogDllProcessDetach(void* reserved);
const std::wstring& LogFilePath();

} // namespace tvc
