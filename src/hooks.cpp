#include "hooks.h"

#include "capture.h"
#include "logger.h"

#include <MinHook.h>
#include <windows.h>

namespace tvc {
namespace {

MediaReadFunction g_originalRead = nullptr;
MediaSeekFunction g_originalSeek = nullptr;
void* g_readTarget = nullptr;
void* g_seekTarget = nullptr;
bool g_installed = false;
bool g_unloading = false;
SRWLOCK g_hookLock = SRWLOCK_INIT;

int ReadDetour(void* opaque, std::uint8_t* buffer, int bufferSize) {
    AcquireSRWLockShared(&g_hookLock);
    const auto original = g_originalRead;
    if (!original) {
        ReleaseSRWLockShared(&g_hookLock);
        return -1;
    }
    const auto result = g_unloading
        ? original(opaque, buffer, bufferSize)
        : CaptureRead(opaque, buffer, bufferSize, original, g_originalSeek);
    ReleaseSRWLockShared(&g_hookLock);
    return result;
}

std::int64_t SeekDetour(void* opaque, std::int64_t offset, int whence) {
    AcquireSRWLockShared(&g_hookLock);
    const auto original = g_originalSeek;
    if (!original) {
        ReleaseSRWLockShared(&g_hookLock);
        return -1;
    }
    const auto result = g_unloading
        ? original(opaque, offset, whence)
        : CaptureSeek(opaque, offset, whence, original);
    ReleaseSRWLockShared(&g_hookLock);
    return result;
}

bool CheckStatus(MH_STATUS status, const wchar_t* operation) {
    if (status == MH_OK) {
        return true;
    }
    Log(
        L"Hooks: %s failed: %hs (%d).",
        operation,
        MH_StatusToString(status),
        static_cast<int>(status));
    return false;
}

} // namespace

bool InstallMediaHooks(void* readTarget, void* seekTarget) {
    if (g_installed) {
        return true;
    }
    if (!readTarget || !seekTarget) {
        Log(L"Hooks: null target address.");
        return false;
    }

    g_readTarget = readTarget;
    g_seekTarget = seekTarget;
    g_unloading = false;
    if (!CheckStatus(MH_Initialize(), L"MH_Initialize")) {
        return false;
    }
    if (!CheckStatus(
            MH_CreateHook(
                readTarget,
                reinterpret_cast<void*>(&ReadDetour),
                reinterpret_cast<void**>(&g_originalRead)),
            L"MH_CreateHook(Read)")
        || !CheckStatus(
            MH_CreateHook(
                seekTarget,
                reinterpret_cast<void*>(&SeekDetour),
                reinterpret_cast<void**>(&g_originalSeek)),
            L"MH_CreateHook(Seek)")) {
        MH_Uninitialize();
        return false;
    }
    if (!CheckStatus(MH_QueueEnableHook(readTarget), L"MH_QueueEnableHook(Read)")
        || !CheckStatus(MH_QueueEnableHook(seekTarget), L"MH_QueueEnableHook(Seek)")) {
        MH_Uninitialize();
        return false;
    }
    if (!CheckStatus(MH_ApplyQueued(), L"MH_ApplyQueued(enable)")) {
        MH_Uninitialize();
        return false;
    }

    g_installed = true;
    Log(L"Hooks: Read=%p Seek=%p installed.", readTarget, seekTarget);
    return true;
}

void RemoveMediaHooks() {
    if (!g_installed) {
        return;
    }

    Log(L"Hooks: unloading requested; waiting for active detours.");
    AcquireSRWLockExclusive(&g_hookLock);
    g_unloading = true;
    CheckStatus(MH_QueueDisableHook(g_readTarget), L"MH_QueueDisableHook(Read)");
    CheckStatus(MH_QueueDisableHook(g_seekTarget), L"MH_QueueDisableHook(Seek)");
    CheckStatus(MH_ApplyQueued(), L"MH_ApplyQueued(disable)");
    MH_Uninitialize();
    g_originalRead = nullptr;
    g_originalSeek = nullptr;
    g_readTarget = nullptr;
    g_seekTarget = nullptr;
    g_installed = false;
    ReleaseSRWLockExclusive(&g_hookLock);
    Log(L"Hooks: removed.");
}

} // namespace tvc
