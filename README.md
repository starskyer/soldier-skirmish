# Soldier Skirmish · 士兵遭遇战

基于 C++ 和 SDL2 的网格士兵对战模拟小游戏。两支队伍在包含障碍物的地图中自动出兵、寻路和交战，以摧毁对方基地为目标。

项目起源于 **2024 年 1 月**完成的数据结构课程大作业。课程版包含 MVC 结构、BFS 寻路、兵种工厂、攻击策略和视野观察者设计。当前版本采用单线程固定时间步、单位 ID 和批量动作结算，提供独立的无窗口模拟核心。

跨平台整理与基础修复版本保留在 [`v0.1.0-baseline`](https://github.com/starskyer/soldier-skirmish/tree/v0.1.0-baseline)。当前重构以此为起点，保留格子地图、四方向 BFS 和原有素材，具体变化见 [模拟设计](docs/SIMULATION_DESIGN.md)。

## 玩法与实现

- 默认地图为 20 × 20 网格，包含障碍物与两座 3 × 3 基地。
- 基地定时随机生成步兵、弓箭手或攻城炮。
- 普通窗口版每次启动自动生成种子，窗口标题和底部显示 `Seed`；可用 `--seed N` 重放指定对局。
- 基地默认反击中心射程内的敌兵，使用一秒攻击冷却。
- 正式对局用 Theta* 寻找能进入圆形攻击范围的路线，在静态导航网格上提取通道并用半径漏斗优化墙角。局部避让产生偏移后可从实际位置重接；窄口堵住时允许等待。
- 双击 **Navigation Demo.cmd** 查看种子 42 的实战路线。点士兵选中，橙色实线圈标出攻击半径，青绿虚线圈标出个人视野。M 开关导航图，空格开始或暂停，N 单步，Tab 在同种子开局切换新寻路与旧 BFS。直接启动游戏 EXE 会随机开局。终端支持 `--nav theta|bfs`、`--inspect` 和 `--seed N`。
- 双击 **Firing Positions Demo.cmd** 查看三辆攻城车沿同一路线攻击基地时怎样分配站位。开局暂停在第 1 拍，带编号的蓝色空心圈表示同目标友军预计停靠的位置。按空格播放，暂停时按 N 单步。
- 双击 **Traffic Demo.cmd** 会停在种子 19 的第一次友军让位。绿色路线属于请求通行的士兵，橙圈标出让位的友军，叉号标出它要挪到的位置。按空格播放，暂停时按 N 单步。
- 双击 **Frontline Demo.cmd** 查看种子 2 第 3814 拍。红方 #21 请求正在接战的 #17 让出攻击位置。橙线和橙圈标出前排的让位路线与落点，绿线和绿圈标出后排的进场路线与攻击位。观察底栏，再按空格或 N 播放。正常开局默认启用接战协作，`--nav theta-corridor` 可以重播只启用攻城炮窄道估时的上一版。
- 双击 **Corridor Demo.cmd** 查看种子 2，开场暂停在第 783 拍并选中红方 3 号攻城炮。**Corridor Baseline.cmd** 在同一拍展示旧版 Theta*。紫线是当前路线，橙叉标记本次估时所参考的窄道位置；底栏显示 `WAIT`（等待）或 `DETOUR`（绕路）、直接行驶时间、预计等待和侧路时间。正式对局中，两队攻城炮都会比较队伍视野内的窄道路况。命令行用 `--nav theta-static` 对照，用 `--inspect-at 拍数 单位ID` 查看其它时刻。
- **Start**：开始自动对战；**Pause / Resume**：暂停或恢复模拟时间。
- 弓箭手追同一个敌人、连续一秒未挪出 0.15 格时，会比较个人视野中其他敌人的可达攻击位。按当前兵速估算，换目标能早到超过半秒才换。双击 **Archer Pursuit Demo.cmd** 可逐拍查看种子 148 的蓝方 #2 换目标并射箭。暂停或按 N 单步时，士兵、飞行中的弹体和视野显示在该拍的实际位置。
- **V** 显示或隐藏速度箭头。黄色表示期望速度，青色表示这一 tick 的实际速度。士兵外缘对应身体半径，红蓝区分阵营，中心的三角、箭头和炮口分别表示步兵、弓箭手和攻城炮。
- **Vision** 切换合并（0）、红队（1）、蓝队（2）观战视角。每队的视野由己方存活基地的 4 格视野圆和己方士兵的视野圆组成。合并视角显示两队视野的并集。
- 基地生命值降到 0 时显示胜方，双方同时摧毁时判平局；结果显示三秒后退出，期间仍可关闭窗口或按 Esc 退出。

窗口使用 1080 × 1230 的逻辑画布，按可用屏幕尺寸缩放，支持窗口调整与鼠标坐标映射。显示在相邻的模拟位置之间插值；当前不提供联网、单兵操控或局内重开。

## 下载与运行

### 连续移动实验

打开[种子 85 攻击位新旧对照](experiments/attack-arrival.html)，可并排单步观察第 3000 拍之后 #16 和 #18 何时入射程、首次击中 #19。横穿与停车两个受控场景从同一份布置后的局面起跑，只有友军 #12 接下来的移动指令不同。0.3.0 的普通对局从开局就预测士兵进入攻击位后会停下。用 `--nav theta-frontline --seed 85 --inspect-at 3000 16 --attack-arrival-after 3000` 可在游戏窗口重播同一分支。回放数据由 `attack-arrival-traces assets experiments/attack-arrival-replays.js` 生成。

打开[窄口后排接战对照](experiments/frontline-order.html)，三组在同一个转角同步播放：步兵带弓箭手、弓箭手带步兵、双步兵。切换守军生命可比较双步兵等候与绕后的选择。守军原地受击，双方基地关闭出兵和反击。蓝方的站位、攻击和避让均由正式对局 AI 决定，回放记录每拍的实际位置与出手时机。修改实验后构建目标 `frontline-traces`，在仓库根目录运行该程序，以 `experiments/frontline-replays.js` 为输出参数即可更新回放。

下载源码后，用浏览器打开[窄道会车对照](experiments/corridor-timing.html)，同目录的 `corridor-traces.js` 提供 60 Hz 的 C++ 对局回放。A 使用正式版的 Theta*、半径漏斗和局部避让。B 在岔口多比较一次「窄道行驶时间加上预计等待」与「侧路行驶时间」，选择等待时会逐拍复查。实验让 B 读到窄道上红炮的当前路线和移动状态，侧路由地图指定。两组共用红炮入道时间和步兵开关，可跳到首次决策分歧或首次位置分开的那一拍。虚线是岔口规划，实线是各自的实际足迹。

修改实验后，构建 CMake 目标 `corridor-traces`，运行 `corridor-traces <输出文本路径>`，再运行 `python experiments/pack_corridor_traces.py <输出文本路径> experiments/corridor-traces.js` 更新回放。

双击便携包中的 `movement-lab.exe` 即可开始。场景 1–6 在开阔平面上运行，每名士兵都有圆形身体，按 60 Hz 选择速度，全程关闭攻击。

| 场景 | 可以观察什么 |
| --- | --- |
| **1 · Shared goal** | 12 名士兵前往同一片区域，菱形标出各自的停靠点。中间两排路线交叉，可以观察同队士兵如何让行。 |
| **2 · Swap goals** | 红蓝各 6 名士兵同时前往对方的出发区域。留意相遇时箭头何时分开、通过后何时重新对齐。 |
| **3–6 · 单兵实验** | 依次观察迎面相遇、垂直交叉、快兵追越慢兵、绕过静止单位。 |

圆的外缘是碰撞边界。黄色虚线箭头表示只考虑目的地时的期望速度，青色实线箭头表示该 tick 实际采用的速度。两者同尺，箭长等于以该速度前进 0.55 秒的距离。空格暂停或继续，`N` 暂停并前进一个 tick，`S` 切换半速，`R` 重播。所有场景和播放操作也可点击窗口按钮。

实验使用同一份邻居状态，为每名士兵采样候选方向和速度，按偏离期望速度的程度、速度变化和预计接触时间评分，再检查所有身体在本 tick 的移动线段。有冲突的双方在该 tick 停步并重新检查。场景使用固定起点与停靠点，便于重复观察。

### 基地入口对照实验

双击 `Siege Lab.cmd`，或在移动实验窗口按 **7**。左右两组共用地图和时钟，一名弓箭手先行攻击基地，步兵在第 2.50 秒到达弓箭手身后。左组弓箭手保持射击位置，右组只在步兵确实无路时让位。它会检查相邻空格是否仍在射程内，并验证自己站过去后步兵能走进射程。两组都遵守移动用时与攻击冷却。

- **7 · Gate** 关闭侧路，可观察弓箭手横移一格后，后排何时获得攻击站位。
- **8 · Flank** 只打开下方通道的一格。步兵可以自行绕路，两组弓箭手均可原地射击。

这两个对照实验保留了早期的四邻 BFS 和格子预占，并沿用正式对局的射程与攻击检查。基地作为固定靶标，12 秒内统计发箭和近战攻击。窗口记录步兵首次进入射程的时刻、两组当前发箭数之差，以及按发射顺序对齐后同一发箭的最大延迟。空格暂停、`N` 单步、`S` 半速、`R` 重播均可用于同步观察。

### 连续坐标的窄口让行

双击 `Clearance Lab.cmd`，或在移动实验中按 **9**。两个走廊同宽 1.00，弓箭手和步兵的身体直径都是 0.68。步兵靠近时，弓箭手尝试往凹位里让到最深处，白色虚线量出身体外缘与对面墙之间的空隙。左边最终留出 0.50，右边留出 0.90。

按空格暂停，再按 **C**，可在同一瞬间切换身体视图与圆心视图。后者用绿色显示步兵圆心可走的区域，用红色标出弓箭手挡住的部分。深凹位出现连续通道时，白线显示接下来要走的路径。这个实验在浮点坐标中检查圆形身体沿整段移动会不会碰墙或互相穿过，集中展示直走廊的几何通行条件。

### 错位墙上的 BFS 与 Theta* 对照

双击便携包中的 `Route Lab.cmd`，或在移动实验里按 **0**。两边各用同一个步兵的副本，从 `(1,8)` 走到 `(14,1)`。地图、半径、速度和 60 Hz 步长相同。左边每到一个路点，都按正式对局的四邻 BFS 和直线简化规则选下一个路点。右边用格心版 Basic Theta* 搜索，扩展邻格时就尝试从父节点直接连过去。两种算法都用半径 0.34 格的身体检查整段净空。

实验从暂停开始。金色虚线为规划路线，青色实线为已经走过的轨迹，淡紫线叠加另一种算法从分歧处开始的规划。两侧分别显示全程规划长度与累计实走距离，单位为格。大珊瑚色圆圈标出共同路线结束的位置，小圈标出各自接下来的路点。按 **T** 推进到任意一侧到达下一个路点并暂停，空格播放或暂停，**N** 单步，**S** 半速，**R** 从头播放。

### 圆形士兵贴墙角

双击便携包中的 `Corner Lab.cmd`。左侧是格心 Theta*，右侧沿左侧选好的通道收紧拐角。每遇到一个合适的凸墙角，程序按身体半径求进出切线，在两者之间用一小段圆弧的外切折线转身。每段都用士兵的实际半径检查净空。金点标出进入和离开弯道的位置。按 **Z** 放大右上方墙角，按 **T** 从当前时刻推进到两侧中最先到达的下一个路点或切点，适合观察身体边缘与墙角之间的距离。

按 **C** 或点击 **Mode** 依次切换格点算法对照、普通士兵贴角（直径 0.68 格）、大士兵贴角（直径 1.30 格）、大士兵遇一格窄口、三角通道 r-funnel 对照。窄口模式会显示无可通行路线，士兵留在起点。贴角属于局部缩短路线，能找到哪些通道仍取决于前面的格心搜索。

### 沿 Theta* 通道观察 r-funnel

双击便携包中的 `Funnel Lab.cmd`。实验对错位墙的可走区域做三角剖分，用直径 1.30 格士兵的原始 Theta* 折线逐段追踪它穿过的三角形。左图的 T1 到 T8 按经过顺序编号。按 **← / →** 或点击 **Gate** 两侧的按钮切换共享边，蓝线是当前边，金圈和青点分别标出 Theta* 和 r-funnel 穿过它的位置。按一次 **←** 即可从第一条边回到最后一条。

金色虚线显示 Theta*，青色实线显示 r-funnel。两条路线按相同顺序经过 7 条边。右图放大最后一堵墙，空心青圈显示士兵出弯时的身体。按 **Z** 再放大，**T** 推进到下一处转折，空格播放。r-funnel 根据各道公共边的左右端点和身体半径更新切线。圆弧由外切短折线近似并逐段检查净空。这个实验使用错位墙的单一可走多边形，用于观察通道内的路线。

### 墙角 A 的避让与重新接路

在便携包中双击 `Rejoin Lab.cmd`。直径 1.30 格的士兵沿半径漏斗路线前进，另一名友军走到 A 出口，停两秒后离开。白色虚线显示初始规划，青色轨迹记录实际移动，紫线从实际位置接向剩余公共边。右侧近景里，黄色虚箭头是期望速度，青色实箭头是避让层选出的速度。按 **T** 依次停在关键事件，**Z** 放大路口，空格播放，**N** 单步。

两名士兵使用与正式对局相同的速度采样和整步碰撞检查。实验按实际移动追踪已穿过的公共边。连续几个时间步恢复期望速度、两人间距拉开后，如果偏离旧路线超过 0.18 格，就从实际位置对剩余通道重跑半径漏斗。这里的阈值和友军行程是实验参数。

### Windows 对战便携版

Windows 发行目标为 **Windows 10 / 11 x64 便携 ZIP**。版本发布后，可从 [GitHub Releases](https://github.com/starskyer/soldier-skirmish/releases) 下载 `soldier-skirmish-<版本>-windows-x64.zip`，完整解压后运行 `soldier-skirmish.exe`，无需安装 Visual Studio、MSYS2 或 SDL。请保留同目录 DLL 与 `assets/`；GitHub 的 Source code 下载项只含源码。

发行包附带无窗口模拟程序、依赖许可证、构建信息与 SHA256 校验值，使用说明见 [便携版说明](docs/PORTABLE.md)。正式发布前的测试包由 Actions 的 `windows-x64-portable` 产物提供；首次发行前可能尚无公开 Release。

## 构建

构建需要 C++17、CMake ≥ 3.21、GEOS ≥ 3.11 以及 SDL2、SDL2_image、SDL2_ttf 的开发包。

克隆仓库，以下构建命令均在项目根目录执行：

```bash
git clone https://github.com/starskyer/soldier-skirmish.git
cd soldier-skirmish
```

### Windows：MSYS2 UCRT64 + GCC

安装 [MSYS2](https://www.msys2.org/)，打开 **UCRT64** 终端。按照官方说明更新系统后安装：

```bash
pacman -S --needed mingw-w64-ucrt-x86_64-gcc mingw-w64-ucrt-x86_64-cmake mingw-w64-ucrt-x86_64-ninja mingw-w64-ucrt-x86_64-SDL2 mingw-w64-ucrt-x86_64-SDL2_image mingw-w64-ucrt-x86_64-SDL2_ttf mingw-w64-ucrt-x86_64-geos
cmake -S . -B build-ucrt -G Ninja -DCMAKE_BUILD_TYPE=Debug
cmake --build build-ucrt
ctest --test-dir build-ucrt --output-on-failure
./build-ucrt/soldier-skirmish.exe
```

程序在 UCRT64 终端中启动，以便找到包管理器安装的间接依赖 DLL。CMake 会复制直接依赖 DLL；独立发行包还需收集间接依赖。MSVC 的 `.lib` 与 MSYS2 开发包应分别使用，不混用工具链。

日常调试和打包可使用 [构建与发布指南](docs/RELEASING.md)中的完整开发包列表及 PowerShell 入口：

```powershell
powershell -ExecutionPolicy Bypass -File tools/build-windows.ps1 -Msys2Root C:\msys64 -Run
powershell -ExecutionPolicy Bypass -File tools/build-windows.ps1 -Msys2Root C:\msys64 -Configuration Release -Package
```

默认执行 Debug 构建及测试，`-Run` 随后启动游戏。Release 加 `-Package` 会更新 `dist/current/` 中同版本的便携 ZIP 和校验文件。日常试玩使用当前包，需复现历史差异的版本保存在 `dist/milestones/`。

参考：[MSYS2 环境选择](https://www.msys2.org/docs/environments/)、[SDL2](https://packages.msys2.org/packages/mingw-w64-ucrt-x86_64-SDL2)、[SDL2_image](https://packages.msys2.org/packages/mingw-w64-ucrt-x86_64-SDL2_image)、[SDL2_ttf](https://packages.msys2.org/packages/mingw-w64-ucrt-x86_64-SDL2_ttf)。

### Ubuntu / Debian

```bash
sudo apt-get update
sudo apt-get install g++ cmake ninja-build libsdl2-dev libsdl2-image-dev libsdl2-ttf-dev libgeos-dev
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug
cmake --build build
ctest --test-dir build --output-on-failure
./build/soldier-skirmish
```

实际游戏需要图形桌面。`ctest` 的 SDL 启动检查使用 dummy 视频驱动，检查初始画面、短时模拟、暂停画面和退出；所有模拟均在调用线程执行。

Clang 和 MSVC 命令行工具链需要配置与其架构匹配的 SDL2 CMake 包。多配置生成器使用 `--config Debug` / `-C Debug`；不同编译器使用独立构建目录。

### 仅构建无窗口模拟

无窗口模式使用 C++17、CMake 和 GEOS。构建命令如下。

```bash
cmake -S . -B build-core -G Ninja -DSKIRMISH_BUILD_GAME=OFF -DCMAKE_BUILD_TYPE=Debug
cmake --build build-core
ctest --test-dir build-core --output-on-failure
./build-core/soldier-skirmish-sim --seed 1 --ticks 18000 --require-finished
```

`--ticks` 是模拟步数上限，60 步对应一秒模拟时间；`--require-finished` 要求在上限内产生胜负或平局，否则返回退出码 2。输出包含结果、步数、基地生命值及用于回归比较的状态指纹，不会为通过测试而强行判胜。指纹不是跨版本稳定的数据格式。

## 配置与资源

`assets/map.txt` 首行为总格数，之后每行对应地图的一行；`0` 为可通行地面，非零数字为障碍物。

`assets/base.txt` 有两组数据，每组为队伍编号、基地中心格下标、出兵格下标，下标从 0 开始按行排列。兵种数值、出兵周期和窗口尺寸在 `src/globalParameters.h` 中配置。

构建会把 `assets/` 复制到可执行文件旁。程序从可执行文件所在目录查找资源，也可通过 `--assets` 指定其他资源目录。

## 检查

```bash
./build/soldier-skirmish --check-assets
./build/soldier-skirmish --smoke-test
./build/soldier-skirmish-sim --seed 42 --ticks 18000 --require-finished
./build/soldier-skirmish --assets /path/to/assets --check-assets
python3 tools/audit_project.py
```

Windows 使用对应构建目录和 `.exe` 后缀。

- `--check-assets`：验证所需文件及地图、基地数据。
- `--smoke-test`：验证 SDL 初始化、PNG 解码、字体加载、初始绘制和资源释放，然后退出。
- `--seed N`：指定对局种子，控制出兵和同等待时间的争格裁决；普通窗口启动默认随机生成，无窗口、smoke 检查与固定弹体演示默认使用 1。显式种子（含 0）始终优先。
- `tools/audit_project.py`：检查本地头文件引用、编译文件清单及资源完整性，不依赖第三方 Python 包。

[GitHub Actions](https://github.com/starskyer/soldier-skirmish/actions) 在 Windows / Linux 上执行核心回归、三组种子的有界完整对局、资源和 SDL 启动检查；Linux 另用 AddressSanitizer、UndefinedBehaviorSanitizer 和泄漏检测检查无窗口核心。这些检查不替代人工交互、所有地图的终局保证或长期压力测试。

Windows 分别构建 Debug 和 Release；Release 额外打包并在清除开发工具 PATH 后验证解压产物。版本标签与 CMake 项目版本一致且全部检查通过后，工作流创建附带 ZIP 与校验文件的 Release 草稿，核对后再发布。流程见 [构建、调试与发布](docs/RELEASING.md)。

`gui-input` 回归将窗口坐标的鼠标事件送入 SDL 事件队列，覆盖四种窗口尺寸下的三个按钮、菜单空白与右键，检查逻辑画布缩放和 letterbox 的点击映射。

`gui-render-scaling` 在六种输出尺寸下回读图像，检查水平／竖直线与弹体的可见面积，覆盖缩小、1.5 倍放大和留边比例。Windows 窗口启用 DPI 感知，弹体和线条按实际渲染像素保留最小尺寸。

## 目录结构

```text
src/                    模拟核心、动作结算、界面及启动资源校验
assets/                 地图、基地配置、图片、字体和字体许可证
docs/                   课程项目类图等长期项目文档
tests/                  状态一致性、动作结算与生命周期回归
tools/                  静态文件检查、Windows 构建与便携打包
.github/workflows/      跨平台检查、Windows 打包与 Release 草稿
CMakeLists.txt          独立于 IDE 的构建与安装入口
CMakePresets.json       核心 Debug、Windows Debug / Release 预设
```

原始课程类图保留在 [项目类图](docs/original-class-diagram.png)，用于记录课程版本；当前执行结构与规则以 [模拟设计](docs/SIMULATION_DESIGN.md) 为准。

## TODO 与改进方向

`v0.1.0-baseline` 对应提交 `3170aa7`，包含 CMake 迁移、资源校验及已完成的基础修复；Windows / Linux 构建与无窗口启动检查均已通过。该标记用于固定后续改进前的版本，原始课程项目完成时间仍为 2024 年 1 月。

### 历史问题清理

- [x] **状态一致性与同步**：以 60Hz 整数 tick 推进，在共同快照上规划动作，统一结算；移除共享状态线程及锁。
- [x] **移动与攻击校验**：单位 ID 与格子分离，复核行动起点、目标身份、敌我关系、射程及冷却，禁止占格覆盖和死亡后移动。
- [x] **对局生命周期**：开始、暂停、结束和退出由主循环管理，移除忙等待及 detached 线程。
- [x] **对象与资源管理**：单位和基地按值持有，SDL 资源由 RAII 管理，初始化失败可清理已创建资源。
- [x] **初始状态与寻路边界**：在首帧前计算视野；无路时等待后重新规划，不进入无界随机重选循环。
- [x] **可复现检查**：固定种子、逐步状态约束、核心回归场景及独立无窗口对局入口。

### 已完成的规则与展示

- [x] 默认开启基地反击，保留伤害 50、中心射程 4，采用一秒冷却和最近目标优先。
- [x] 格子对照实验中，争格时等待更久者优先，同等待时间使用种子裁决；有效伤害同时结算，允许同归于尽与双方基地同时摧毁的平局。
- [x] 窗口适配、显示插值、暂停/恢复及可响应关闭的结果显示。
- [x] 红蓝追踪弹体、命中 tick 批量结算、射手死亡后弹体继续飞行，以及独立尸体记录和后续来弹命中表现。
- [x] 士兵的连续战斗位置；索敌、射程与弹体命中共用逻辑位置，渲染做帧间插值。

便携包可双击 `Combat Demo.cmd` 试玩弹体与尸体场景；源码构建后运行 `soldier-skirmish --combat-demo`。演示位置、操作与规则见 [弹体与死亡记录](docs/COMBAT.md)。

### 后续待办

按变更类型归类；先固定现有行为，再分别推进性能优化和玩法调整。

功能增补前优先完善构建、调试、便携分发和版本发布流程，见下方 `chore`。

#### feat · 功能与规则

- [x] 个人视野发现敌兵，队友和基地可接力维持已有追击；用连续坐标判定目标是否可见、可追或可攻击。见[战斗规则](docs/COMBAT.md)。
- [x] 保持当前敌兵目标，追击时遇到当拍可以攻击的敌兵可换目标，失去目标后重新索敌或恢复攻打基地。
- [x] 使用欧氏距离统一视野、索敌、追击上限和攻击射程，攻击基地时按距其方形占地的最近距离规划站位。
- [ ] 评估地形遮挡对视野的影响。
- [ ] 支持可配置的目标优先级，处理可见但长期无法到达的目标。
- [x] 在独立实验中，以圆形体积和连续坐标演示单兵避让、共同目标移动与两组交换目的地。
- [x] 将连续移动接入对战，处理地形、攻击站位与移动中的碰撞。
- [x] 接入圆形身体碰撞时同步更新正式对战的士兵图标：圆的外缘对应实际碰撞半径，红蓝色区分阵营，中心图案区分步兵、弓箭手和攻城炮。
- [ ] 根据弹体演示反馈调整弹速、命中反馈与攻击行动间隔，评估在途伤害参与火力分配的策略。
- [ ] 探索群体局部避让、排队、友军换位与窄路通行规则。
- [ ] 评估路线平滑与 NavMesh 导航表示，比较其与现有格子地图的适用性。
- [ ] 增加局内重开与模拟速度调节。

#### refactor · 结构重构

- [ ] 拆分候选查询、目标筛选与保持、行为决策和意图生成，保留共同快照与统一结算。
- [x] 分离导航预占、单位实际连续位置和插值显示位置。
- [ ] 抽象导航查询，为共享寻路和任意角度路线保留清晰接口。

#### perf · 性能优化

- [ ] 引入面向共同目标的反向距离场／流场，按基地及攻击范围复用导航结果。
- [ ] 合并重复索敌查询，利用占用网格或空间分区减少全体单位扫描。
- [ ] 评估目标重选频率与视野按变化更新，保持攻击合法性检查及时有效。
- [ ] 对照 BFS、A* 与共享流场，记录耗时、展开数、重算次数、等待时间和通道通过量。

#### test · 行为与回归

- [ ] 补充范围边界、遮挡、目标优先级、目标保持及失效场景，验证重构前后行为。
- [ ] 扩展多地图、多种子与长期拥堵测试，评估基地反击平衡及群体通行表现。
- [ ] 扩展 GUI 操作回归；连续移动原型覆盖墙角净空、途中碰撞与窄路会车。

#### docs · 设计记录

- [ ] 同步范围度量、感知权限、目标选择和移动规则，记录各方案的实验结论。

#### chore · 实验维护

- [x] 提供 Windows Debug / Release 构建入口、便携打包校验与版本标签触发的 Release 草稿流程。
- [ ] 首次发行前完成真实桌面交互与另一台干净 Windows 电脑的便携运行验证，核对草稿后发布。
- [ ] 整理可复用的实验地图、固定种子及运行命令，按需维护无窗口实验与 CI 入口。

基线保留历史行为与风险。当前版本已清理上述实现问题，但窄口缺少净空时，双方仍可能长时间僵持；有界对局测试只覆盖选定地图与种子，不保证任意配置都能结束。

实际结算阶段、插值边界和待定事项见 [模拟设计](docs/SIMULATION_DESIGN.md)。已完成事项与后续研究方向分别记录。

## 素材与第三方依赖

游戏代码及七张兵种、基地图片为原创内容。字体使用 [Noto Sans](https://github.com/google/fonts/tree/main/ofl/notosans)，按 [SIL OFL 1.1](assets/font/OFL.txt) 分发。SDL 依赖、字体来源及许可说明见 [第三方声明](THIRD_PARTY_NOTICES.md)。
