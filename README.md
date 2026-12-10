# Cells — 泊松盘 / Delaunay / Voronoi 连边占地游戏

一个把几何生成与游戏规则彻底分离的 C++17 项目：

- **核心库**（`cells_core`）：泊松盘采样、基于 [CDT](https://github.com/artem-ogre/CDT) 的 Delaunay 三角剖分、外心过滤、带矩形边界的 Voronoi 图、双人游戏状态机。
- **UI**：独立实现的 Win32 原生界面、终端界面，以及无窗口的 SVG 截图工具。UI 只通过 `include/cells/core.hpp` 与核心库交互（电脑对手另外使用模拟层）。
- **蒙特卡洛模拟层**（`cells_mc`）：可复现的多线程模拟引擎、走子策略、搜索与实验，提供图形界面和终端的人机对弈，以及命令行工具 `cells_sim`。见 [docs/montecarlo.md](docs/montecarlo.md)。

![对局后期](docs/board-late.png)

*截图由无窗口的 `cells_snapshot` 工具生成：[初始局面](docs/board-initial.png) · [对局后期](docs/board-late.png) · [终局](docs/board-final.png)。*

## 目录结构

```text
include/cells/core.hpp      核心库公开 API
src/poisson.cpp             Bridson 泊松盘采样
src/board.cpp               CDT Delaunay + 外心过滤 + 裁剪 Voronoi + 随机分数
src/game.cpp                双人连边/闭合格子/额外回合规则
include/cells/mc/           蒙特卡洛模拟层公开头文件（引擎、统计、策略、实验、搜索）
src/mc/                     蒙特卡洛模拟层实现
apps/cells_sim.cpp          蒙特卡洛模拟命令行工具
apps/cells_win32.cpp        Win32 图形界面（菜单栏、参数编辑、无窗口自检/预览）
apps/cells_cli.cpp          交互式终端界面
apps/cells_snapshot.cpp     无窗口 SVG 快照工具
apps/svg_export.hpp         共享的 SVG 渲染器（不属于核心库）
apps/computer_player.hpp    电脑对手：难度与思考时间（两个界面共用）
apps/opponent.hpp           图形界面的电脑对手：执子方、后台思考、取消（不含窗口代码）
tests/test_core.cpp         无窗口测试（含窄长棋盘回归用例）
tests/test_mc.cpp           模拟层测试（含小棋盘精确解对照）
tests/test_opponent.cpp     后台电脑对手测试
docs/montecarlo.md          模拟层架构说明
third_party/CDT             上游 CDT 提交 2a67cbd（MPL-2.0）
```

## 构建

要求：CMake ≥ 3.20、支持 C++17 的编译器。CDT 已经随仓库提供，不需要联网。

Windows（MinGW + Ninja 或 Visual Studio）：

```powershell
cmake -S . -B build -G Ninja
cmake --build build
```

Linux / macOS（默认不构建 Win32 UI）：

```bash
cmake -S . -B build
cmake --build build
```

可关闭不需要的目标：

```bash
cmake -S . -B build -DCELLS_BUILD_WIN32_UI=OFF -DCELLS_BUILD_TOOLS=OFF
```

## 运行

图形界面（Windows）：

```powershell
.\build\cells_win32.exe --width 1000 --height 700 --radius 48 --attempts 30 --max-score 9
```

操作：鼠标点击未连接的边；`R` / `F5` 新开一局；`C` 让电脑执玩家 2；`S` 导出 `cells_ui_snapshot.svg`；`Esc` 退出。

## 在图形界面里和电脑对弈

```powershell
.\build\cells_win32.exe --ai 2 --think 1
```

- **选择执子方**：点击右侧玩家卡片上的 `human` / `computer` 标签，或用菜单 **Computer**；`C` 开关电脑执 P2。两方都交给电脑时可以观战。
- **难度**：菜单 Computer → Random moves / Greedy rule / Monte Carlo search（默认），搜索可选每步最长 0.3 / 1 / 3 / 10 秒。
- 电脑在后台线程思考，窗口保持响应；轮到电脑时点击棋盘无效。换棋盘、改设置或打开参数面板会立即中止当前思考（关闭面板后重新开始）。
- 每步至少间隔约 0.35 秒，连续吃格能看清过程；电脑最近一个回合走的边标为紫色，状态栏给出本回合的边数和得分。
- 状态栏的 `est. margin` 是搜索对终局分差（电脑减对手）的估计，按双方贪心走子模拟得出，仅供参考。
- 棋盘非常大（默认 1 秒时大约几千条边以上）时来不及搜索，电脑会改用贪心规则并在状态栏说明。

| 参数 | 作用 |
| --- | --- |
| `--ai <1\|2\|both>` | 电脑执哪一方 |
| `--level <random\|greedy\|search>` | 难度 |
| `--think <秒>` | 搜索时每步的时间上限，0.001～3600 |
| `--threads <t>` | 搜索线程数，默认 0（全部） |

## 在界面里调整参数

窗口带菜单栏，`w`、`h`、`r`、`k`、`n` 都能在运行时改，不用重启：

- **Parameters → Edit parameters…**（快捷键 `P`）：右侧面板切换成参数编辑。`Tab` / `↑` / `↓` 切换字段，直接键入数字，`Enter` 应用，`Esc` 取消；也可以点击字段和 Apply / Cancel 按钮。应用后立刻用同样的 seed 重建棋盘，方便对比不同参数的效果。
- **Parameters → Reset to defaults**：恢复默认的 1000×700、r=48、k=30、n=9。
- **Game → New board**（`R`）：保留当前参数，换一个随机 seed。
- 输入会被校验：字段格式错误、`w`/`h` 超出 100–20000、`r` 超出 2–5000、`k` 超出 1–500、`n` 超出 1–999，或棋盘过密（采样网格过大）时，编辑面板会停在原地并用红字给出原因。

![参数面板](docs/ui-settings.png)

命令行参数仍然有效，只作为启动时的初值：

配色：已连接的边统一使用同一种中性色（不区分是谁连的）；格子的归属只由格子底色体现——浅红为玩家 1，浅蓝为玩家 2。唯一的例外是电脑最近一个回合走的边会暂时标成紫色。

参数也可使用短别名：`--w`、`--h`、`--r`、`--k`、`--n`、`--s`。

终端界面：

```powershell
.\build\cells_cli.exe --seed 12345
```

常用命令：`play <edge>`、`edges open`、`cells`、`auto [count]`、`svg out.svg`、`new [seed]`、`quit`。

人机对弈：加 `--ai 2` 让电脑执玩家 2（`--think <秒>` 控制每步思考时间，`--level random|greedy|search` 选难度）；对局中可用 `hint` 要建议。

无窗口检查界面逻辑（不会创建窗口）：

```powershell
# 参数解析 / 校验 / 面板布局 / 应用参数，以及一局人机对弈的完整链路
.\build\cells_win32.exe --selftest

# 把当前界面（含参数面板）画到位图，用于检查布局
.\build\cells_win32.exe --seed 12345 --preview ui.bmp --settings
```

无窗口自动跑完一局并导出 SVG：

```powershell
.\build\cells_snapshot.exe --seed 12345 --moves 10000 --output board.svg
```

## 蒙特卡洛模拟

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
./build/cells_cli --width 400 --height 300 --ai 2             # 终端人机对弈（图形界面见上文）
./build/cells_sim match  --a greedy --b random --swap-seats   # 策略对局胜率
./build/cells_sim best   --seed 12345 --moves 11,351 --think 2 # 为指定局面选一步
./build/cells_sim moves  --width 400 --height 300 --after 20  # 评估当前局面的每条边
./build/cells_sim boards --trials 2000                        # 随机棋盘集合统计
```

同样的种子、试次数和分块大小下，结果与线程数无关。分层设计、扩展方法和结果解读见 [docs/montecarlo.md](docs/montecarlo.md)。不需要时用 `-DCELLS_BUILD_MONTECARLO=OFF` 关闭（例如编译器缺少 `std::thread` 支持）。

## Android 版

`android/` 是手机版：界面用 Java 重写，棋盘、规则和电脑对手通过 JNI 复用本仓库的 C++ 代码。构建方式、功能和已知限制见 [android/README.md](android/README.md)；构建前需要 `git submodule update --init` 取出 CDT。

## 游戏规则

1. 每个 Voronoi 格子生成时获得一个 `[1, n]` 的均匀随机分数；没有任何可连接边的"死格"（见下文几何流程第 5 步）分数为 0，开局即围合，不属于任何一方。
2. 所有可连接的 Voronoi 内部边初始为未连接。
3. 玩家 1 先手，双方轮流连接一条未连接边。
4. 一条边连接后，检查它相邻的两个格子。若某个格子的**全部轮廓边**都已完成（可连接边已连接，墙与折叠的退化边天然算完成），该格子封闭，当前玩家获得它的分数。闭合格子是按格子多边形逐边判定的，和屏幕上看到的围合完全一致。
5. 只要本回合至少封闭了一个格子，当前玩家继续行动一次；即使同时封闭多个格子，也只额外获得一次行动。
6. 矩形边界是预先存在的墙，不是可连接边；边界格子由 Voronoi 内部边和矩形边共同围成。
7. 所有可连接边都被连接后游戏结束（此时每个格子必然都已封闭；除死格外都已计分），总分高者获胜，同分平局。

## 几何流程

1. **泊松盘采样**：Bridson 算法，网格加速；任意两点距离不小于 `r`，每个活跃点尝试 `k` 个候选点。
2. **Delaunay 三角剖分**：将采样点交给 CDT；调用 `eraseSuperTriangle()` 后得到点集的 Delaunay 三角剖分。
3. **外心过滤**：计算每个三角形的外心与外接圆半径；保留外心位于矩形内的三角形。`Board::triangles` 中同时保留被删除的三角形及其 `kept` 标记，便于检查和可视化。
4. **有界 Voronoi 图**：对每个站点，从矩形开始，依次用它与 Delaunay 邻居的垂直平分线做半平面裁剪，得到裁剪到矩形内的 Voronoi 格子。
   - 这一步与“连接保留三角形的外心”等价：被删除三角形的外心在矩形外，裁剪后不会成为任何有界格子的顶点；矩形边界替代了无界射线。
   - 裁剪过程中直接给每条新边打上“对偶站点”标签，边界边标记为墙；共享边不需要再用浮点坐标反推归属。
   - 相邻格子共享的同一条内部边被归一化成一个 `Edge`，并被两个格子同时引用。
5. **边的折叠（开局即标记为已连接）**：折叠成墙的边，两侧格子仍保留该段轮廓，**并按已连接边同样的样式绘制**，但不再需要连接它。有两条规则：
   - 近共线的站点三连会产生长度不足一个像素的 Voronoi 细边。这种边在屏幕上既看不见也点不中，却仍然要求"连接"，于是格子看上去已经围成、却永远拿不到分。短于 `minimumPlayableEdgeLength()`（`BoardOptions::minEdgeFraction · r`，默认 `0.12 · r`）的边因此折叠成墙。
   - 只剩一条可连接边的格子，一步就能围合，先手开局就能白拿。多见于角上：两条直角边本来就是墙，细边被折叠后只剩一条。这条边也折叠成墙，格子随之开局即围合，成为分数为 0 的死格。折叠会让对面的格子少一条边，若对面也因此只剩一条，就继续折叠，直到不再有只剩一条可连接边的格子。结果与处理顺序无关；唯一的例外是整块棋盘只剩一条可连接边时保留它，否则就没有游戏可玩。
6. **随机分数**：使用与几何生成分离的确定性随机流为每个格子打分；死格的分数记为 0（随机数照常抽取，其他格子的分数不受影响）。

## 核心库 API

```cpp
#include "cells/core.hpp"

cells::BoardOptions options;
options.width = 1000.0;
options.height = 700.0;
options.minDistance = 48.0;
options.attempts = 30;
options.maxScore = 9;
options.seed = 12345;

cells::Board board = cells::buildBoard(options);
cells::Game game(std::move(board));

cells::MoveResult result = game.play(0);
if (result.status == cells::MoveStatus::Ok) {
    // result.closedCells / result.pointsGained / result.extraTurn
}
```

关键保证：

- `Cell::polygon` 为逆时针有序多边形；矩形边界墙数量记录在 `borderEdgeCount`，折叠的退化边数量记录在 `collapsedEdgeCount`。
- `Cell::polygonEdgeIds` 与 `polygon` 一一对应：可连接边给出边 id，墙与折叠边为 `-1`；`Cell::isEnclosed()` 用它能精确判定格子是否围成。
- `Cell::edgeIds` 只包含可连接边，且每条可连接边不短于 `minimumPlayableEdgeLength()`；每条 `Edge` 连接两个不同格子。
- 任何格子的可连接边数不是 0 就是至少 2（整块棋盘只剩一条可连接边时除外），所以没有哪个格子能被第一步围合。可连接边数为 0 的死格开局即闭合、没有归属、`Cell::score` 为 0。是否为死格只由库回答（`Cell::dead()`，Android 经 JNI 的 `cellDead` 取得），各界面不自己推断，只负责画成灰色、不显示分数。
- `Board::totalScore()` 返回本局可争夺的总分（所有格子分数之和，死格为 0）；终局时双方得分之和等于它。各界面显示的"总分"都调用它。
- `Game` 拒绝越界边、重复连接和游戏结束后的操作，失败操作不改变状态。
- `Game::availableEdges()` 可直接用于提示或 AI。
- 所有几何与规则代码不依赖 Win32 或任何窗口系统。

## 测试

```powershell
ctest --test-dir build --output-on-failure
```

测试完全无窗口，覆盖：

- 泊松点是否在矩形内、最小间距、固定种子可复现；
- 外心过滤与保留标记是否一致；
- Voronoi 格子是否完整铺满矩形、边是否恰好被两个格子共享；
- 边界墙标记、极端长宽比与不同半径下的裁剪；
- 退化细边已被折叠、所有可连接边都足够长、且没有格子会因为看不见的边而无法计分；
- 没有格子能被第一步围合：角上、边上的单边格子，以及折叠带来的连锁，都已变成死格；极窄、极小的棋盘仍是可玩的游戏；
- 格子闭合状态与"沿多边形逐边判定"的参考模型完全一致；
- 每条边连接后计分、换手/额外回合、游戏终止和总分守恒；
- `validateBoardOptions`：默认参数合法，越界/非法值被拒绝，被接受参数都能建出可用棋盘；
- 非法操作不改变状态；
- 单站点退化棋盘不会崩溃。

模拟层与后台电脑对手另有 `cells_mc_tests`、`cells_opponent_tests`。

## 修复记录：边角格子"围成却不得分"

**现象**：极少数位于边角、看起来已经完全围合的格子，把周围所有看得见的边都连上之后依然不开、不计分。

**根因**：不是"边落在矩形外无法选中"。排查方式是对每块棋盘做模拟：只连接长度 ≥ 1 屏幕像素的边，然后看还有哪些格子没闭合。结果每块棋盘都有 2～15 个格子残留，而且它们剩余的未连接边都是**长度不足一个像素的退化细边**。

这类细边来自近共线的站点三连（泊松盘采样很常见，在矩形边界附近尤其多）：它们对应的两个 Voronoi 顶点几乎重合，边长为 0.01～1.7 个世界单位，画在屏幕上是 0 像素，点也点不中；但规则要求"所有可连接边都连上"，于是格子永远差这一条看不见的边。

**修复**（"折叠"= 当作墙，不是"默认被某个玩家连上"）：

1. 构建棋盘时把短于 `minimumPlayableEdgeLength()`（= `minEdgeFraction · r`，默认 `0.12 · r` = 5.76 世界单位，约 3～4 屏幕像素）的边**折叠成墙**（`collapseDegenerateEdges`）。它们不再属于可连接边集合（不在 `Board::edges`、不在 `Cell::edgeIds`、不属于任何玩家），但仍然保留在格子轮廓里，并通过 `Board::collapsedSegments` 交给 UI，按"已连接边"的样式绘制。（阈值是库的选项 `BoardOptions::minEdgeFraction`（范围 0～1，越界由 `validateBoardOptions` 拒绝），所有平台共用同一份实现，只有传入的值不同：手指操作的界面点不中太短的边，需要比鼠标界面更大的值，例如 `0.35`（Android 版用的就是它）。这一版曾保证每个格子至少保留一条可连接边；后来发现这会让角上的格子只差一步就能被先手拿走，见下一节，该保证已被取代。）
2. 闭合判定改为**沿格子多边形逐边检查**（`Cell::polygonEdgeIds` + `Game::cellEnclosed`），与屏幕上看到的围合完全一致，不再依赖任何计数器。
3. 游戏只在"所有可连接边都连上"时结束，此时每个格子必然已闭合、每份分数必然被领取一次。
4. UI 侧对短于 10 px 的边额外画一个方形标记（SVG 与 Win32 同步），任何仍存在的短边都能看见、能点中。

**回归测试**（`testSliverEdgesCannotBlockScoring`）：以"玩家只能连看得见的边"为模型，要求每块棋盘都不留未闭合格子；关掉修复后该测试立即失败（6/6 棋盘、57 条细边）。

## 修复记录：只差一条边的格子，先手一步成区

**现象**：有些角上的格子只要连一条边，就能和两条直角边围成区域，先手第一步就能拿分。

**根因**：角格有两条边本来就是墙。细边折叠成墙后，它可能只剩一条可连接边（上一节的"至少保留一条"保证正是把它留了下来）；少数情况下角上本来就只有一条平分线。统计 1 万块棋盘：桌面默认（`0.12 · r`）约 5% 的棋盘有这样的角格，Android 的 `0.35 · r` 约 21%；出现时先手开局平均白拿约 5 分。同样的事也会发生在边上，只是极罕见：站点贴墙的细长格，两端的斜边都刚好略短于阈值，在约 1370 万个边上格子里找到 4 个。

**修复**：这条边和细边一样，开局即标记为已连接并折叠成墙，格子随之开局即围合，成为分数为 0 的死格。标记会让对面的格子少一条边，若对面也只剩一条，就继续标，直到不再有这样的格子（`collapseDegenerateEdges`）。极窄、极小的棋盘上整串格子会接连变成死格；整块棋盘只剩一条可连接边时保留它。"是否为死格"由库回答（`Cell::dead()`），各界面都只据此把它画成灰色、不显示分数，不自己推断。

- 受影响的棋盘只是多了被标记的边：格子的形状、数量和其他格子的分数不变；没有这类格子的棋盘逐字节不变。
- 死格在两个界面（Win32、Android）和 SVG 导出里画成灰色、不显示分数；状态栏的"已围成 x / y 格"把它们算作已围成。
- 死格的分数拿不到，所以一局的总分比以前少；每块棋盘平均约 0.05（桌面默认）～0.23（Android）个死格。
- 旧存档按种子重放，棋盘变了就对不上指纹，只是不再恢复。

**回归测试**：`testNoCellClosesOnTheFirstMove`（默认与 `0.35` 两种阈值、多种尺寸各 200 个种子，并逐条边验证第一步不会围合任何格子）、`testNarrowAndTinyBoards`（连锁与极端棋盘）；这些测试在旧代码上都会失败。另有 `testSingleEdgeCascadeAndSides`（阈值 `0.35` 下边上单边格子与连锁的固定种子）和 `testMinEdgeFraction`（阈值选项本身：默认值、越大折叠越多、保留下来的边都不短于阈值）；`testPlayoutWithDeadCells`（模拟层在含死格的棋盘上与规则一致，含 `0.35` 阈值的手机棋盘）。

## 第三方

Delaunay 三角剖分使用 [artem-ogre/CDT](https://github.com/artem-ogre/CDT)，按上游 MPL-2.0 许可使用。其完整源码与许可证位于 `third_party/CDT`。
