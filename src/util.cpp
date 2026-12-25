#include "util.h"

#include <ShlObj.h>
#include <vector>

namespace tvc {
namespace {

std::wstring DirectoryFromPath(const std::wstring& path) {
    const auto separator = path.find_last_of(L"\\/");
    return separator == std::wstring::npos ? std::wstring() : path.substr(0, separator);
}

} // namespace

std::wstring GetModuleDirectory(HMODULE module) {
    std::vector<wchar_t> buffer(MAX_PATH);
    while (true) {
        const auto length = GetModuleFileNameW(
            module,
            buffer.data(),
            static_cast<DWORD>(buffer.size()));
        if (!length) {
            return std::wstring();
        }
        if (length < buffer.size() - 1) {
            return DirectoryFromPath(std::wstring(buffer.data(), length));
        }
        buffer.resize(buffer.size() * 2);
    }
}

std::wstring GetProcessFileName() {
    std::vector<wchar_t> buffer(MAX_PATH);
    while (true) {
        const auto length = GetModuleFileNameW(
            nullptr,
            buffer.data(),
            static_cast<DWORD>(buffer.size()));
        if (!length) {
            return std::wstring();
        }
        if (length < buffer.size() - 1) {
            return std::wstring(buffer.data(), length);
        }
        buffer.resize(buffer.size() * 2);
    }
}

std::wstring GetEnvironmentString(const wchar_t* name) {
    const auto required = GetEnvironmentVariableW(name, nullptr, 0);
    if (!required) {
        return std::wstring();
    }
    std::vector<wchar_t> buffer(required);
    const auto written = GetEnvironmentVariableW(name, buffer.data(), required);
    return written ? std::wstring(buffer.data(), written) : std::wstring();
}

std::wstring GetLocalAppDataDirectory() {
    const auto path = GetEnvironmentString(L"LOCALAPPDATA");
    return path.empty() ? GetModuleDirectory(nullptr) : path;
}

std::wstring JoinPath(const std::wstring& left, const std::wstring& right) {
    if (left.empty()) {
        return right;
    }
    if (right.empty()) {
        return left;
    }
    const auto last = left.back();
    return (last == L'\\' || last == L'/') ? left + right : left + L"\\" + right;
}

bool CreateDirectories(const std::wstring& path) {
    if (path.empty()) {
        return false;
    }
    const auto result = SHCreateDirectoryExW(nullptr, path.c_str(), nullptr);
    return result == ERROR_SUCCESS
        || result == ERROR_ALREADY_EXISTS
        || result == ERROR_FILE_EXISTS;
}

std::wstring GetProcessProductVersion() {
    const auto fileName = GetProcessFileName();
    if (fileName.empty()) {
        return std::wstring();
    }

    DWORD ignored = 0;
    const auto size = GetFileVersionInfoSizeW(fileName.c_str(), &ignored);
    if (!size) {
        return std::wstring();
    }

    std::vector<unsigned char> data(size);
    if (!GetFileVersionInfoW(fileName.c_str(), 0, size, data.data())) {
        return std::wstring();
    }

    VS_FIXEDFILEINFO* info = nullptr;
    UINT infoSize = 0;
    if (!VerQueryValueW(data.data(), L"\\", reinterpret_cast<void**>(&info), &infoSize)
        || !info
        || infoSize < sizeof(*info)) {
        return std::wstring();
    }

    wchar_t version[64] = {};
    _snwprintf_s(
        version,
        _countof(version),
        _TRUNCATE,
        L"%u.%u.%u.%u",
        HIWORD(info->dwProductVersionMS),
        LOWORD(info->dwProductVersionMS),
        HIWORD(info->dwProductVersionLS),
        LOWORD(info->dwProductVersionLS));
    return version;
}

} // namespace tvc
