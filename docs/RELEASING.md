# 构建、调试与发布

当前分发目标为 Windows 10 / 11 x64 ZIP 便携包。Linux 运行源码构建与 sanitizer 检查；尚不提供 Linux 便携二进制。源码由 CMake 构建，Windows 发行工具链统一使用 MSYS2 UCRT64 GCC。

## Windows 开发环境

从 [MSYS2 官网](https://www.msys2.org/)安装 MSYS2，在 **UCRT64** 终端按官方说明完成系统更新，再安装：

```bash
pacman -S --needed mingw-w64-ucrt-x86_64-gcc mingw-w64-ucrt-x86_64-gdb mingw-w64-ucrt-x86_64-cmake mingw-w64-ucrt-x86_64-ninja mingw-w64-ucrt-x86_64-python mingw-w64-ucrt-x86_64-SDL2 mingw-w64-ucrt-x86_64-SDL2_image mingw-w64-ucrt-x86_64-SDL2_ttf mingw-w64-ucrt-x86_64-geos
```

在项目根目录的 PowerShell 中执行：

```powershell
powershell -ExecutionPolicy Bypass -File tools/build-windows.ps1 -Msys2Root C:\msys64 -Run
powershell -ExecutionPolicy Bypass -File tools/build-windows.ps1 -Msys2Root C:\msys64 -Configuration Release -Package
```

默认构建 Debug 并运行全部 CTest；`-Run` 在通过后启动游戏，`-Package` 仅用于 Release。脚本也会查找 `MSYS2_ROOT` 环境变量、工作区 `.portable/msys64` 和 `C:/msys64`，只在执行期间修改 PATH。

也可在 UCRT64 终端直接使用预设：

```bash
cmake --preset windows-debug
cmake --build --preset windows-debug
ctest --preset windows-debug
gdb --args build/windows-debug/soldier-skirmish.exe --seed 42
```

GDB 中可用 `break main`、`run`、`next`、`continue` 调试。VS Code 的 CMake Tools 可选 `windows-debug` 预设，C/C++ 调试器使用 UCRT64 的 `gdb.exe`；启动 IDE 的环境需要能找到同一套 UCRT64 工具和 DLL。编译器、架构或电脑路径变化时使用新的构建目录，避免沿用其他工具链的缓存。

不需要 SDL 时，任何已配置的 C++17 编译器与 Ninja 均可使用 `core-debug` 预设。原始手写 CMake 命令仍可用，MSVC 需单独配置与其匹配的 SDL 开发包。

## 便携打包

在 UCRT64 中完成 Release 构建和 CTest 后运行：

```bash
python tools/package_windows.py --build-dir build/windows-release
```

本地 `build-windows.ps1 -Configuration Release -Package` 将带版本号的 ZIP 与 `.zip.sha256` 写入 `dist/current/`。重复打包更新同名文件，试玩前可将最新 ZIP 解压到同目录。需要保留作对照的历史包放在 `dist/milestones/`，演示截图和动图放在 `dist/captures/`。CI 仍从 `dist/` 收集发布包。

打包流程通过 CMake 检查 EXE 的运行时依赖并收集间接 DLL，按 MSYS2 包归属收集许可证，记录构建信息与文件校验值。缺失 DLL、许可证或版本标签不匹配会使打包失败。

归档后会重新解压到包含空格和中文的临时路径，在无开发工具 PATH、不同工作目录下检查资源、SDL dummy 启动及种子 1/2/42 的完整对局。该检查不替代真实桌面操作和另一台干净 Windows 电脑的试运行。

CTest 的 `gui-input` 另以 SDL 事件队列验证四种窗口尺寸下 Start、Pause 和 Vision 的命中，包括等比缩放、letterbox、菜单空白及右键输入，防止对已转换的逻辑坐标再次缩放。

## 版本发布

1. 更新 `CMakeLists.txt` 的项目版本与 `docs/RELEASE_NOTES.md`，运行本地 Debug / Release 验证。
2. 提交并推送变更，确认 GitHub Actions 的 Linux、sanitizers、Windows Debug / Release 均通过。普通分支与 PR 构建也会上传 `windows-x64-portable` 测试产物，保留 30 天。
3. 下载并解压测试产物，验证启动、开始、暂停/恢复、视野切换、窗口调整与退出；条件允许时在另一台无开发环境的 Windows 电脑验证。
4. 对确认的提交创建与项目版本一致的标签，例如 `git tag -a v0.2.0 -m "Soldier Skirmish v0.2.0"`，然后 `git push origin v0.2.0`。
5. 标签构建重新运行全部检查，通过后自动创建带 ZIP 和校验文件的 **GitHub Release 草稿**。核对提交、版本、说明与附件，再在 GitHub 发布草稿。

已发布版本使用新版本号修复，不移动已有版本标签。失败的打包不会产生新的发行草稿；若因网络问题需要重跑，先确认该标签尚无已有草稿或正式 Release。

用户从 [Releases](https://github.com/starskyer/soldier-skirmish/releases) 下载 ZIP；GitHub 自动生成的 Source code 归档只含源码。当前代码与原创素材尚未选定开源许可证，发行包保留现有权利声明及第三方许可证。
