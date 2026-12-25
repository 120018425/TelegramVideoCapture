#include "control.h"

#include "capture.h"
#include "hooks.h"
#include "ipc.h"
#include "logger.h"
#include "util.h"

namespace tvc {
namespace {

struct ControlContext {
    HMODULE module = nullptr;
    HANDLE ready = nullptr;
    HANDLE unload = nullptr;
    HANDLE unloaded = nullptr;
    HANDLE controller = nullptr;
};

DWORD WINAPI ControlThread(void* parameter) {
    const auto context = static_cast<ControlContext*>(parameter);
    const auto processId = GetCurrentProcessId();
    Log(L"Control: payload control thread started, waiting for unload or controller exit.");
    SetEvent(context->ready);

    HANDLE events[] = { context->unload, context->controller };
    DWORD result = WAIT_FAILED;
    if (context->controller) {
        result = WaitForMultipleObjects(2, events, FALSE, INFINITE);
    } else {
        result = WaitForSingleObject(context->unload, INFINITE);
    }

    const auto controllerExited = context->controller
        && result == WAIT_OBJECT_0 + 1;
    Log(
        L"Control: shutdown triggered, reason=%s.",
        controllerExited ? L"controller process exited" : L"explicit unload request");

    RemoveMediaHooks();
    CaptureShutdown();
    Log(L"Control: capture and hooks stopped, unloading payload.");

    SetEvent(context->unloaded);
    CloseHandle(context->ready);
    CloseHandle(context->unload);
    CloseHandle(context->unloaded);
    if (context->controller) {
        CloseHandle(context->controller);
    }
    const auto module = context->module;
    delete context;
    FreeLibraryAndExitThread(module, 0);
}

} // namespace

bool StartPayloadControl(HMODULE module) {
    const auto processId = GetCurrentProcessId();
    const auto context = new ControlContext;
    context->module = module;
    context->ready = CreateEventW(
        nullptr, TRUE, FALSE, ipc::ReadyEvent(processId).c_str());
    context->unload = CreateEventW(
        nullptr, TRUE, FALSE, ipc::UnloadEvent(processId).c_str());
    context->unloaded = CreateEventW(
        nullptr, TRUE, FALSE, ipc::UnloadedEvent(processId).c_str());
    if (!context->ready || !context->unload || !context->unloaded) {
        Log(L"Control: cannot create named events, error=%lu.", GetLastError());
        if (context->ready) CloseHandle(context->ready);
        if (context->unload) CloseHandle(context->unload);
        if (context->unloaded) CloseHandle(context->unloaded);
        delete context;
        return false;
    }

    const auto configPath = JoinPath(
        GetModuleDirectory(module),
        L"TelegramVideoCapture.ini");
    const auto controllerPid = GetPrivateProfileIntW(
        L"Application",
        L"ControllerPid",
        0,
        configPath.c_str());
    if (controllerPid > 0) {
        context->controller = OpenProcess(
            SYNCHRONIZE,
            FALSE,
            static_cast<DWORD>(controllerPid));
        Log(
            L"Control: controller pid=%lu handle=%p.",
            controllerPid,
            context->controller);
    }

    const auto thread = CreateThread(
        nullptr,
        0,
        ControlThread,
        context,
        0,
        nullptr);
    if (!thread) {
        Log(L"Control: cannot create control thread, error=%lu.", GetLastError());
        CloseHandle(context->ready);
        CloseHandle(context->unload);
        CloseHandle(context->unloaded);
        if (context->controller) {
            CloseHandle(context->controller);
        }
        delete context;
        return false;
    }
    CloseHandle(thread);
    return true;
}

} // namespace tvc
