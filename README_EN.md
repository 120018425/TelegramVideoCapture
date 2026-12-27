# Telegram Video Downloader for Windows | TG Video Downloader - Telegram Video Capture

English | [简体中文](README.md)

**Telegram Video Capture** is an open-source **Telegram video downloader, TG video downloader and local media saver for Windows x64**. If you need to **download Telegram videos to a PC**, save a Telegram video that can be watched but not downloaded, or find a **Telegram restricted content downloader**, this tool can capture media you are authorized to save without using the Telegram API. The controller injects a DLL directly and captures original MP4/WebM bytes in Telegram's custom FFmpeg I/O layer, without third-party injectors, Qt, or .NET.

![Windows x64](https://img.shields.io/badge/platform-Windows%20x64-blue) ![C++14](https://img.shields.io/badge/C%2B%2B-14-blue) ![Telegram](https://img.shields.io/badge/Telegram-7.5.4.0-blue) ![UI](https://img.shields.io/badge/UI-Win32-green)

![Telegram video downloader and restricted media saver for Windows - English UI](docs/images/controller-en-US.png)

## How to Download Telegram Videos That Can Be Watched but Not Saved?

When a Telegram channel or group enables **Restrict Saving Content**, the official client limits forwarding, copying and media downloads while playback still uses local media data. For content you can already view and are authorized to save, this project provides a **Telegram restricted video download and local capture solution** with a Windows GUI. No `api_id`, account session or third-party injector is required.

## Telegram / TG Video Download and Capture Features

- Detects the Telegram process, PID and version automatically.
- Initializes and injects the payload with one click, without an external injector.
- Provides explicit unloading, automatic cleanup on normal controller exit, and a controller-exit monitoring mechanism.
- Captures original MP4/WebM bytes, writes by logical file offset and validates coverage.
- Supports EOF completion, repeated-playback merging and resumable partial captures.
- Native Win32 UI with runtime logs, directory shortcuts and persistent settings.
- Simplified Chinese and English, with automatic system-language detection and manual switching.
- UTF-8 external language packs for adding more languages.
- Stores logs and videos under the application directory by default.

## How It Works

```text
TelegramVideoCapture.exe (Win32 controller)
    ├─ Detects Telegram.exe
    ├─ CreateRemoteThread + LoadLibraryW
    ├─ Named events: Ready / Unload / Unloaded
    └─ Controller process-handle monitoring
              │
              ▼
TelegramVideoCapture.dll (inside Telegram)
    ├─ Validates Telegram version and function signatures
    ├─ MinHook: File::Context::Read / Seek
    ├─ Coverage merging, duplicate-playback handling, async writer
    └─ Cleanup followed by FreeLibraryAndExitThread
              │
              ▼
        capture / logs
```

The current signatures were validated against:

```text
Version: 7.5.4.0 x64
SHA-256: 0AC56AB05EDE2864853C68DB824F3B4B40A4A25E2E96D6EA37F1ABE1E54D03BD
Read RVA: 0x2C67460
Seek RVA: 0x2C675E0
```

New Telegram builds require updated signatures. The payload refuses to install hooks when the version or entry-point machine code does not match.

## Quick Start

1. Restart Telegram if an older test payload is currently loaded.
2. Keep `TelegramVideoCapture.exe` and `TelegramVideoCapture.dll` in the same directory.
3. Start the controller. Run it as administrator if process access is denied.
4. Start Telegram and click **Initialize / Inject DLL**.
5. Play the video through EOF and wait for `Capture: COMPLETE` in the log.
6. Click **Open video directory** to inspect the result.
7. Click **Unload DLL**, or close the controller to clean up.

Automatic injection is disabled by default and can be enabled in settings. Settings are read on the next injection.

## Build

### Requirements

- Windows x64
- Visual Studio 2017 with the VC++ `v141` toolset
- Windows 10 SDK

### Steps

1. Open `TelegramVideoCapture.sln` in Visual Studio 2017.
2. Select **Release / x64**.
3. Build the entire solution.
4. Distribute the EXE, DLL and `lang` directory together.

MinHook sources are included, so no separate dependency installation is required.

## Internationalization

Language selection follows this order:

1. The user's saved selection in the configuration file.
2. The Windows default UI language if no selection exists.
3. English as the fallback for unsupported languages.

Use the language selector in the upper-right corner. Changes apply immediately and are persisted.

### Add a Language

Create `<language-code>.lang` in the `lang` directory, for example `ja-JP.lang`:

```ini
LANGUAGE_NAME=日本語
APP_TITLE=Telegram Video Capture
RUN_STATUS=Runtime Status
INJECT_BUTTON=Initialize / Inject DLL
```

- Use **UTF-8**, with or without a BOM.
- `LANGUAGE_NAME` is displayed in the language selector.
- Missing keys use built-in English text.
- No rebuild is required when adding a language pack.

## Configuration

`TelegramVideoCapture.ini` is generated next to the application:

| Setting | Description |
|---|---|
| `Capture.OutputDirectory` | Video output directory |
| `Capture.IdleSeconds` | Idle timeout before the writer is suspended, 5–86400 seconds |
| `Capture.AutoComplete` | Read the complete media file at EOF |
| `Application.AutoInject` | Inject automatically when Telegram is detected |
| `Application.Language` | UI language code, such as `zh-CN` or `en-US` |
| `Application.ControllerPid` | Controller PID used for exit monitoring |

## Distribution Layout

```text
TelegramVideoCapture.exe
TelegramVideoCapture.dll
TelegramVideoCapture.ini       # Generated at runtime
lang/
  en-US.lang
  zh-CN.lang
capture/                       # Default video directory
logs/                          # Runtime log directory
```

## Telegram / TG Video Download FAQ

### How Do I Download a TG Video to My PC?

Run the tool on Windows, inject it into a supported Telegram Desktop version, play the video completely, and wait for `Capture: COMPLETE`. You can then open the video directory to find the MP4/WebM file. See [Quick Start](#quick-start) for the full steps.

### Can I Download Telegram Restricted Videos or “Restrict Saving Content” Media?

For media you can already view and are authorized to save, you can try capturing it locally. This project does not bypass account permissions and does not guarantee support for secret chats, expired media, view-once content or other special playback paths.

### How Is This Different from a Telegram API Downloader?

Typical Telegram Media Downloader projects use MTProto or the Telegram API and often require an `api_id`, `api_hash` and user session. This project captures the original bytes read by FFmpeg inside Telegram Desktop, so those credentials are unnecessary, but the payload must match the installed Telegram Desktop version.

### Do I Need a Third-Party DLL Injector?

No. The controller detects Telegram and performs initialization, injection and unloading through `CreateRemoteThread + LoadLibraryW`.

### Can It Download an Entire Telegram Channel in Bulk?

The current version focuses on capturing individual videos during playback rather than crawling an entire channel. EOF completion finishes the file after playback, which is useful for videos you are watching and authorized to save.

### Which Telegram Desktop Versions Are Supported?

The validated target is **Telegram Desktop 7.5.4.0 x64**. Other builds require updated function addresses and signatures and are not guaranteed to work.

## Known Limitations

- Media identity currently uses file size. Different videos with exactly the same size can share a capture record. A Telegram document/cache key can replace this in a future version.
- EOF completion reads the entire media file and can consume additional bandwidth and time.
- Automatic completion starts only after FFmpeg reaches EOF. Partial playback produces a `.part` file.
- Special playback paths, secret chats, expired media and view-once content are not guaranteed to work.
- `.part` files created by older test builds are not merged automatically.

## Usage and Authorization

Save only content that you own or are authorized to save. Follow Telegram's terms of service, channel rules and applicable laws. This project does not provide access to private content or bypass account permissions.

## Third-Party Components

- [MinHook](https://github.com/TsudaKageyu/minhook): function hooking; see `third_party/minhook/LICENSE.txt` for its license.
- Telegram and Telegram Desktop names and marks belong to their respective owners.

## Donations

If this project helps you, you can support future development and maintenance through Alipay.

![Donate with Alipay](docs/images/donation-alipay.jpg)
