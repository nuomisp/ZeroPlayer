# ZeroPlayer

**ZeroPlayer** 是一款面向 Windows 11 的纯原生 **C++20 零闪烁热驻留媒体播放器与 GPU 看图工具**。基于 Win32 / DWM + Direct2D / DirectWrite + C++/WinRT + 动态加载 `libmpv`（`vo=gpu-next` + `d3d11va` + DirectFlip），彻底消除传统 Windows 播放器冷启动黑框闪烁、双显卡笔记本唤醒卡顿 1–2 秒、暂停恢复音频断流以及重型 UI 框架拖慢首帧的问题。

---

## 核心架构与特性

- **零闪烁首帧门控（Zero-Flash First-Frame Gate）**：利用 `DWMWA_CLOAK` 在后台先完成解码、画幅贴合与 D3D11 SwapChain `ResizeBuffers` 稳定提交，**首帧像素真正上屏后才解除遮盖**，消除冷启动与跨画幅切换时的白框/黑闪/拉伸跳变。
- **`< 20ms` 隐形热驻留（0% CPU / 零托盘打扰）**：按 `Esc` 或关闭按钮秒退回热待机，30 秒后自动释放缩略图缓存并收缩工作集（Working Set）；默认**不占任务栏、不留托盘图标**，下次双击任意视频/图片直接通过 `WM_COPYDATA` 唤醒已预热的 D3D11 + WASAPI 管线实现手机级秒开。
- **原生 Win11 Fluent Direct2D 悬浮界面**：
  - 独立逐像素透明分层浮层（`UpdateLayeredWindow` + Direct2D + `Segoe Fluent Icons` / `Segoe UI Variable Text`），贴底保留 `2px` 256 级亚像素抗锯齿微光进度线，控制栏中置关闭与核心交互，遵循费茨定律最短鼠标动线。
  - **按需懒加载面板 & 零解码缩略图**：首帧期零面板开销；选集与图集面板虚拟化渲染，直接复用 Windows Explorer `IShellItemImageFactory` (`SIIGBF_INCACHEONLY`) 系统缓存缩略图，不抢占任何视频解码算力。
- **极度顺手的直觉操控**：
  - **防误触分区点击**：主画面 `~80%` 区域快速连点仅切换播放/暂停（绝不误触放大缩小）；窗口顶部自适应热区（`22%` 高度，`46–132 DIP`）`240ms` 快速双击切换全屏；最大化（拖至屏幕顶端 Aero Snap）状态下双击秒退无冗长系统缩放动画。
  - **左右对称长按 `2.5x` 快进 / 丝滑倒放**：按住画面右半侧（或长按 `→`）触发 `»2.5x` 倍速快进；按住画面左半侧（或长按 `←`）触发帧门控自适应 `«2.5x` 丝滑倒放，松手即刻恢复。
  - **短视频自适应百分比步进**：总长 `< 50s` 的短视频按方向键 `←` / `→` 或进度条滚轮时，自动按 **总时长 `10%`** 精确步进（告别固定 5 秒一下跳完短视频）；长视频平滑封顶 `5s`。
  - **帧级跟手进度条 + `Shift` 5 倍微调**：采用在途门控（In-Flight Gated）`absolute+exact` 精确跳转，摆脱 GOP 关键帧吸附顿挫；大窗/全屏自动拓宽控制栏行程（最高 `1080 DIP`），按住 `Shift` 拖拽即可进入 **`5×` 阻尼逐帧微调**，短视频与拖拽态自动显示 `0.1s` 十分位时间，且暂停状态下拖拽绝不擅自恢复播放。
- **全格式视频 / 音频 / HDR 看图二合一 & 素材审阅工具箱**：
  - 支持主流视频（MP4/MKV/MOV/AVI/WebM/TS/HEVC/AV1 等）、无损音频（FLAC/APE/WAV/DSD/Opus 等）及次世代/HDR 图片（JPG/PNG/WebP/AVIF/JXL/HEIC/EXR/HDR/GIF/APNG），内置 `gpu-next` HDR 色调映射与ICC色彩管理；看图与看视频智能隔离文件夹列表，看图模式下左右边缘 `14%` 悬浮大箭头一键翻页。
  - **高效素材筛选**：`Del` 安全核对文件身份并移入 Windows 回收站后自动切下一项；`Ctrl+V` 零落盘内存流直接查看剪贴板截图或打开直链/HLS；`Ctrl+C` 复制原尺寸 24 位 RGB 帧画面；支持 **NVIDIA RTX Video Super Resolution (VSR) 2× 超分**、双字幕同屏、双窗口并排对比（`Ctrl+Shift+O`）、鼠标穿透置顶画中画（`Ctrl+Alt+P`）、Windows SMTC 媒体中心卡片及可选 COM / Python 本机扩展接口（详见 [sdk/README.md](sdk/README.md)）。

---

## 快速开始（一键配置与编译）

### 环境要求
- **操作系统**：Windows 10 / Windows 11 x64（推荐 Windows 11 22H2+ 以获得完整圆角、DWM Cloak 与 Fluent 字体体验）
- **运行依赖**：x64 版 `libmpv-2.dll`（Client API v2.x，可由脚本自动检测或下载）
- **从源码编译**（可选）：Visual Studio 2022+（勾选“使用 C++ 的桌面开发”及 Windows 10/11 SDK 含 C++/WinRT）

### 方式一：PowerShell 一键自动配置 + 编译（推荐）

在仓库根目录打开 PowerShell 运行：

```powershell
# 自动查找本机 mpv/mpv.net 或从官方源下载最新 x64 libmpv-2.dll，并调用 MSVC 编译 dist\ZeroPlayer.exe
powershell -ExecutionPolicy Bypass -File .\setup.ps1

# （可选）一键绑定高性能独显（解决双显卡笔记本首开延迟并激活 RTX 超分）、注册默认播放器关联并启动后台热驻留
powershell -ExecutionPolicy Bypass -File .\setup.ps1 -RegisterSystem -StartDaemon
```

### 方式二：手动编译（`build.bat` 或 `CMake`）

1. 运行 `build.bat`（自动通过 `vswhere` 定位 MSVC x64 工具链并输出 `dist\ZeroPlayer.exe`）：
   ```bat
   build.bat
   ```
   或者使用 CMake：
   ```bat
   cmake -B build -A x64
   cmake --build build --config Release
   ```
2. 将 x64 版 `libmpv-2.dll` 放入 `dist\` 目录（与 `ZeroPlayer.exe` 同级），或设置环境变量 `ZEROPLAYER_LIBMPV` 指向 `libmpv-2.dll`（若本机已安装 `mpv.net` / Scoop `mpv`，程序也会自动探测复用）。

> **提示**：若后台已有热驻留的 `ZeroPlayer.exe` 正在运行，重新编译前请先执行 `dist\ZeroPlayer.exe --quit` 或在窗口内按 `Shift + Esc` 完全退出，避免 `LNK1104` 文件占用。

---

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
| **`Esc`** | 退出全屏，或秒收起窗口退回 `0% CPU` 热驻留待机 |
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
├── setup.ps1                # PowerShell 一键拉取/探测 libmpv、编译与系统配置脚本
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
