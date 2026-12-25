#include "capture.h"
#include "control.h"
#include "hooks.h"
#include "locator.h"
#include "logger.h"
#include "util.h"

#include <windows.h>
#include <string>

namespace {

HMODULE g_module = nullptr;

DWORD FinishInitialization(DWORD code) {
    if (code == 0) {
        tvc::Log(
            L"DLL: initialization thread exiting code=0. "
            L"The payload remains loaded and is managed by the controller.");
        return 0;
    }

    tvc::RemoveMediaHooks();
    tvc::CaptureShutdown();
    tvc::Log(
        L"DLL: initialization failed code=%lu; the payload will unload itself.",
        code);
    FreeLibraryAndExitThread(g_module, code);
}

std::wstring ReadOutputDirectory(
    const std::wstring& configPath,
    const std::wstring& defaultPath) {
    wchar_t buffer[32768] = {};
    const auto length = GetPrivateProfileStringW(
        L"Capture",
        L"OutputDirectory",
        defaultPath.c_str(),
        buffer,
        static_cast<DWORD>(sizeof(buffer) / sizeof(buffer[0])),
        configPath.c_str());
    return length ? std::wstring(buffer, length) : defaultPath;
}

DWORD WINAPI InitializeThread(void*) {
    const auto root = tvc::GetModuleDirectory(g_module);
    const auto logs = tvc::JoinPath(root, L"logs");
    if (!tvc::CreateDirectories(logs)) {
        FreeLibraryAndExitThread(g_module, 1);
    }

    const auto logPath = tvc::JoinPath(logs, L"TelegramVideoCapture.log");
    tvc::LogInitialize(logPath);
    tvc::Log(
        L"DLL: initialization started, version=%s process=%s module=%p thread=%lu.",
        tvc::GetProcessProductVersion().c_str(),
        tvc::GetProcessFileName().c_str(),
        g_module,
        GetCurrentThreadId());

    const auto configPath = tvc::JoinPath(root, L"TelegramVideoCapture.ini");
    if (!GetPrivateProfileIntW(L"Capture", L"Enabled", 1, configPath.c_str())) {
        tvc::Log(L"DLL: disabled by configuration: %s.", configPath.c_str());
        return FinishInitialization(6);
    }

    tvc::MediaTargets targets;
    std::wstring error;
    if (!tvc::LocateMediaTargets(targets, error)) {
        tvc::Log(L"Locator: %s", error.c_str());
        tvc::Log(L"DLL: no hooks were installed.");
        return FinishInitialization(2);
    }
    tvc::Log(
        L"Locator: Telegram 7.5.4 signatures matched, base=%p Read=%p Seek=%p.",
        reinterpret_cast<void*>(targets.moduleBase),
        targets.read,
        targets.seek);

    const auto defaultOutput = tvc::JoinPath(root, L"capture");
    const auto output = ReadOutputDirectory(configPath, defaultOutput);
    const auto configuredIdle = GetPrivateProfileIntW(
        L"Capture",
        L"IdleSeconds",
        120,
        configPath.c_str());
    const auto idleSeconds = configuredIdle > 0
        ? static_cast<unsigned>(configuredIdle)
        : 120u;
    const auto autoComplete = GetPrivateProfileIntW(
        L"Capture",
        L"AutoComplete",
        1,
        configPath.c_str()) != 0;
    if (!tvc::CaptureInitialize(output, idleSeconds, autoComplete)) {
        tvc::Log(L"DLL: capture initialization failed.");
        return FinishInitialization(3);
    }
    if (!tvc::InstallMediaHooks(targets.read, targets.seek)) {
        tvc::Log(L"DLL: hook installation failed.");
        return FinishInitialization(4);
    }
    if (!tvc::StartPayloadControl(g_module)) {
        tvc::Log(L"DLL: cannot start payload control thread.");
        return FinishInitialization(5);
    }

    tvc::Log(L"DLL: READY. Play a video to capture it.");
    tvc::Log(L"DLL: output=%s", output.c_str());
    tvc::Log(L"DLL: log=%s", logPath.c_str());
    return FinishInitialization(0);
}

} // namespace

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, void* reserved) {
    if (reason == DLL_PROCESS_ATTACH) {
        g_module = module;
        DisableThreadLibraryCalls(module);
        const auto thread = CreateThread(
            nullptr,
            0,
            InitializeThread,
            nullptr,
            0,
            nullptr);
        if (thread) {
            CloseHandle(thread);
        } else {
            OutputDebugStringW(
                L"TelegramVideoCapture: CreateThread for initialization failed.\n");
            return FALSE;
        }
    } else if (reason == DLL_PROCESS_DETACH) {
        tvc::LogDllProcessDetach(reserved);
    }
    return TRUE;
}
