<p align="center"><img src="assets/branding/span-logo-128.png" width="96" alt="span logo"></p>

# span

span 是一款面向 Windows 与 macOS 的手写白板。它把纸面铺满窗口，把画笔收进悬浮的“刘海”工具带里，让手写、贴图和翻页保持直接。

## 功能

- 接近整屏的无限画布，支持中键任意方向拖动、滚轮移动与 `Ctrl` 加滚轮缩放。
- 纸面右上角是单按钮沉浸全屏切换，全屏/缩小共用同一斜向双箭头图标；左上角侧栏按钮始终为三横线，窗口按钮和侧栏按钮都有 hover 底色。
- 压感细笔、荧光笔、平滑滤波与 Catmull-Rom 曲线、整笔橡皮、撤销和重做。
- 可收起的白板页侧栏，支持新建、切换、改名和删除；每页独立保存笔迹、图片与撤销历史。
- `Ctrl+V` 粘贴剪贴板图片，也支持本地图片地址；图片可独立移动、等比缩放、水平或垂直翻转、删除和撤销。
- 图片位于笔迹下方，可以直接在图片上使用全部画笔；每张图片的 PNG 字节嵌入所属页面，原文件丢失不影响白板。
- 编辑停顿后合并写入，JSON、压缩与 SQLite 在后台线程完成，保存不阻塞书写；正常退出、切页和删页前同步落盘。
- 已提交内容按视口方块缓存和复用，正在写的细笔按 Catmull-Rom 分段增量绘制；旧版 `NoteBoard` 数据首次启动时迁移到 `span`。

## 构建

需要 Qt 6.8 或更新版本，包含 Core、Gui、Qml、Quick、QuickControls2、Sql 和 Test 模块，以及 CMake 3.24+、C++20 编译器和 Ninja。

Windows 上可使用 Qt 官方 MinGW 套件：

```powershell
$env:QT_ROOT_DIR = 'D:\Qt\6.11.2\mingw_64'
$env:QT_TOOLS_DIR = 'D:\Qt\Tools'
.\tools\build.ps1
.\tools\verify.ps1
.\tools\run.ps1
```

`QT_ROOT_DIR` 可指向其他 Qt 6 套件；`build.ps1` 当前使用 Qt 套件配套的 MinGW 与 Ninja。通用 CMake 构建也可直接使用，Windows 链接后会自动运行 `windeployqt` 把运行库部署到 `span.exe` 旁。

绘制基准（会创建临时数据并打印实时绘制、平移与后台保存耗时）：

```powershell
.\build\debug\span.exe --benchmark-drawing --ephemeral-data
```

`./tools/verify.ps1` 除了核心、启动、界面和缩放落点检查，也会运行这项固定基准并检查缓存复用结构。

macOS 上构建 `.app` 与 DMG：

```bash
export QT_ROOT_DIR="$HOME/Qt/6.11.2/macos"
bash packaging/macos/build_dmg.sh
```

## 安装包

Windows 使用 CPack/NSIS 生成安装器：

```powershell
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="$env:QT_ROOT_DIR"
cpack --config build/CPackConfig.cmake -G NSIS -C Release -B dist
```

产物是 `dist/span-0.1.0-windows-x64-setup.exe`。macOS 产物是 `dist/span-0.1.0-macOS-<arch>.dmg`。

`.github/workflows/release.yml` 会在 Windows 与 macOS runner 上分别构建安装包并上传工作流产物。当前安装包未使用商业代码签名：Windows 可能出现 SmartScreen 提示，macOS 为 ad-hoc 签名且未公证，正式分发前应配置证书与公证。

## 源码结构

- `src/`：C++ 文档、存储、控制器、输入平滑与画布投影。
- `qml/`：Qt Quick 产品界面与统一主题。
- `assets/branding/`：批准的 Logo 源图与派生的 PNG、ICO、ICNS 图标。
- `tools/generate_branding.py`：从源图重新生成透明标志与平台图标。
- `tests/`：Core、持久化、图片和兼容性测试。
- `packaging/`：Windows 资源、macOS 应用清单和 DMG 脚本。

源码注释统一使用英文。