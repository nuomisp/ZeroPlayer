# ZeroPlayer

**ZeroPlayer** 是一个 Windows x64 视频播放器和看图工具，适合快速打开本地素材、筛选录屏和并排审片。界面使用原生 C++20、Win32 和 Direct2D，播放由 libmpv 提供。

- **打开与热驻留**：播放器通常会等 libmpv 报告开始呈现画面后再显示窗口，以减少启动黑框。慢文件有超时兜底。按 `Esc` 收起窗口后，进程继续驻留以便下次重用，约 30 秒后请求 Windows 收缩工作集。打开延迟和后台占用取决于文件、磁盘、显卡和驱动。
- **素材审阅**：`Ctrl+Shift+O` 并排打开第二份素材，`Ctrl+V` 查看剪贴板截图或打开媒体直链，`Del` 尝试将本地文件移入 Windows 回收站后切到下一项。
- **播放控制**：短视频按方向键按时长比例跳转，长按快进或倒放，按住 `Shift` 拖动进度条微调。支持双字幕、系统媒体卡片以及可选的 [COM / Python 接口](sdk/README.md)。
- **渲染**：使用 libmpv 的 `gpu-next` / D3D11。视频、HDR 和图片格式的可用性取决于 libmpv 构建与驱动。RTX VSR 开关向驱动请求超分，实际处理取决于显卡与驱动设置。

## 下载与试用

