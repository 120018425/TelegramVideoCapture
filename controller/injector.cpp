#include "injector.h"

#include "ipc.h"
#include "localization.h"
#include "util.h"

#include <TlHelp32.h>
#include <vector>

namespace tvc {
namespace {

struct Handle {
    explicit Handle(HANDLE value = nullptr) : value(value) {
    }
    ~Handle() {
        if (value) CloseHandle(value);
    }
    operator HANDLE() const {
        return value;
    }
    HANDLE value;
};

std::wstring FileVersion(const std::wstring& path) {
    DWORD ignored = 0;
    const auto size = GetFileVersionInfoSizeW(path.c_str(), &ignored);
    if (!size) return std::wstring();
    std::vector<unsigned char> data(size);
    if (!GetFileVersionInfoW(path.c_str(), 0, size, data.data())) {
        return std::wstring();
    }
    VS_FIXEDFILEINFO* info = nullptr;
    UINT infoSize = 0;
    if (!VerQueryValueW(data.data(), L"\\", reinterpret_cast<void**>(&info), &infoSize)
        || !info || infoSize < sizeof(*info)) {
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

bool WaitForPayloadReady(DWORD processId, std::wstring& error) {
    const auto name = ipc::ReadyEvent(processId);
    const auto start = GetTickCount64();
    HANDLE ready = nullptr;
    while (!ready && GetTickCount64() - start < 3000) {
        ready = OpenEventW(SYNCHRONIZE, FALSE, name.c_str());
        if (!ready) Sleep(50);
    }
    if (!ready) {
        error = Text(StringId::PayloadEventTimeout);
        return false;
    }
    const auto result = WaitForSingleObject(ready, ipc::kReadyWaitMilliseconds);
    CloseHandle(ready);
    if (result != WAIT_OBJECT_0) {
        error = Text(StringId::PayloadReadyTimeout);
        return false;
    }
    return true;
}

} // namespace

std::wstring WindowsError(DWORD error) {
    wchar_t* text = nullptr;
    const auto length = FormatMessageW(
        FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM
            | FORMAT_MESSAGE_IGNORE_INSERTS,
        nullptr,
        error,
        MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT),
        reinterpret_cast<wchar_t*>(&text),
        0,
        nullptr);
    std::wstring result = length && text
        ? std::wstring(text, length)
        : L"Windows error " + std::to_wstring(error);
    if (text) LocalFree(text);
    return result;
}

bool FindTelegramProcess(TelegramProcess& process) {
    process = TelegramProcess();
    Handle snapshot(CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0));
    if (!snapshot.value || snapshot.value == INVALID_HANDLE_VALUE) {
        return false;
    }

