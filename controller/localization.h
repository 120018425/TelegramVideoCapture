#pragma once

#include <string>
#include <vector>

namespace tvc {

enum class StringId {
    AppTitle,
    RunStatus,
    CaptureSettings,
    TelegramLabel,
    PayloadLabel,
    PayloadNotInjected,
    PayloadLoaded,
    Detecting,
    TelegramNotFound,
    InjectButton,
    UnloadButton,
    OutputLabel,
    IdleLabel,
    Seconds,
    AutoComplete,
    AutoInject,
    OpenCapture,
    OpenLog,
    SaveSettings,
    LogGroup,
    Browse,
    ReadyStatusHint,
    StatusInjecting,
    StatusUnloading,
    StatusClosePending,
    SettingsSaved,
    ConfigError,
    OutputEmpty,
    IdleInvalid,
    SaveFailed,
    OperationFailed,
    TelegramNotRunning,
    PayloadMissing,
    OpenProcessFailed,
    TargetNotX64,
    VirtualAllocFailed,
    WriteMemoryFailed,
    ResolveLoadLibraryFailed,
    CreateRemoteThreadFailed,
    RemoteLoadTimeout,
    LoadLibraryFailed,
    PayloadReadyTimeout,
    PayloadEventTimeout,
    ControlEventsMissing,
    SetEventFailed,
    UnloadAckTimeout,
    ModuleStillLoaded,
    LogPlaceholder,
    LanguageLabel,
    ProcessRunningFormat,
    VersionUnknown,
};

struct LanguageInfo {
    std::wstring code;
    std::wstring name;
};

void InitializeLocalization();
std::wstring Text(StringId id);
std::wstring TextFormat(StringId id, const std::wstring& argument);
std::wstring TextFormat(
    StringId id,
    const std::wstring& first,
    const std::wstring& second);
std::vector<LanguageInfo> AvailableLanguages();
std::wstring CurrentLanguageCode();
bool SetLanguage(const std::wstring& code);

} // namespace tvc
