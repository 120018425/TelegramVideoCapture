#pragma once

#include <string>

namespace tvc {

struct AppSettings {
    std::wstring outputDirectory;
    unsigned idleSeconds = 120;
    bool autoComplete = true;
    bool autoInject = false;

    static AppSettings Load();
    bool Save() const;
};

std::wstring ControllerDirectory();
std::wstring SettingsFilePath();
std::wstring LogDirectory();
std::wstring SharedLogPath();

} // namespace tvc
