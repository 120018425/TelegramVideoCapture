#include "injector.h"
#include "localization.h"
#include "settings.h"

#include "logger.h"
#include "util.h"

#include <CommCtrl.h>
#include <shellapi.h>
#include <ShlObj.h>
#include <windows.h>
#include <algorithm>
#include <cstdint>
#include <string>
#include <thread>
#include <vector>

namespace {

constexpr UINT_PTR kRefreshTimer = 1;
constexpr UINT kOperationDoneMessage = WM_APP + 1;

enum class Operation {
    None,
    Inject,
    Unload,
};

struct OperationResult {
    Operation operation = Operation::None;
    bool success = false;
    std::wstring error;
};

struct Controls {
    HWND titleText = nullptr;
    HWND processGroup = nullptr;
    HWND telegramLabel = nullptr;
    HWND processValue = nullptr;
    HWND payloadLabel = nullptr;
    HWND payloadValue = nullptr;
    HWND injectButton = nullptr;
    HWND unloadButton = nullptr;
    HWND settingsGroup = nullptr;
    HWND outputLabel = nullptr;
    HWND outputEdit = nullptr;
    HWND browseButton = nullptr;
    HWND idleLabel = nullptr;
    HWND idleEdit = nullptr;
    HWND idleUnit = nullptr;
    HWND autoCompleteCheck = nullptr;
    HWND autoInjectCheck = nullptr;
    HWND saveButton = nullptr;
    HWND openCaptureButton = nullptr;
    HWND openLogButton = nullptr;
    HWND logGroup = nullptr;
    HWND logEdit = nullptr;
    HWND statusText = nullptr;
    HWND languageLabel = nullptr;
    HWND languageCombo = nullptr;
};

HWND g_window = nullptr;
Controls g_controls;
tvc::AppSettings g_settings;
std::vector<tvc::LanguageInfo> g_languages;
tvc::TelegramProcess g_telegram;
bool g_telegramFound = false;
bool g_payloadLoaded = false;
bool g_busy = false;
bool g_closeAfterOperation = false;
Operation g_operation = Operation::None;
HFONT g_font = nullptr;
HFONT g_logFont = nullptr;
float g_scale = 1.0f;
unsigned long long g_logSize = 0;

int S(int value) {
    return static_cast<int>(value * g_scale);
}

HWND AddControl(
    const wchar_t* className,
    const wchar_t* text,
    DWORD style,
    int x,
    int y,
    int width,
    int height,
    HWND parent = nullptr) {
    return CreateWindowExW(
        0,
        className,
        text,
        WS_CHILD | WS_VISIBLE | style,
        S(x),
        S(y),
        S(width),
        S(height),
        parent ? parent : g_window,
        nullptr,
        GetModuleHandleW(nullptr),
        nullptr);
}

HWND AddTextControl(
    const wchar_t* className,
    tvc::StringId id,
    DWORD style,
    int x,
    int y,
    int width,
    int height) {
    return AddControl(
        className,
        tvc::Text(id).c_str(),
        style,
        x,
        y,
        width,
        height);
}

void SetFont(HWND control, HFONT font = nullptr) {
    SendMessageW(
        control,
        WM_SETFONT,
        reinterpret_cast<WPARAM>(font ? font : g_font),
        TRUE);
}

void SetText(HWND control, tvc::StringId id) {
    SetWindowTextW(control, tvc::Text(id).c_str());
}

void ApplyStaticTexts() {
    SetWindowTextW(g_window, tvc::Text(tvc::StringId::AppTitle).c_str());
    SetText(g_controls.titleText, tvc::StringId::AppTitle);
    SetText(g_controls.processGroup, tvc::StringId::RunStatus);
    SetText(g_controls.telegramLabel, tvc::StringId::TelegramLabel);
    SetText(g_controls.payloadLabel, tvc::StringId::PayloadLabel);
    SetText(g_controls.injectButton, tvc::StringId::InjectButton);
    SetText(g_controls.unloadButton, tvc::StringId::UnloadButton);
    SetText(g_controls.settingsGroup, tvc::StringId::CaptureSettings);
    SetText(g_controls.outputLabel, tvc::StringId::OutputLabel);
    SetText(g_controls.browseButton, tvc::StringId::Browse);
    SetText(g_controls.idleLabel, tvc::StringId::IdleLabel);
    SetText(g_controls.idleUnit, tvc::StringId::Seconds);
    SetText(g_controls.autoCompleteCheck, tvc::StringId::AutoComplete);
    SetText(g_controls.autoInjectCheck, tvc::StringId::AutoInject);
    SetText(g_controls.openCaptureButton, tvc::StringId::OpenCapture);
    SetText(g_controls.openLogButton, tvc::StringId::OpenLog);
    SetText(g_controls.saveButton, tvc::StringId::SaveSettings);
    SetText(g_controls.logGroup, tvc::StringId::LogGroup);
    SetText(g_controls.languageLabel, tvc::StringId::LanguageLabel);
}

std::wstring ReadControlText(HWND control) {
    const auto length = GetWindowTextLengthW(control);
    std::wstring text(static_cast<size_t>(length), L'\0');
    if (length) {
        GetWindowTextW(control, &text[0], length + 1);
    }
    return text;
}

void UpdateControls() {
    const auto running = g_telegramFound && tvc::IsProcessRunning(g_telegram.processId);
    EnableWindow(g_controls.injectButton, !g_busy && running && !g_payloadLoaded);
    EnableWindow(g_controls.unloadButton, !g_busy && running && g_payloadLoaded);
    EnableWindow(g_controls.saveButton, !g_busy);
}

void RefreshProcessStatus() {
    if (!g_busy && (!g_payloadLoaded || !tvc::IsProcessRunning(g_telegram.processId))) {
        g_telegramFound = tvc::FindTelegramProcess(g_telegram);
    }
    g_payloadLoaded = g_telegramFound && tvc::IsPayloadLoaded(g_telegram.processId);

    if (g_telegramFound) {
        const auto version = g_telegram.version.empty()
            ? tvc::Text(tvc::StringId::VersionUnknown)
            : g_telegram.version;
        const auto processText = tvc::TextFormat(
            tvc::StringId::ProcessRunningFormat,
            std::to_wstring(g_telegram.processId),
            version);
        SetWindowTextW(g_controls.processValue, processText.c_str());
        SetText(
            g_controls.payloadValue,
            g_payloadLoaded ? tvc::StringId::PayloadLoaded : tvc::StringId::PayloadNotInjected);
    } else {
        SetText(g_controls.processValue, tvc::StringId::TelegramNotFound);
        SetText(g_controls.payloadValue, tvc::StringId::PayloadNotInjected);
        g_payloadLoaded = false;
    }

    if (g_operation == Operation::Inject) {
        SetText(g_controls.statusText, tvc::StringId::StatusInjecting);
    } else if (g_operation == Operation::Unload) {
        SetText(g_controls.statusText, tvc::StringId::StatusUnloading);
    } else {
        SetText(g_controls.statusText, tvc::StringId::ReadyStatusHint);
    }
    UpdateControls();
}

void BeginOperation(Operation operation) {
    if (g_busy || operation == Operation::None) {
        return;
    }
    if (!g_settings.Save()) {
        MessageBoxW(
            g_window,
            tvc::Text(tvc::StringId::SaveFailed).c_str(),
            tvc::Text(tvc::StringId::ConfigError).c_str(),
            MB_ICONERROR);
        return;
    }

    g_busy = true;
    g_operation = operation;
    RefreshProcessStatus();
    tvc::Log(
        L"Controller: operation started: %s, pid=%lu.",
        operation == Operation::Inject ? L"inject" : L"unload",
        g_telegram.processId);

    const auto process = g_telegram;
    const auto payloadPath = tvc::JoinPath(
        tvc::ControllerDirectory(),
        L"TelegramVideoCapture.dll");
    std::thread([operation, process, payloadPath] {
        auto result = new OperationResult;
        result->operation = operation;
        if (operation == Operation::Inject) {
            result->success = tvc::InjectPayload(process, payloadPath, result->error);
        } else {
            result->success = tvc::UnloadPayload(process.processId, result->error);
        }
        if (!PostMessageW(g_window, kOperationDoneMessage, 0, reinterpret_cast<LPARAM>(result))) {
            delete result;
        }
    }).detach();
}

std::wstring ReadLogTail() {
    const auto file = CreateFileW(
        tvc::SharedLogPath().c_str(),
        GENERIC_READ,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr,
        OPEN_EXISTING,
        FILE_ATTRIBUTE_NORMAL,
        nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        return tvc::Text(tvc::StringId::LogPlaceholder);
    }

    LARGE_INTEGER size = {};
    GetFileSizeEx(file, &size);
    const auto start = (std::max)(
        0ll,
        static_cast<long long>(size.QuadPart) - 128 * 1024);
    LARGE_INTEGER offset = {};
    offset.QuadPart = start;
    SetFilePointerEx(file, offset, nullptr, FILE_BEGIN);
    const auto amount = static_cast<DWORD>(size.QuadPart - start);
    std::vector<char> utf8(static_cast<size_t>(amount) + 1, 0);
    DWORD read = 0;
    ReadFile(file, utf8.data(), amount, &read, nullptr);
    CloseHandle(file);
    if (!read) {
        return std::wstring();
    }

    const auto required = MultiByteToWideChar(
        CP_UTF8,
        0,
        utf8.data(),
        static_cast<int>(read),
        nullptr,
        0);
    std::wstring text(static_cast<size_t>(required), L'\0');
    if (required) {
        MultiByteToWideChar(
            CP_UTF8,
            0,
            utf8.data(),
            static_cast<int>(read),
            &text[0],
            required);
    }
    return text;
}

void RefreshLog() {
    const auto file = CreateFileW(
        tvc::SharedLogPath().c_str(),
        GENERIC_READ,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr,
        OPEN_EXISTING,
        FILE_ATTRIBUTE_NORMAL,
        nullptr);
    unsigned long long size = 0;
    if (file != INVALID_HANDLE_VALUE) {
        LARGE_INTEGER value = {};
        if (GetFileSizeEx(file, &value)) {
            size = static_cast<unsigned long long>(value.QuadPart);
        }
        CloseHandle(file);
    }
    if (size == g_logSize) {
        return;
    }
    g_logSize = size;
    SetWindowTextW(g_controls.logEdit, ReadLogTail().c_str());
    SendMessageW(g_controls.logEdit, EM_SETSEL, 0, -1);
    SendMessageW(g_controls.logEdit, EM_SCROLLCARET, 0, 0);
}

bool ApplySettings() {
    const auto output = ReadControlText(g_controls.outputEdit);
    if (output.empty()) {
        MessageBoxW(
            g_window,
            tvc::Text(tvc::StringId::OutputEmpty).c_str(),
            tvc::Text(tvc::StringId::ConfigError).c_str(),
            MB_ICONERROR);
        return false;
    }
    const auto idleText = ReadControlText(g_controls.idleEdit);
    const auto idle = _wtoi(idleText.c_str());
    if (idle < 5 || idle > 86400) {
        MessageBoxW(
            g_window,
            tvc::Text(tvc::StringId::IdleInvalid).c_str(),
            tvc::Text(tvc::StringId::ConfigError).c_str(),
            MB_ICONERROR);
        return false;
    }

    g_settings.outputDirectory = output;
    g_settings.idleSeconds = static_cast<unsigned>(idle);
    g_settings.autoComplete = SendMessageW(
        g_controls.autoCompleteCheck,
        BM_GETCHECK,
        0,
        0) == BST_CHECKED;
    g_settings.autoInject = SendMessageW(
        g_controls.autoInjectCheck,
        BM_GETCHECK,
        0,
        0) == BST_CHECKED;
    if (!g_settings.Save()) {
        MessageBoxW(
            g_window,
            tvc::Text(tvc::StringId::SaveFailed).c_str(),
            tvc::Text(tvc::StringId::ConfigError).c_str(),
            MB_ICONERROR);
        return false;
    }
    tvc::Log(L"Controller: settings saved.");
    SetText(g_controls.statusText, tvc::StringId::SettingsSaved);
    return true;
}

void PopulateSettings() {
    SetWindowTextW(g_controls.outputEdit, g_settings.outputDirectory.c_str());
    const auto idle = std::to_wstring(g_settings.idleSeconds);
    SetWindowTextW(g_controls.idleEdit, idle.c_str());
    SendMessageW(
        g_controls.autoCompleteCheck,
        BM_SETCHECK,
        g_settings.autoComplete ? BST_CHECKED : BST_UNCHECKED,
        0);
    SendMessageW(
        g_controls.autoInjectCheck,
        BM_SETCHECK,
        g_settings.autoInject ? BST_CHECKED : BST_UNCHECKED,
        0);
}

void OpenDirectory(const std::wstring& path) {
    tvc::CreateDirectories(path);
    ShellExecuteW(g_window, L"open", path.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

void BrowseForOutput() {
    BROWSEINFOW information = {};
    information.hwndOwner = g_window;
    const auto title = tvc::Text(tvc::StringId::Browse);
    information.lpszTitle = title.c_str();
    information.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
    const auto list = SHBrowseForFolderW(&information);
    if (!list) {
        return;
    }
    wchar_t path[MAX_PATH] = {};
    if (SHGetPathFromIDListW(list, path)) {
        SetWindowTextW(g_controls.outputEdit, path);
    }
    CoTaskMemFree(list);
}

void Layout(int width, int height) {
    const auto margin = S(20);
    const auto contentWidth = width - margin * 2;
    MoveWindow(g_controls.processGroup, margin, S(57), contentWidth, S(137), TRUE);
    MoveWindow(g_controls.settingsGroup, margin, S(205), contentWidth, S(151), TRUE);
    MoveWindow(g_controls.languageLabel, width - S(420), S(18), S(180), S(28), TRUE);
    MoveWindow(g_controls.languageCombo, width - S(230), S(16), S(180), S(300), TRUE);
    MoveWindow(g_controls.processValue, S(120), S(85), contentWidth - S(120), S(24), TRUE);
    MoveWindow(g_controls.payloadValue, S(120), S(116), contentWidth - S(120), S(24), TRUE);
    MoveWindow(g_controls.injectButton, margin, S(151), S(170), S(34), TRUE);
    MoveWindow(g_controls.unloadButton, S(202), S(151), S(170), S(34), TRUE);

    MoveWindow(g_controls.outputEdit, S(180), S(231), contentWidth - S(340), S(28), TRUE);
    MoveWindow(g_controls.browseButton, width - margin - S(130), S(231), S(130), S(28), TRUE);
    MoveWindow(g_controls.idleEdit, S(180), S(274), S(80), S(28), TRUE);
    MoveWindow(g_controls.idleUnit, S(265), S(274), S(50), S(28), TRUE);
    MoveWindow(g_controls.autoCompleteCheck, S(320), S(274), S(230), S(28), TRUE);
    MoveWindow(g_controls.autoInjectCheck, S(560), S(274), contentWidth - S(560), S(28), TRUE);
    MoveWindow(g_controls.saveButton, width - margin - S(150), S(315), S(150), S(32), TRUE);
    MoveWindow(g_controls.openCaptureButton, margin, S(315), S(160), S(32), TRUE);
    MoveWindow(g_controls.openLogButton, S(192), S(315), S(160), S(32), TRUE);

    const auto logTop = S(365);
    const auto logHeight = height - logTop - S(52);
    MoveWindow(g_controls.logGroup, margin, logTop, contentWidth, logHeight, TRUE);
    MoveWindow(
        g_controls.logEdit,
        margin + S(12),
        logTop + S(24),
        contentWidth - S(24),
        logHeight - S(38),
        TRUE);
    MoveWindow(g_controls.statusText, margin, height - S(34), contentWidth, S(24), TRUE);
}

LRESULT CALLBACK WindowProcedure(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    switch (message) {
    case WM_CREATE: {
        g_window = window;
        const auto dc = GetDC(window);
        g_scale = GetDeviceCaps(dc, LOGPIXELSX) / 96.0f;
        ReleaseDC(window, dc);
        g_font = CreateFontW(-S(16), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
            CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
        g_logFont = CreateFontW(-S(14), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
            CLEARTYPE_QUALITY, FIXED_PITCH | FF_MODERN, L"Consolas");

        g_controls.titleText = AddTextControl(L"STATIC", tvc::StringId::AppTitle, SS_LEFT, 22, 16, 600, 32);
        g_controls.processGroup = AddTextControl(L"BUTTON", tvc::StringId::RunStatus, BS_GROUPBOX, 20, 57, 940, 137);
        g_controls.telegramLabel = AddTextControl(L"STATIC", tvc::StringId::TelegramLabel, SS_LEFT, 40, 85, 85, 24);
        g_controls.processValue = AddTextControl(L"STATIC", tvc::StringId::Detecting, SS_LEFT, 120, 85, 800, 24);
        g_controls.payloadLabel = AddTextControl(L"STATIC", tvc::StringId::PayloadLabel, SS_LEFT, 40, 116, 85, 24);
        g_controls.payloadValue = AddTextControl(L"STATIC", tvc::StringId::PayloadNotInjected, SS_LEFT, 120, 116, 800, 24);
        g_controls.injectButton = AddTextControl(L"BUTTON", tvc::StringId::InjectButton, BS_PUSHBUTTON, 20, 151, 170, 34);
        g_controls.unloadButton = AddTextControl(L"BUTTON", tvc::StringId::UnloadButton, BS_PUSHBUTTON, 202, 151, 170, 34);

        g_controls.settingsGroup = AddTextControl(L"BUTTON", tvc::StringId::CaptureSettings, BS_GROUPBOX, 20, 205, 940, 151);
        g_controls.outputLabel = AddTextControl(L"STATIC", tvc::StringId::OutputLabel, SS_LEFT, 40, 231, 140, 28);
        g_controls.outputEdit = AddControl(L"EDIT", L"", WS_BORDER | ES_AUTOHSCROLL, 180, 231, 600, 28);
        g_controls.browseButton = AddTextControl(L"BUTTON", tvc::StringId::Browse, BS_PUSHBUTTON, 810, 231, 130, 28);
        g_controls.idleLabel = AddTextControl(L"STATIC", tvc::StringId::IdleLabel, SS_LEFT, 40, 274, 140, 28);
        g_controls.idleEdit = AddControl(L"EDIT", L"120", WS_BORDER | ES_NUMBER, 180, 274, 80, 28);
        g_controls.idleUnit = AddTextControl(L"STATIC", tvc::StringId::Seconds, SS_LEFT, 265, 274, 50, 28);
        g_controls.autoCompleteCheck = AddTextControl(L"BUTTON", tvc::StringId::AutoComplete, BS_AUTOCHECKBOX, 320, 274, 230, 28);
        g_controls.autoInjectCheck = AddTextControl(L"BUTTON", tvc::StringId::AutoInject, BS_AUTOCHECKBOX, 560, 274, 400, 28);
        g_controls.openCaptureButton = AddTextControl(L"BUTTON", tvc::StringId::OpenCapture, BS_PUSHBUTTON, 20, 315, 160, 32);
        g_controls.openLogButton = AddTextControl(L"BUTTON", tvc::StringId::OpenLog, BS_PUSHBUTTON, 192, 315, 160, 32);
        g_controls.saveButton = AddTextControl(L"BUTTON", tvc::StringId::SaveSettings, BS_DEFPUSHBUTTON, 790, 315, 150, 32);

        g_controls.logGroup = AddTextControl(L"BUTTON", tvc::StringId::LogGroup, BS_GROUPBOX, 20, 365, 940, 240);
        g_controls.logEdit = AddControl(
            L"EDIT",
            L"",
            WS_BORDER | WS_VSCROLL | ES_MULTILINE | ES_AUTOVSCROLL | ES_READONLY,
            32,
            389,
            916,
            200);
        g_controls.statusText = AddControl(L"STATIC", L"", SS_LEFT, 20, 630, 900, 24);
        g_controls.languageLabel = AddTextControl(L"STATIC", tvc::StringId::LanguageLabel, SS_LEFT, 700, 18, 110, 28);
        g_controls.languageCombo = AddControl(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL, 810, 16, 180, 300);
        g_languages = tvc::AvailableLanguages();
        for (size_t i = 0; i < g_languages.size(); ++i) {
            const auto index = static_cast<int>(SendMessageW(
                g_controls.languageCombo,
                CB_ADDSTRING,
                0,
                reinterpret_cast<LPARAM>(g_languages[i].name.c_str())));
            if (g_languages[i].code == tvc::CurrentLanguageCode()) {
                SendMessageW(g_controls.languageCombo, CB_SETCURSEL, index, 0);
            }
        }

        HWND child = GetWindow(window, GW_CHILD);
        while (child) {
            SetFont(child);
            child = GetWindow(child, GW_HWNDNEXT);
        }
        SetFont(g_controls.logEdit, g_logFont);
        PopulateSettings();
        RefreshProcessStatus();
        RefreshLog();
        SetTimer(window, kRefreshTimer, 1000, nullptr);
        return 0;
    }
    case WM_SIZE:
        Layout(LOWORD(lParam), HIWORD(lParam));
        return 0;
    case WM_TIMER:
        RefreshProcessStatus();
        RefreshLog();
        if (!g_busy && g_settings.autoInject && g_telegramFound && !g_payloadLoaded) {
            BeginOperation(Operation::Inject);
        }
        return 0;
    case WM_COMMAND:
        if (HIWORD(wParam) == CBN_SELCHANGE
            && reinterpret_cast<HWND>(lParam) == g_controls.languageCombo) {
            const auto index = static_cast<int>(SendMessageW(
                g_controls.languageCombo,
                CB_GETCURSEL,
                0,
                0));
            if (index >= 0 && static_cast<size_t>(index) < g_languages.size()) {
                tvc::SetLanguage(g_languages[static_cast<size_t>(index)].code);
                ApplyStaticTexts();
                RefreshProcessStatus();
                RefreshLog();
            }
            return 0;
        }
        if (HIWORD(wParam) == BN_CLICKED) {
            const auto control = reinterpret_cast<HWND>(lParam);
            if (control == g_controls.injectButton) {
                if (ApplySettings()) {
                    BeginOperation(Operation::Inject);
                }
            } else if (control == g_controls.unloadButton) {
                BeginOperation(Operation::Unload);
            } else if (control == g_controls.saveButton) {
                ApplySettings();
            } else if (control == g_controls.browseButton) {
                BrowseForOutput();
            } else if (control == g_controls.openCaptureButton) {
                OpenDirectory(g_settings.outputDirectory);
            } else if (control == g_controls.openLogButton) {
                ShellExecuteW(g_window, L"open", tvc::SharedLogPath().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
            }
        }
        return 0;
    case kOperationDoneMessage: {
        const auto result = reinterpret_cast<OperationResult*>(lParam);
        g_busy = false;
        g_operation = Operation::None;
        if (result->success) {
            tvc::Log(L"Controller: operation completed successfully.");
        } else {
            tvc::Log(L"Controller: operation failed: %s.", result->error.c_str());
            MessageBoxW(
                g_window,
                result->error.c_str(),
                tvc::Text(tvc::StringId::OperationFailed).c_str(),
                MB_ICONERROR);
        }
        const auto operation = result->operation;
        const auto success = result->success;
        delete result;
        RefreshProcessStatus();
        RefreshLog();

        if (g_closeAfterOperation) {
            if (operation == Operation::Inject) {
                BeginOperation(Operation::Unload);
            } else if (success) {
                DestroyWindow(window);
            } else {
                g_closeAfterOperation = false;
            }
        }
        return 0;
    }
    case WM_CLOSE:
        if (g_busy) {
            g_closeAfterOperation = true;
            SetText(g_controls.statusText, tvc::StringId::StatusClosePending);
            return 0;
        }
        if (g_telegramFound && tvc::IsPayloadLoaded(g_telegram.processId)) {
            g_closeAfterOperation = true;
            BeginOperation(Operation::Unload);
            return 0;
        }
        DestroyWindow(window);
        return 0;
    case WM_DESTROY:
        KillTimer(window, kRefreshTimer);
        PostQuitMessage(0);
        return 0;
    case WM_NCDESTROY:
        if (g_font) DeleteObject(g_font);
        if (g_logFont) DeleteObject(g_logFont);
        return DefWindowProcW(window, message, wParam, lParam);
    default:
        return DefWindowProcW(window, message, wParam, lParam);
    }
}

} // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, wchar_t*, int show) {
    SetProcessDPIAware();
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    INITCOMMONCONTROLSEX controls = { sizeof(controls), ICC_STANDARD_CLASSES };
    InitCommonControlsEx(&controls);

    tvc::CreateDirectories(tvc::LogDirectory());
    tvc::LogInitialize(tvc::SharedLogPath());
    g_settings = tvc::AppSettings::Load();
    tvc::InitializeLocalization();
    tvc::Log(L"Controller: application started.");

    WNDCLASSEXW windowClass = {};
    windowClass.cbSize = sizeof(windowClass);
    windowClass.lpfnWndProc = WindowProcedure;
    windowClass.hInstance = instance;
    windowClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    windowClass.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
    windowClass.lpszClassName = L"TelegramVideoCapture.MainWindow";
    RegisterClassExW(&windowClass);

    g_window = CreateWindowExW(
        WS_EX_APPWINDOW,
        windowClass.lpszClassName,
        tvc::Text(tvc::StringId::AppTitle).c_str(),
        WS_OVERLAPPEDWINDOW,
        CW_USEDEFAULT,
        CW_USEDEFAULT,
        1040,
        720,
        nullptr,
        nullptr,
        instance,
        nullptr);
    if (!g_window) {
        CoUninitialize();
        return 1;
    }
    ShowWindow(g_window, show);
    UpdateWindow(g_window);

    MSG message = {};
    while (GetMessageW(&message, nullptr, 0, 0)) {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    tvc::Log(L"Controller: application exited.");
    CoUninitialize();
    return static_cast<int>(message.wParam);
}
