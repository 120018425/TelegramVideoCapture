#include "localization.h"

#include "settings.h"
#include "util.h"

#include <windows.h>
#include <map>
#include <sstream>
#include <vector>

namespace tvc {
namespace {

struct Entry {
    StringId id;
    const wchar_t* key;
    const wchar_t* fallback;
};

const Entry kEntries[] = {
    { StringId::AppTitle, L"APP_TITLE", L"Telegram Video Capture" },
    { StringId::RunStatus, L"RUN_STATUS", L"Runtime Status" },
    { StringId::CaptureSettings, L"CAPTURE_SETTINGS", L"Capture Settings" },
    { StringId::TelegramLabel, L"TELEGRAM_LABEL", L"Telegram:" },
    { StringId::PayloadLabel, L"PAYLOAD_LABEL", L"DLL Status:" },
    { StringId::PayloadNotInjected, L"PAYLOAD_NOT_INJECTED", L"Not injected" },
    { StringId::PayloadLoaded, L"PAYLOAD_LOADED", L"DLL module detected" },
    { StringId::Detecting, L"DETECTING", L"Detecting..." },
    { StringId::TelegramNotFound, L"TELEGRAM_NOT_FOUND", L"Telegram.exe was not detected" },
    { StringId::InjectButton, L"INJECT_BUTTON", L"Initialize / Inject DLL" },
    { StringId::UnloadButton, L"UNLOAD_BUTTON", L"Unload DLL" },
    { StringId::OutputLabel, L"OUTPUT_LABEL", L"Video directory:" },
    { StringId::IdleLabel, L"IDLE_LABEL", L"Idle timeout:" },
    { StringId::Seconds, L"SECONDS", L"sec" },
    { StringId::AutoComplete, L"AUTO_COMPLETE", L"Complete video at EOF" },
    { StringId::AutoInject, L"AUTO_INJECT", L"Inject automatically when Telegram is detected" },
    { StringId::OpenCapture, L"OPEN_CAPTURE", L"Open video directory" },
    { StringId::OpenLog, L"OPEN_LOG", L"Open log file" },
    { StringId::SaveSettings, L"SAVE_SETTINGS", L"Save settings" },
    { StringId::LogGroup, L"LOG_GROUP", L"Runtime Log" },
    { StringId::Browse, L"BROWSE", L"Browse..." },
    { StringId::ReadyStatusHint, L"READY_STATUS_HINT", L"Settings are read on the next injection. The DLL is unloaded automatically when this application exits." },
    { StringId::StatusInjecting, L"STATUS_INJECTING", L"Injecting the DLL and waiting for the ready event..." },
    { StringId::StatusUnloading, L"STATUS_UNLOADING", L"Stopping hooks, flushing queued data and unloading the DLL..." },
    { StringId::StatusClosePending, L"STATUS_CLOSE_PENDING", L"The application will unload the DLL and exit when the current operation finishes." },
    { StringId::SettingsSaved, L"SETTINGS_SAVED", L"Settings saved. They will take effect on the next injection." },
    { StringId::ConfigError, L"CONFIG_ERROR", L"Configuration error" },
    { StringId::OutputEmpty, L"OUTPUT_EMPTY", L"The video output directory cannot be empty." },
    { StringId::IdleInvalid, L"IDLE_INVALID", L"Idle timeout must be between 5 and 86400 seconds." },
    { StringId::SaveFailed, L"SAVE_FAILED", L"Failed to save settings. Check the directory permissions." },
    { StringId::OperationFailed, L"OPERATION_FAILED", L"Operation failed" },
    { StringId::TelegramNotRunning, L"TELEGRAM_NOT_RUNNING", L"Telegram is not running." },
    { StringId::PayloadMissing, L"PAYLOAD_MISSING", L"The payload DLL does not exist: {0}" },
    { StringId::OpenProcessFailed, L"OPEN_PROCESS_FAILED", L"OpenProcess failed: {0}" },
    { StringId::TargetNotX64, L"TARGET_NOT_X64", L"The target is not a native x64 process." },
    { StringId::VirtualAllocFailed, L"VIRTUAL_ALLOC_FAILED", L"VirtualAllocEx failed: {0}" },
    { StringId::WriteMemoryFailed, L"WRITE_MEMORY_FAILED", L"WriteProcessMemory failed: {0}" },
    { StringId::ResolveLoadLibraryFailed, L"RESOLVE_LOAD_LIBRARY_FAILED", L"Cannot resolve LoadLibraryW." },
    { StringId::CreateRemoteThreadFailed, L"CREATE_REMOTE_THREAD_FAILED", L"CreateRemoteThread failed: {0}" },
    { StringId::RemoteLoadTimeout, L"REMOTE_LOAD_TIMEOUT", L"The remote LoadLibraryW call did not finish in time." },
    { StringId::LoadLibraryFailed, L"LOAD_LIBRARY_FAILED", L"LoadLibraryW returned failure. Check the architecture and payload log." },
    { StringId::PayloadReadyTimeout, L"PAYLOAD_READY_TIMEOUT", L"The payload did not become ready within 10 seconds. Check the log file." },
    { StringId::PayloadEventTimeout, L"PAYLOAD_EVENT_TIMEOUT", L"The payload did not create its ready event. Check the log file." },
    { StringId::ControlEventsMissing, L"CONTROL_EVENTS_MISSING", L"Cannot open the payload control events. The DLL may be an older build." },
    { StringId::SetEventFailed, L"SET_EVENT_FAILED", L"SetEvent(unload) failed: {0}" },
    { StringId::UnloadAckTimeout, L"UNLOAD_ACK_TIMEOUT", L"The payload did not acknowledge unloading within 15 seconds." },
    { StringId::ModuleStillLoaded, L"MODULE_STILL_LOADED", L"The payload acknowledged cleanup but is still present in the module list." },
    { StringId::LogPlaceholder, L"LOG_PLACEHOLDER", L"No log yet. Start Telegram and click Initialize / Inject DLL." },
    { StringId::LanguageLabel, L"LANGUAGE_LABEL", L"Language:" },
    { StringId::ProcessRunningFormat, L"PROCESS_RUNNING_FORMAT", L"Running  PID={0}  Version={1}" },
    { StringId::VersionUnknown, L"VERSION_UNKNOWN", L"Unknown" },
};

SRWLOCK g_lock = SRWLOCK_INIT;
std::map<StringId, std::wstring> g_values;
std::wstring g_currentCode = L"en-US";

const Entry& FindEntry(StringId id) {
    for (const auto& entry : kEntries) {
        if (entry.id == id) {
            return entry;
        }
    }
    return kEntries[0];
}

bool ValidCode(const std::wstring& code) {
    if (code.empty() || code.size() > 32) {
        return false;
    }
    for (const auto value : code) {
        if ((value >= L'A' && value <= L'Z')
            || (value >= L'a' && value <= L'z')
            || (value >= L'0' && value <= L'9')
            || value == L'-' || value == L'_') {
            continue;
        }
        return false;
    }
    return true;
}

std::wstring ReadUtf8File(const std::wstring& path) {
    const auto file = CreateFileW(
        path.c_str(),
        GENERIC_READ,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr,
        OPEN_EXISTING,
        FILE_ATTRIBUTE_NORMAL,
        nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        return std::wstring();
    }
    LARGE_INTEGER size = {};
    GetFileSizeEx(file, &size);
    if (size.QuadPart <= 0 || size.QuadPart > 1024 * 1024) {
        CloseHandle(file);
        return std::wstring();
    }
    std::vector<char> bytes(static_cast<size_t>(size.QuadPart));
    DWORD read = 0;
    const auto ok = ReadFile(file, bytes.data(), size.LowPart, &read, nullptr);
    CloseHandle(file);
    if (!ok || read != size.LowPart) {
        return std::wstring();
    }

    const char* data = bytes.data();
    if (read >= 3
        && static_cast<unsigned char>(data[0]) == 0xEF
        && static_cast<unsigned char>(data[1]) == 0xBB
        && static_cast<unsigned char>(data[2]) == 0xBF) {
        data += 3;
        read -= 3;
    }
    const auto required = MultiByteToWideChar(
        CP_UTF8,
        MB_ERR_INVALID_CHARS,
        data,
        static_cast<int>(read),
        nullptr,
        0);
    if (!required) {
        return std::wstring();
    }
    std::wstring text(static_cast<size_t>(required), L'\0');
    MultiByteToWideChar(
        CP_UTF8,
        MB_ERR_INVALID_CHARS,
        data,
        static_cast<int>(read),
        &text[0],
        required);
    return text;
}

std::wstring Trim(std::wstring value) {
    const auto first = value.find_first_not_of(L" \t\r\n");
    if (first == std::wstring::npos) {
        return std::wstring();
    }
    const auto last = value.find_last_not_of(L" \t\r\n");
    return value.substr(first, last - first + 1);
}

bool LoadLanguageFile(
    const std::wstring& code,
    std::map<StringId, std::wstring>& values,
    std::wstring* languageName) {
    const auto path = JoinPath(
        JoinPath(ControllerDirectory(), L"lang"),
        code + L".lang");
    const auto content = ReadUtf8File(path);
    if (content.empty()) {
        return false;
    }

    std::wstringstream stream(content);
    std::wstring line;
    while (std::getline(stream, line)) {
        line = Trim(line);
        if (line.empty() || line[0] == L'#' || line[0] == L';') {
            continue;
        }
        const auto separator = line.find(L'=');
        if (separator == std::wstring::npos) {
            continue;
        }
        const auto key = Trim(line.substr(0, separator));
        const auto value = Trim(line.substr(separator + 1));
        if (key == L"LANGUAGE_NAME") {
            if (languageName) {
                *languageName = value;
            }
            continue;
        }
        for (const auto& entry : kEntries) {
            if (key == entry.key) {
                values[entry.id] = value;
                break;
            }
        }
    }
    return true;
}

void ReplaceToken(
    std::wstring& text,
    const std::wstring& token,
    const std::wstring& value) {
    size_t position = 0;
    while ((position = text.find(token, position)) != std::wstring::npos) {
        text.replace(position, token.size(), value);
        position += value.size();
    }
}

} // namespace

void InitializeLocalization() {
    wchar_t configured[64] = {};
    const auto length = GetPrivateProfileStringW(
        L"Application",
        L"Language",
        L"",
        configured,
        static_cast<DWORD>(sizeof(configured) / sizeof(configured[0])),
        SettingsFilePath().c_str());
    std::wstring code = length ? std::wstring(configured, length) : std::wstring();
    if (code.empty()) {
        code = PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_CHINESE
            ? L"zh-CN"
            : L"en-US";
    }
    SetLanguage(code);
}

std::wstring Text(StringId id) {
    AcquireSRWLockShared(&g_lock);
    const auto found = g_values.find(id);
    const auto result = found != g_values.end()
        ? found->second
        : FindEntry(id).fallback;
    ReleaseSRWLockShared(&g_lock);
    return result;
}

std::wstring TextFormat(StringId id, const std::wstring& argument) {
    auto text = Text(id);
    ReplaceToken(text, L"{0}", argument);
    return text;
}

std::wstring TextFormat(
    StringId id,
    const std::wstring& first,
    const std::wstring& second) {
    auto text = TextFormat(id, first);
    ReplaceToken(text, L"{1}", second);
    return text;
}

std::vector<LanguageInfo> AvailableLanguages() {
    std::vector<LanguageInfo> languages;
    const auto pattern = JoinPath(
        JoinPath(ControllerDirectory(), L"lang"),
        L"*.lang");
    WIN32_FIND_DATAW data = {};
    const auto handle = FindFirstFileW(pattern.c_str(), &data);
    if (handle != INVALID_HANDLE_VALUE) {
        do {
            if (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
                continue;
            }
            const auto fileName = std::wstring(data.cFileName);
            const auto code = fileName.substr(0, fileName.size() - 5);
            if (!ValidCode(code)) {
                continue;
            }
            LanguageInfo info;
            info.code = code;
            info.name = code;
            std::map<StringId, std::wstring> ignored;
            LoadLanguageFile(code, ignored, &info.name);
            languages.push_back(info);
        } while (FindNextFileW(handle, &data));
        FindClose(handle);
    }
    if (languages.empty()) {
        languages.push_back({ L"en-US", L"English" });
        languages.push_back({ L"zh-CN", L"简体中文" });
    }
    return languages;
}

std::wstring CurrentLanguageCode() {
    AcquireSRWLockShared(&g_lock);
    const auto code = g_currentCode;
    ReleaseSRWLockShared(&g_lock);
    return code;
}

bool SetLanguage(const std::wstring& requestedCode) {
    auto code = ValidCode(requestedCode) ? requestedCode : L"en-US";
    std::map<StringId, std::wstring> values;
    if (!LoadLanguageFile(code, values, nullptr)) {
        code = L"en-US";
        values.clear();
        LoadLanguageFile(code, values, nullptr);
    }

    AcquireSRWLockExclusive(&g_lock);
    g_values = values;
    g_currentCode = code;
    ReleaseSRWLockExclusive(&g_lock);
    return WritePrivateProfileStringW(
        L"Application",
        L"Language",
        code.c_str(),
        SettingsFilePath().c_str()) != 0;
}

} // namespace tvc
