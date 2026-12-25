#include "logger.h"

#include <windows.h>
#include <cstdarg>
#include <cstdio>
#include <mutex>
#include <vector>

namespace tvc {
namespace {

std::mutex g_mutex;
HANDLE g_file = INVALID_HANDLE_VALUE;
std::wstring g_filePath;

void WriteDebug(const std::wstring& text) {
    OutputDebugStringW(text.c_str());
}

} // namespace

bool LogInitialize(const std::wstring& filePath) {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (g_file != INVALID_HANDLE_VALUE) {
        return true;
    }

    g_file = CreateFileW(
        filePath.c_str(),
        FILE_APPEND_DATA,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr,
        OPEN_ALWAYS,
        FILE_ATTRIBUTE_NORMAL,
        nullptr);
    if (g_file == INVALID_HANDLE_VALUE) {
        return false;
    }

    g_filePath = filePath;
    SetFilePointer(g_file, 0, nullptr, FILE_END);
    return true;
}

const std::wstring& LogFilePath() {
    return g_filePath;
}

void LogDllProcessDetach(void* reserved) {
    SYSTEMTIME time = {};
    GetLocalTime(&time);
    wchar_t line[768] = {};
    _snwprintf_s(
        line,
        _countof(line),
        _TRUNCATE,
        L"[%04u-%02u-%02u %02u:%02u:%02u.%03u][%lu/%lu] "
        L"DLL: DLL_PROCESS_DETACH reserved=%p reason=%s. This is the DLL unload notification.\r\n",
        time.wYear,
        time.wMonth,
        time.wDay,
        time.wHour,
        time.wMinute,
        time.wSecond,
        time.wMilliseconds,
        GetCurrentProcessId(),
        GetCurrentThreadId(),
        reserved,
        reserved ? L"explicit unload/FreeLibrary" : L"process termination");
    OutputDebugStringW(line);

    if (g_filePath.empty()) {
        return;
    }
    const auto file = CreateFileW(
        g_filePath.c_str(),
        FILE_APPEND_DATA,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr,
        OPEN_ALWAYS,
        FILE_ATTRIBUTE_NORMAL,
        nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        return;
    }
    SetFilePointer(file, 0, nullptr, FILE_END);

    const auto required = WideCharToMultiByte(
        CP_UTF8, 0, line, -1, nullptr, 0, nullptr, nullptr);
    if (required > 1) {
        char utf8[768] = {};
        const auto written = WideCharToMultiByte(
            CP_UTF8,
            0,
            line,
            -1,
            utf8,
            static_cast<int>(sizeof(utf8)),
            nullptr,
            nullptr);
        if (written > 1) {
            DWORD bytesWritten = 0;
            WriteFile(file, utf8, written - 1, &bytesWritten, nullptr);
            FlushFileBuffers(file);
        }
    }
    CloseHandle(file);
}

void Log(const wchar_t* format, ...) {
    wchar_t message[4096] = {};
    va_list args;
    va_start(args, format);
    _vsnwprintf_s(message, _countof(message), _TRUNCATE, format, args);
    va_end(args);

    SYSTEMTIME time = {};
    GetLocalTime(&time);

    wchar_t line[4608] = {};
    _snwprintf_s(
        line,
        _countof(line),
        _TRUNCATE,
        L"[%04u-%02u-%02u %02u:%02u:%02u.%03u][%lu/%lu] %s\r\n",
        time.wYear,
        time.wMonth,
        time.wDay,
        time.wHour,
        time.wMinute,
        time.wSecond,
        time.wMilliseconds,
        GetCurrentProcessId(),
        GetCurrentThreadId(),
        message);

    std::lock_guard<std::mutex> lock(g_mutex);
    WriteDebug(line);
    if (g_file == INVALID_HANDLE_VALUE) {
        return;
    }

    const auto required = WideCharToMultiByte(
        CP_UTF8,
        0,
        line,
        -1,
        nullptr,
        0,
        nullptr,
        nullptr);
    if (required <= 1) {
        return;
    }

    std::vector<char> utf8(static_cast<size_t>(required));
    const auto written = WideCharToMultiByte(
        CP_UTF8,
        0,
        line,
        -1,
        utf8.data(),
        required,
        nullptr,
        nullptr);
    if (written > 1) {
        DWORD bytesWritten = 0;
        WriteFile(
            g_file,
            utf8.data(),
            static_cast<DWORD>(written - 1),
            &bytesWritten,
            nullptr);
        FlushFileBuffers(g_file);
    }
}

} // namespace tvc
