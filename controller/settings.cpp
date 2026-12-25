#include "settings.h"

#include "util.h"

#include <windows.h>

namespace tvc {

std::wstring ControllerDirectory() {
    return GetModuleDirectory(nullptr);
}

std::wstring SettingsFilePath() {
    return JoinPath(ControllerDirectory(), L"TelegramVideoCapture.ini");
}

std::wstring LogDirectory() {
    return JoinPath(ControllerDirectory(), L"logs");
}

std::wstring SharedLogPath() {
    return JoinPath(LogDirectory(), L"TelegramVideoCapture.log");
}

AppSettings AppSettings::Load() {
    AppSettings settings;
    const auto path = SettingsFilePath();
    settings.outputDirectory = JoinPath(ControllerDirectory(), L"capture");

    wchar_t output[32768] = {};
    const auto length = GetPrivateProfileStringW(
        L"Capture",
        L"OutputDirectory",
        settings.outputDirectory.c_str(),
        output,
        static_cast<DWORD>(sizeof(output) / sizeof(output[0])),
        path.c_str());
    if (length) {
        settings.outputDirectory.assign(output, length);
    }

    const auto idle = static_cast<int>(GetPrivateProfileIntW(
        L"Capture",
        L"IdleSeconds",
        120,
        path.c_str()));
    settings.idleSeconds = idle >= 5 ? static_cast<unsigned>(idle) : 120;
    settings.autoComplete = GetPrivateProfileIntW(
        L"Capture",
        L"AutoComplete",
        1,
        path.c_str()) != 0;
    settings.autoInject = GetPrivateProfileIntW(
        L"Application",
        L"AutoInject",
        0,
        path.c_str()) != 0;
    return settings;
}

bool AppSettings::Save() const {
    if (outputDirectory.empty()) {
        return false;
    }
    CreateDirectories(outputDirectory);
    CreateDirectories(LogDirectory());

    const auto path = SettingsFilePath();
    const auto idle = std::to_wstring(idleSeconds);
    const auto controllerPid = std::to_wstring(GetCurrentProcessId());
    return WritePrivateProfileStringW(
               L"Capture",
               L"OutputDirectory",
               outputDirectory.c_str(),
               path.c_str())
        && WritePrivateProfileStringW(
               L"Capture",
               L"IdleSeconds",
               idle.c_str(),
               path.c_str())
        && WritePrivateProfileStringW(
               L"Capture",
               L"AutoComplete",
               autoComplete ? L"1" : L"0",
               path.c_str())
        && WritePrivateProfileStringW(
               L"Capture",
               L"Enabled",
               L"1",
               path.c_str())
        && WritePrivateProfileStringW(
               L"Application",
               L"AutoInject",
               autoInject ? L"1" : L"0",
               path.c_str())
        && WritePrivateProfileStringW(
               L"Application",
               L"ControllerPid",
               controllerPid.c_str(),
               path.c_str());
}

} // namespace tvc