1. 在 [GitHub Releases](https://github.com/nuomisp/ZeroPlayer/releases/latest) 下载 Win64 压缩包并完整解压。包里有编译好的 `ZeroPlayer.exe`。
2. 如果已有可信来源的 x64 `libmpv-2.dll`，放到 EXE 同目录，运行 `ZeroPlayer.exe` 就能打开或拖入素材。也可以双击 `Try ZeroPlayer.bat`。当 DLL 缺失时，启动脚本会先询问，再从 [shinchiro 的 20261209 版](https://github.com/shinchiro/mpv-winbuild-cmake/releases/tag/20261209) 下载固定的 x64 压缩包，核对 SHA-256 后才解压并安装 DLL。
3. Windows 10 / 11 x64 可用。自动下载流程需要 Windows 的 `tar.exe` 支持 7z。GitHub Release 同时提供 Win64 ZIP 的 SHA-256 校验文件。

试用流程只准备 DLL 和打开播放器。独显偏好、加入 Windows 默认应用候选项、主动预热都需要另行选择。正常播放后按 `Esc` 会收起并驻留，按 `Shift+Esc` 可完全退出。

## 播放底栏

普通播放时底栏只保留时间、进度和常用按钮。倍速、置顶等选项在「⋯」或右键菜单里；窄窗口的按钮也可从右键菜单访问。

## 裁剪模式

播放本地视频时点击「裁剪」，当前播放位置成为初始入点，原进度条高亮保留范围。暂停后可以拖动两端。键盘 Q、W 分别把当前帧设为起点、终点，对应鼠标后退、前进侧键。按 E 或中键标记片段，两点确定选区，之后每次移动最近的点。播放时侧键继续切集。快捷键提示在本次视频窗口第一次暂停裁剪时出现。

同一窗口内切集、最小化、切换全屏都会保留模式，各文件单独记住选区。点击「退出裁剪」关闭模式；收起窗口进入后台驻留时结束本次会话。ZeroClip.dll 进入裁剪模式时按需加载，关闭裁剪时若有导出任务，会在任务完成后释放。

暂停后点击「导出」保存新 MP4。窄窗口可从右键菜单导出。首次默认使用原目录和「原名-片段.mp4」，重名自动追加 -02、-03。导出旁的下拉菜单提供「另存为」和「恢复跟随原片」。另存成功后分别记住改过的目录和基本文件名，供下次启动使用。支持的输入编码取决于本机的 Windows 媒体组件。

## 从源码编译

安装 Visual Studio 2022 或更新版本的「使用 C++ 的桌面开发」工作负载和含 C++/WinRT 的 Windows SDK。在仓库根目录运行：

```bat
build.bat
```

或在 Visual Studio 生成器下使用 CMake：

```bat
cmake -B build -A x64
cmake --build build --config Release
```

使用 `build.bat` 时，将 x64 `libmpv-2.dll` 放在 `dist\ZeroPlayer.exe` 旁，或在构建后运行：

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File .\setup.ps1 -SkipBuild -DownloadLibMpv
```

### 可选的 Windows 设置

按需给 `setup.ps1 -SkipBuild` 添加参数。有本地 DLL 时会使用现有文件。

| 参数 | 效果 |
| --- | --- |
| `-PreferHighPerformanceGpu` | 为当前用户请求此 EXE 使用高性能显卡 |
| `-RegisterAssociations` | 把 ZeroPlayer 加到 Windows「打开方式」和默认应用候选项，打开设置页供你选择 |
| `-StartDaemon` | 为本次会话启动后台热驻留 |
| `-RegisterSystem` | 旧参数，同时启用独显偏好和注册候选项 |

登录 Windows 时自动预热可在播放器右键菜单里单独开启。

## 快捷键与手势速查

| 交互 / 快捷键 | 功能说明 |
| :--- | :--- |
| **单击主画面 / `Space`** | 播放 / 暂停（保持音频流不断连秒恢复，播完点击自动重播） |
| **顶部 `22%` 区域双击 / `F` / `Enter`** | 零动画瞬切全屏 / 退出全屏（主画面连点不误触全屏） |
| **左半屏长按 / 长按 `←`** | `«2.5x` 帧门控自适应丝滑倒放（松手恢复原速） |
| **右半屏长按 / 长按 `→`** | `»2.5x` 倍速快进（松手恢复原速） |
| **点按 `←` / `→` / 进度条滚轮** | 智能跳转：`< 50s` 短视频按总时长 **`10%`** 精确步进，长视频按 **`5s`** 步进（`Shift + ←/→` 固定 `±1s` 精确步进） |
| **拖拽进度条（按住 `Shift`）** | 帧级 `absolute+exact` 跟手预览；按住 `Shift` 切换 **`5×` 阻尼逐帧微调** |
| **按住任意画面拖拽** | 自由移动无边框窗口 |
| **`PageUp` / `PageDown`（或 `[` / `]`）** | 同目录同类型媒体（视频组 / 图片组自动隔离）秒切上一项 / 下一项 |
| **滚轮 / `↑` / `↓` / `M`** | 视频模式调节音量 `±5%` / 静音；看图模式以鼠标为中心无级缩放（`Z` 重置） |
| **`Ctrl + 滚轮` / `Ctrl + 拖动` / `0`** | 视频画面以光标为中心局部放大、平移检视与一键复位 |
| **`,` / `.` / `Ctrl + C`** | 逐帧后退、逐帧前进、将当前解码帧以原分辨率 24 位位图复制到剪贴板 |
| **`Ctrl + V` / `T` / `B`** | 内存零落盘粘贴查看剪贴板图片或播放直链；`T` 置顶（贴图态自动缩至右上角参考窗）；`B` 切换透明图棋盘格/深灰/白底 |
| **`Ctrl + R` / `R`** | 画面顺时针旋转 `90°` / 窗口重新贴合当前媒体原始画幅 |
| **`Ctrl + ←` / `Ctrl + →`** | 跳转上一章节 / 下一章节 |
| **`Alt + 滚轮` / `Alt + ↑/↓`** | 实时调整字幕字号与垂直高度（右键支持主/副双字幕同屏） |
| **`Ctrl + Shift + O`** | 打开并排双窗口同步对比素材（按住 `Shift` 从资源管理器打开也可多开） |
| **`Ctrl + Alt + P`** | 切换置顶 `70%` 半透明鼠标穿透画中画模式（再按一次或点临时托盘恢复） |
| **`Del`** | 安全核对文件句柄身份后将当前文件移入 Windows 回收站并自动切至下一项 |
| **`Esc`** | 退出全屏，或收起窗口并退回热驻留 |
| **`Shift + Esc` / `Ctrl + Q`** | 彻底退出进程（含后台驻留实例） |

### 命令行参数

- `ZeroPlayer.exe "<文件路径>"`：唤醒热驻留实例（或冷启动）打开指定媒体
- `ZeroPlayer.exe --daemon`：静默启动后台热驻留守护实例（不弹窗、不占托盘）
- `ZeroPlayer.exe --tray`：显式开启常驻系统托盘图标
- `ZeroPlayer.exe --new-window "<文件路径>"`：独立多开新窗口
- `ZeroPlayer.exe --register-default`：将 ZeroPlayer 注册到当前用户的 Windows 默认应用关联列表
- `ZeroPlayer.exe --quit`：通知运行中的驻留实例安全退出

---

## 目录结构

```text
ZeroPlayer/
├── src/
│   ├── main.cpp             # Win32/DWM 主窗口、首帧门控、热驻留 IPC 与 libmpv 异步状态机
│   ├── hud_overlay.h        # Direct2D 悬浮控制栏、2px 亚像素微光进度线、看图边缘翻页浮层
│   ├── lazy_panels.h        # 按需懒加载倍速菜单与复用 Explorer 缓存缩略图的虚拟化选集面板
│   ├── mpv_client.h         # 零外部头文件依赖的 libmpv-2.dll 动态符号加载封装
│   ├── seek_preview.h       # 独立异步退役解码器的进度条悬停关键帧缩略图预览
│   ├── windows_playback.h   # C++/WinRT 系统媒体卡片 (SMTC)、开机自启与 24 位帧剪贴板导出
│   ├── review_media.h       # zpclip:// 零落盘剪贴板内存流协议与章节检索
│   ├── recycle_file.h       # 基于 IFileOperation + FileIdentity 校验的安全回收站移动
│   ├── extension_api.h      # 基于 COM ROT / IDispatch 的本机外部控制扩展接口
│   ├── player_layout.h      # Per-Monitor V2 DPI 画幅贴合与响应式按钮布局计算
│   ├── playback_policy.h    # 续播阈值、息屏唤醒与轨道分类策略
│   ├── app.ico / app.rc     # 多分辨率图标资源
│   └── app.manifest         # PerMonitorV2 高分屏感知与 Win10/11 兼容性清单
├── sdk/
│   ├── zeroplayer.py        # Python 本机扩展客户端封装
│   └── README.md            # 本机 COM 扩展接口协议与二次开发文档
├── setup.ps1                # PowerShell 编译、固定版本下载与可选系统配置
├── Try ZeroPlayer.bat         # Windows 发布包的试用入口
├── build.bat                # 零依赖 MSVC x64 单命令构建脚本
├── CMakeLists.txt           # 标准 CMake 构建配置
└── .github/workflows/       # GitHub Actions 自动编译与 Release 打包工作流
```

---

## 致谢与许可 (Credits & License)

- Co-architected and built with **Google Antigravity**.
- Co-architected and built with **OpenAI Codex**.
- Powered at runtime by [mpv / libmpv](https://mpv.io/).
- 本仓库源代码采用 [MIT License](LICENSE) 开源发布（运行时动态加载的 `libmpv-2.dll` 遵循其上游 LGPLv2.1+ / GPL 许可证条款）。
