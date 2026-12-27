# Telegram 视频下载工具｜TG 视频下载、受限视频保存 - Telegram Video Capture

[English](README_EN.md) | 简体中文

**Telegram Video Capture** 是一款开源的 **Telegram 视频下载器（TG 视频下载工具）**，适用于 **Telegram Desktop x64 / Windows x64**。如果你正在寻找 **Telegram视频下载、TG视频下载、Telegram 视频无限制下载** 的方法，或遇到 **Telegram 视频只能看不能下载、频道或群组禁止保存内容** 的情况，可以用它将自己已有权观看并获授权的视频保存到电脑。控制端直接注入 DLL，在 Telegram 的 FFmpeg 自定义 I/O 层捕获原始 MP4/WebM 字节，不依赖 Telegram API、第三方注入器、Qt 或 .NET。

![Windows x64](https://img.shields.io/badge/platform-Windows%20x64-blue) ![C++14](https://img.shields.io/badge/C%2B%2B-14-blue) ![Telegram](https://img.shields.io/badge/Telegram-7.5.4.0-blue) ![UI](https://img.shields.io/badge/UI-Win32-green)

![Telegram 视频下载与受限媒体保存工具中文界面](docs/images/controller-zh-CN.png)

## Telegram 视频只能看不能下载？TG 视频本地保存方法

Telegram 频道或群组开启“禁止保存内容”后，官方客户端会限制转发、复制和媒体保存，但视频播放仍会使用本地媒体数据。对于你已有权观看并获授权保存的内容，本工具提供一种 **Telegram / TG 视频下载、本地捕获与保存方案**：通过 Windows 图形界面完成注入、捕获和卸载，无需申请 `api_id`、提供账号 Session 或使用第三方注入器。

## Telegram / TG 视频下载与捕获功能

- 自动检测 Telegram 进程、PID 和版本。
- 一键初始化并注入 DLL，无需第三方注入工具。
- 卸载按钮、软件正常退出自动卸载，以及控制端异常退出清理机制。
- 捕获 MP4/WebM 原始媒体数据，按逻辑偏移写入并检查覆盖区间。
- EOF 自动补全，支持重复播放合并与断点续捕获。
- 原生 Win32 界面，提供日志查看、目录管理和配置持久化。
- 简体中文与 English 界面，自动识别系统语言，也可手动切换。
- UTF-8 外部语言包，可通过新增 `.lang` 文件扩展其他语言。
- 日志和视频默认保存在软件目录，路径可以在界面中修改。

## 工作原理

```text
TelegramVideoCapture.exe（Win32 控制端）
    ├─ 检测 Telegram.exe
    ├─ CreateRemoteThread + LoadLibraryW
    ├─ 命名事件：Ready / Unload / Unloaded
    └─ 控制端进程句柄监测
              │
              ▼
TelegramVideoCapture.dll（Telegram 进程内）
    ├─ 校验 Telegram 版本与目标函数签名
    ├─ MinHook：File::Context::Read / Seek
    ├─ 覆盖区间合并、重复播放去重、异步写盘
    └─ 清理后 FreeLibraryAndExitThread
              │
              ▼
      capture / logs
```

当前版本针对以下 Telegram 文件验证过目标地址和机器码：

```text
版本：7.5.4.0 x64
SHA-256：0AC56AB05EDE2864853C68DB824F3B4B40A4A25E2E96D6EA37F1ABE1E54D03BD
Read RVA：0x2C67460
Seek RVA：0x2C675E0
```

Telegram 更新后需要重新定位签名。版本或入口机器码不匹配时，DLL 会拒绝安装 Hook。

## 快速开始

1. 如果 Telegram 中加载过旧测试版 DLL，先重启 Telegram。
2. 将 `TelegramVideoCapture.exe` 和 `TelegramVideoCapture.dll` 放在同一目录。
3. 运行控制端；如果出现进程权限错误，请使用管理员身份运行。
4. 启动 Telegram，点击 **初始化 / 注入 DLL**。
5. 完整播放需要保存的视频，等待日志出现 `Capture: COMPLETE`。
6. 点击 **打开视频目录** 查看结果。
7. 使用 **卸载 DLL** 或直接关闭控制端完成清理。

自动注入默认关闭，可在设置中开启。配置在下次注入时读取。

## 构建

### 环境要求

- Windows x64
- Visual Studio 2017，VC++ `v141` 工具集
- Windows 10 SDK

### 编译步骤

1. 使用 Visual Studio 2017 打开 `TelegramVideoCapture.sln`。
2. 选择 **Release / x64**。
3. 构建整个解决方案。
4. 将输出目录中的 EXE、DLL 和 `lang` 目录一起发布。

项目内已经包含 MinHook 源码，不需要单独安装依赖。

## 国际化

启动时按照以下顺序选择语言：

1. 读取配置文件中的用户选择。
2. 未选择过时，使用 Windows 的默认界面语言。
3. 不支持的语言回退到 English。

界面右上角可随时切换语言，选择会立即生效并保存。

### 添加语言

在 `lang` 目录新增 `<语言代码>.lang`，例如 `ja-JP.lang`：

```ini
LANGUAGE_NAME=日本語
APP_TITLE=Telegram Video Capture
RUN_STATUS=Runtime Status
INJECT_BUTTON=Initialize / Inject DLL
```

- 文件必须使用 **UTF-8** 编码，支持带或不带 BOM。
- `LANGUAGE_NAME` 是语言下拉框中显示的名称。
- 未翻译的键自动使用内置英文文本。
- 新增语言包不需要重新编译程序。

## 配置说明

`TelegramVideoCapture.ini` 在软件目录自动生成，主要包括：

| 配置项 | 说明 |
|---|---|
| `Capture.OutputDirectory` | 视频输出目录 |
| `Capture.IdleSeconds` | 空闲多少秒后暂停写盘，范围 5–86400 |
| `Capture.AutoComplete` | 是否在 EOF 时补读完整文件 |
| `Application.AutoInject` | 检测到 Telegram 后是否自动注入 |
| `Application.Language` | 界面语言代码，例如 `zh-CN`、`en-US` |
| `Application.ControllerPid` | 控制端 PID，用于异常退出清理 |

## 发布目录示例

```text
TelegramVideoCapture.exe
TelegramVideoCapture.dll
TelegramVideoCapture.ini       # 运行后生成
lang/
  en-US.lang
  zh-CN.lang
capture/                       # 默认视频目录
logs/                          # 运行日志目录
```

## 常见问题：Telegram / TG 视频下载与保存

### TG 视频怎么下载到电脑？

在 Windows 上运行本工具，注入匹配版本的 Telegram Desktop，完整播放要保存的视频，日志出现 `Capture: COMPLETE` 后即可打开视频目录查看 MP4/WebM 文件。具体操作见[快速开始](#快速开始)。

### “Telegram 视频无限制下载”是什么意思？

很多用户用“Telegram 视频无限制下载”搜索官方客户端没有下载按钮、频道禁止保存内容时的视频保存方法。本项目面向已经能够观看且获授权保存的视频，通过播放与本地捕获生成文件；具体适用范围和限制见[已知限制](#已知限制)。

### Telegram 禁止保存的内容可以下载吗？

对于你已有权观看并获授权保存的内容，可以通过本地捕获尝试保存。工具不会绕过账号权限，也不能保证处理秘密聊天、已过期或仅限单次查看等特殊内容。

### 与 Telegram API 下载器有什么区别？

常见 Telegram Media Downloader 通过 MTProto/API 下载媒体，通常需要 `api_id`、`api_hash` 和用户 Session。本项目直接在 Telegram Desktop 进程内捕获 FFmpeg 读取的原始字节，不需要这些凭据，但需要匹配具体的 Telegram Desktop 版本。

### 需要第三方 DLL 注入器吗？

不需要。控制端会自动检测 Telegram，并通过 `CreateRemoteThread + LoadLibraryW` 完成初始化、注入和卸载。

### 支持批量下载整个 Telegram 频道吗？

当前版本主要针对单个视频的播放与捕获，不是频道批量爬虫。播放结束后触发 EOF 自动补全，适合保存你正在观看且有权保存的视频。

### 支持哪些 Telegram Desktop 版本？

目前验证的是 **Telegram Desktop 7.5.4.0 x64**。其他版本需要重新定位函数地址并更新签名，不能直接保证兼容。

## 已知限制

- 当前媒体去重以文件大小为键，不同视频大小完全相同时可能共享捕获记录。后续可改为 Telegram document/cache key。
- EOF 补全会读取完整媒体文件，因此可能产生额外下载流量和等待时间。
- 只有 FFmpeg 到达 EOF 时才触发自动补全；只播放一部分时文件保留为 `.part`。
- 特殊播放器、秘密聊天、已过期或仅限单次查看的内容不保证支持。
- 旧测试版生成的 `.part` 文件不会自动合并。

## 使用与授权

请只保存你本人拥有或已获得授权保存的内容，并遵守 Telegram 服务条款、频道规则及适用法律。本项目不提供绕过账号权限、访问私密内容或解除服务方访问限制的能力。

## 第三方组件

- [MinHook](https://github.com/TsudaKageyu/minhook)：函数 Hook，许可证见 `third_party/minhook/LICENSE.txt`。
- Telegram 与 Telegram Desktop 的名称和标识属于其各自所有者。

## 打赏支持

如果这个项目对你有帮助，欢迎通过支付宝支持后续开发和维护。

![支付宝打赏](docs/images/donation-alipay.jpg)