    PROCESSENTRY32W entry = {};
    entry.dwSize = sizeof(entry);
    if (!Process32FirstW(snapshot, &entry)) {
        return false;
    }
    do {
        if (_wcsicmp(entry.szExeFile, L"Telegram.exe") != 0) {
            continue;
        }
        process.processId = entry.th32ProcessID;
        Handle target(OpenProcess(
            PROCESS_QUERY_LIMITED_INFORMATION,
            FALSE,
            process.processId));
        if (target.value) {
            wchar_t path[32768] = {};
            DWORD size = static_cast<DWORD>(sizeof(path) / sizeof(path[0]));
            if (QueryFullProcessImageNameW(target, 0, path, &size)) {
                process.path.assign(path, size);
                process.version = FileVersion(process.path);
            }
        }
        return true;
    } while (Process32NextW(snapshot, &entry));
    return false;
}

bool IsProcessRunning(DWORD processId) {
    if (!processId) return false;
    Handle process(OpenProcess(SYNCHRONIZE, FALSE, processId));
    return process.value
        && WaitForSingleObject(process, 0) == WAIT_TIMEOUT;
}

bool IsPayloadLoaded(DWORD processId) {
    if (!processId) return false;
    Handle snapshot(CreateToolhelp32Snapshot(
        TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32,
        processId));
    if (!snapshot.value || snapshot.value == INVALID_HANDLE_VALUE) {
        return false;
    }
    MODULEENTRY32W entry = {};
    entry.dwSize = sizeof(entry);
    if (!Module32FirstW(snapshot, &entry)) {
        return false;
    }
    do {
        if (_wcsicmp(entry.szModule, L"TelegramVideoCapture.dll") == 0) {
            return true;
        }
    } while (Module32NextW(snapshot, &entry));
    return false;
}

bool InjectPayload(
    const TelegramProcess& process,
    const std::wstring& payloadPath,
    std::wstring& error) {
    error.clear();
    if (!process.processId || !IsProcessRunning(process.processId)) {
        error = Text(StringId::TelegramNotRunning);
        return false;
    }
    if (IsPayloadLoaded(process.processId)) {
        return WaitForPayloadReady(process.processId, error);
    }
    if (GetFileAttributesW(payloadPath.c_str()) == INVALID_FILE_ATTRIBUTES) {
        error = TextFormat(StringId::PayloadMissing, payloadPath);
        return false;
    }

    Handle target(OpenProcess(
        PROCESS_CREATE_THREAD | PROCESS_QUERY_INFORMATION | PROCESS_VM_OPERATION
            | PROCESS_VM_READ | PROCESS_VM_WRITE,
        FALSE,
        process.processId));
    if (!target.value) {
        error = TextFormat(StringId::OpenProcessFailed, WindowsError(GetLastError()));
        return false;
    }

    BOOL wow64 = FALSE;
    if (!IsWow64Process(target, &wow64) || wow64) {
        error = Text(StringId::TargetNotX64);
        return false;
    }

    const auto bytes = (payloadPath.size() + 1) * sizeof(wchar_t);
    const auto remote = VirtualAllocEx(
        target,
        nullptr,
        bytes,
        MEM_COMMIT | MEM_RESERVE,
        PAGE_READWRITE);
    if (!remote) {
        error = TextFormat(StringId::VirtualAllocFailed, WindowsError(GetLastError()));
        return false;
    }

    SIZE_T written = 0;
    if (!WriteProcessMemory(
            target,
            remote,
            payloadPath.c_str(),
            bytes,
            &written)
        || written != bytes) {
        error = TextFormat(StringId::WriteMemoryFailed, WindowsError(GetLastError()));
        VirtualFreeEx(target, remote, 0, MEM_RELEASE);
        return false;
    }

    const auto loadLibrary = reinterpret_cast<LPTHREAD_START_ROUTINE>(
        GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "LoadLibraryW"));
    if (!loadLibrary) {
        error = Text(StringId::ResolveLoadLibraryFailed);
        VirtualFreeEx(target, remote, 0, MEM_RELEASE);
        return false;
    }

    Handle thread(CreateRemoteThread(
        target,
        nullptr,
        0,
        loadLibrary,
        remote,
        0,
        nullptr));
    if (!thread.value) {
        error = TextFormat(StringId::CreateRemoteThreadFailed, WindowsError(GetLastError()));
        VirtualFreeEx(target, remote, 0, MEM_RELEASE);
        return false;
    }

    const auto wait = WaitForSingleObject(thread, 15000);
    if (wait != WAIT_OBJECT_0) {
        error = Text(StringId::RemoteLoadTimeout);
        return false;
    }
    DWORD exitCode = 0;
    GetExitCodeThread(thread, &exitCode);
    VirtualFreeEx(target, remote, 0, MEM_RELEASE);
    if (!exitCode) {
        error = Text(StringId::LoadLibraryFailed);
        return false;
    }
    return WaitForPayloadReady(process.processId, error);
}

bool UnloadPayload(DWORD processId, std::wstring& error) {
    error.clear();
    if (!processId || !IsProcessRunning(processId) || !IsPayloadLoaded(processId)) {
        return true;
    }

    Handle unload(OpenEventW(
        EVENT_MODIFY_STATE | SYNCHRONIZE,
        FALSE,
        ipc::UnloadEvent(processId).c_str()));
    Handle unloaded(OpenEventW(
        SYNCHRONIZE,
        FALSE,
        ipc::UnloadedEvent(processId).c_str()));
    if (!unload.value || !unloaded.value) {
        error = Text(StringId::ControlEventsMissing);
        return false;
    }
    if (!SetEvent(unload)) {
        error = TextFormat(StringId::SetEventFailed, WindowsError(GetLastError()));
        return false;
    }
    const auto result = WaitForSingleObject(
        unloaded,
        ipc::kUnloadWaitMilliseconds);
    if (result != WAIT_OBJECT_0) {
        error = Text(StringId::UnloadAckTimeout);
        return false;
    }

    const auto start = GetTickCount64();
    while (IsPayloadLoaded(processId)) {
        if (GetTickCount64() - start > 3000) {
            error = Text(StringId::ModuleStillLoaded);
            return false;
        }
        Sleep(50);
    }
    return true;
}

} // namespace tvc
