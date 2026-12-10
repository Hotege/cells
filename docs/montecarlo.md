# 蒙特卡洛模拟架构

在现有核心库之上有一个独立的模拟层 `cells_mc`，用于批量对局、走法评估、随机棋盘统计和电脑对手。核心库不依赖它，可用 `-DCELLS_BUILD_MONTECARLO=OFF` 整体关闭（此时两个界面都没有电脑对手）。

## 分层

```text
apps/cells_sim.cpp            命令行前端：对局、走法评估、棋盘统计、搜索最佳走法
apps/cells_cli.cpp            终端界面 ─────────────────┐
apps/cells_win32.cpp          图形界面 → opponent.hpp ─┴→ computer_player.hpp
        │
search.hpp / .cpp             搜索层：在时限或次数预算内选一步棋
experiments.hpp / .cpp        实验层：对局胜率 · 走法评估 · 随机棋盘集合
        │
        ├── engine.hpp        并行引擎：分块调度、按序归并、提前停止（与游戏无关）
        ├── policy.hpp/.cpp   策略层：random · greedy · flat Monte Carlo · search
        ├── playout.hpp/.cpp  状态层：只读 Topology + 轻量可复制的 PlayoutState
        ├── statistics.hpp    可归并的估计量：均值/方差、比例（Wilson 区间）
        └── random.hpp        可移植随机数：SplitMix64 + xoshiro256**
        │
cells_core                    原有核心库（仅通过 include/cells/core.hpp 使用）
```

头文件位于 `include/cells/mc/`，实现位于 `src/mc/`，命名空间为 `cells::mc`。

## 可复现性

同样的主种子、试次数和分块大小，**线程数不影响结果**（浮点结果逐位一致），提前停止时也一样：

1. 第 `i` 个试次总是使用主种子派生出的第 `i` 条随机子流，与由哪个线程执行无关；
2. 试次按固定大小分块，每块有自己的累加器；
3. 块结果**严格按块号顺序**归并，停止规则也只在归并后按序判定；
4. 快线程最多领先最早未完成块 `4 × 线程数` 个块，缓存的内存有上界。

按时间限制的搜索例外：结果取决于机器速度。

模拟层的随机数不使用实现相关的标准库分布。但棋盘生成（`buildBoard`）使用了 `std::uniform_real_distribution` 等，所以**不同标准库**（libstdc++ / libc++ / MSVC）下同一个棋盘种子可能得到不同棋盘。

## 状态层

`cells::Game` 持有完整的 `Board`（站点、三角形、多边形），适合交互对局，不适合每个试次重建。模拟层改用：

- `Topology`：每条边分隔哪两个格子、每个格子有哪些边、值多少分。构造后只读，所有线程共享。没有可连接边的"死格"（开局即围合，分数 0，见 `Cell::dead()`）不属于任何一条边，整局都不会被触及，所以搜索和模拟不需要特殊处理；`totalScore` 因此就是这局能拿到的全部分数。
- `PlayoutState`：每格剩余边数、开放边集合、比分和行动方。可从开局构造，也可从进行中的 `cells::Game` 导入。`Topology` 的生命周期必须长于引用它的状态。
- 状态还增量维护两个子集：**可吃边**（现在走会封闭格子）和**安全边**（不封闭、也不让任何格子只差一条边）。每个格子在整局中只经过一次这两个阈值，所以 `greedy` 不必每步扫描整个棋盘，只有安全边用完后选择让分时才扫描。
- 用不到这两个子集的策略应让 `usesEdgeSets()` 返回 `false`，模拟时会关闭维护。默认返回 `true`。

**这里重新实现了一遍规则。** 修改 `src/game.cpp` 中的规则时必须同步修改 `src/mc/playout.cpp`；`testPlayoutMatchesGame` 会让两套实现逐步对拍，规则不一致时测试失败。

## 策略

| 名称 | 说明 |
| --- | --- |
| `random` | 在开放边中均匀随机选择。基线，也是最便宜的 rollout |
| `greedy` | 能封闭就封闭（取分最多）；否则走安全边；否则让出的即时分数最少 |
| `mc:N` | 扁平蒙特卡洛：每条开放边用随机策略模拟 N 局，取平均分差最大者 |
| `mc-greedy:N` | 同上，但模拟时双方使用 `greedy` |
| `search:N` | 下节的搜索，每步总共 N 次 `greedy` rollout |

策略对象在线程间共享，必须是只读的，随机性只能来自传入的 `Rng`。

## 搜索（电脑对手的接口）

`searchMove` 用**逐轮淘汰**（sequential halving）分配模拟次数：每一轮给所有存活的边同样多的 rollout，然后淘汰较差的一半，剩余预算集中到有希望的走法上。同一次重复中各候选边使用相同的随机流。

```cpp
#include "cells/mc/search.hpp"

std::atomic<bool> cancel{false};          // 其他线程置 true 即可中止
cells::mc::SearchOptions options;
options.timeLimit = std::chrono::milliseconds(1000);
options.cancel = &cancel;                 // 可选
const cells::mc::SearchResult result = cells::mc::searchMove(game, options);
if (result.edgeId >= 0) {
    game.play(result.edgeId);
}
```

- `timeLimit` 和 `maxRollouts` 至少设置一个。只设 `maxRollouts` 时结果可复现。
- 只设次数时，每轮每个候选边至少模拟一次，所以极小的预算会被超出。
- 时限最多超出约一半（很短的时限为 100 ms）；取消在进行中的模拟走几步之内生效。被打断的那次重复整个丢弃，因此各候选边的样本数始终一致。
- 如果连“每条边模拟一次”都没完成（棋盘极大，或很早就取消），`rollouts == 0`，`edgeId` 是贪心规则的选择。
- `result.moves` 按“存活轮数优先、其次平均分差”排序。靠后的边样本少，数值更粗。
- 开始前就已取消时返回 `edgeId = -1`。
- 调用是阻塞的。图形界面可直接用下节的后台封装。

## 后台电脑对手（`apps/opponent.hpp`）

不含任何窗口系统代码，因此能在无窗口环境测试。

- `BackgroundMover`：在工作线程上用 `ComputerPlayer` 选一步棋。线程只接触自己复制的 `Game`；`cancel()` 置取消标志并等线程结束；决定最早在 `minDuration` 之后交出。就绪回调在工作线程上执行，只能“投递”通知（Win32 用 `PostMessageW`），不能同步等待界面线程。
- `Opponent`：记录电脑执哪方、难度和思考时间，应用走法，并保存电脑最近一个回合走过的边。界面的约定很简单：任何不是电脑做出的局面改动之前先 `stop()`，之后 `resume(game)`；收到唤醒时调用 `update(game)`，再 `resume(game)`。局面对不上的过期结果会被丢弃。

Win32 界面的用法见 [README](../README.md#在图形界面里和电脑对弈)。

## 命令行

建议用 Release 构建（单配置生成器默认不开优化）：

```bash
git submodule update --init
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build --output-on-failure
```

多配置生成器（Visual Studio）改用 `cmake --build build --config Release` 和 `ctest --test-dir build -C Release`。

### 人机对弈（`cells_cli`）

```bash
./build/cells_cli --width 400 --height 300 --ai 2 --think 1
```

电脑执 P2。输入 `edges` 查看可走的边，`play <边号>` 走子，`svg board.svg` 导出当前局面。

| 命令 / 参数 | 作用 |
| --- | --- |
| `--ai <1\|2>`、`ai <off\|1\|2>` | 电脑执哪一方 |
| `--level`、`level <random\|greedy\|search>` | 难度，默认 `search` |
| `--think`、`think <秒>` | 搜索时每步的时间上限，默认 1 秒 |
| `--threads` | 搜索线程数，默认全部 |
| `hint` | 为当前行动方给出建议和前 5 个候选 |
| `go [n]` | 让电脑替当前行动方走 n 步 |

搜索在时间之外还有一个次数上限（每条开放边 1000 次），残局时不会白白用满时间。

### 模拟与分析（`cells_sim`）

```bash
# 两种策略在同一块棋盘上对局；--swap-seats 让双方轮流先手
./build/cells_sim match --seed 12345 --a search:2000 --b greedy --swap-seats --trials 100

# A 的胜率 95% 区间收窄到 ±0.01 时提前停止
./build/cells_sim match --a greedy --b greedy --trials 100000 --target-ci 0.01

# 在时限内为某个局面选一步；--moves 按顺序重放实际走过的边
./build/cells_sim best --seed 12345 --moves 11,351,160 --think 2

# 把预算平均分给每条开放边，评估整个局面
./build/cells_sim moves --width 400 --height 300 --seed 7 --after 20 --rollout greedy --trials 4000

# 对大量随机棋盘做几何与胜负统计
./build/cells_sim boards --a greedy --b greedy --trials 2000
```

`cells_sim` 输出的边编号与 `cells_cli` 在同一棋盘参数下一致。完整参数见 `cells_sim --help`。

注意 `--seed`（棋盘种子，与其他工具一致）和 `--mc-seed`（模拟种子）是两个独立参数。

## 扩展：新增一个实验

引擎是只有头文件的模板，任何满足下面约定的类型都能并行运行：

```cpp
#include "cells/mc/engine.hpp"
#include "cells/mc/statistics.hpp"

// 估计单位正方形内随机点落在四分之一圆里的概率（π/4）。
struct PiExperiment {
    struct Accumulator {
        cells::mc::Proportion inside;
        void merge(const Accumulator& other) { inside.merge(other.inside); }
    };
    struct Workspace {}; // 每线程的临时内存

    Accumulator makeAccumulator() const { return {}; }
    Workspace makeWorkspace() const { return {}; }
    void trial(std::uint64_t /*index*/, cells::mc::Rng& rng, Workspace&, Accumulator& out) const {
        const double x = rng.uniform();
        const double y = rng.uniform();
        out.inside.add(x * x + y * y < 1.0);
    }
};

cells::mc::RunOptions options;
options.trials = 1000000;
const auto result = cells::mc::run(PiExperiment{}, options);
// 4.0 * result.total.inside.estimate()
```

`run` 的第三个参数是可选的停止规则 `bool(const Accumulator&, std::uint64_t trials)`，也可用作进度回调。试次中抛出的异常会在调用线程重新抛出。

新增策略：继承 `cells::mc::Policy` 实现 `name()` 和 `choose()`；若要在命令行使用，再在 `makePolicy` 中注册。

## 测试

`tests/test_mc.cpp` 覆盖：

- 随机数参考值、有界整数均匀性、估计量归并；
- 引擎按序归并、多线程逐位一致、提前停止、异常传播；
- `PlayoutState` 与 `cells::Game` 逐步对拍，增量维护的边集合与从头分类一致；
- 在 9～13 条边的小棋盘上用动态规划求出随机对局的**精确解**，胜率、平均分差和每条边的价值估计都须落在 5 个标准误之内；
- 贪心策略只在最优类别中均匀选择；
- 搜索：按次数时跨线程一致、时限、跨线程取消、整局走子合法、胜过 `greedy`；
- 大棋盘上中途打断：时限与取消及时生效、样本数保持一致、来不及模拟时退回贪心；
- 实验结果跨线程一致。

`tests/test_opponent.cpp` 覆盖后台线程的交付、取消和最短间隔，电脑自对弈与对用户的整局流程，回合记录，以及过期结果的丢弃。

`cells_win32.exe --selftest` 另外在不创建窗口的情况下走一遍界面里的人机对弈逻辑。

## 实测参考

环境：2 核 Linux 云端虚拟机，GCC 13，Release。数字只用于了解量级。

### 速度

| 场景 | 结果 |
| --- | --- |
| 1000×700、seed 12345 棋盘（512 条边），random 对 random，10 万局，2 线程 | 约 0.34 s |
| 默认种子的 1000×700 棋盘（521 条边），greedy 对 greedy，10 万局 | 1 线程 3.7 s，2 线程约 2 s（增量维护前为 47.8 s / 24.6 s） |
| seed 12345 棋盘开局，`best --think 1` | 约 4.6～5.3 万次 rollout |

增量维护边集合让 `greedy` 快了一个量级以上，代价是纯随机模拟比之前慢约 15～25%。

时限与取消（1000×700、seed 12345，改变半径；时限 1 秒，2 线程）：

| 开放边数 | 搜索返回用时 | 完成的 rollout | 取消后返回 |
| --- | --- | --- | --- |
| 512 | 1.0 s | 约 4～5 万 | 0.3 ms |
| 2065 | 1.1 s | 约 3600～3900 | 0.3 ms |
| 5373 | 1.5 s | 0（退回贪心） | 0.5 ms |
| 24904 | 1.5 s | 0（退回贪心） | 2.8 ms |
| 136214 | 1.5 s | 0（退回贪心） | 24 ms |

### 棋力（均为程序对程序，双方轮换先手，注明除外）

| 场景 | 前者胜率（95% 区间） |
| --- | --- |
| 90 条边，每步 500 次：`search` 对平均分配，200 局 | 66.5%（60～73%） |
| 90 条边，每步 2000 次：`search` 对平均分配，200 局 | 57%（50～64%） |
| 185 条边，每步 5000 次：`search` 对平均分配，60 局 | 90%（80～95%） |
| 185 条边，`search:5000` 对 `greedy`，60 局 | 60 胜 |
| 90 条边，`mc:64` 对 `greedy`，400 局 | 0 胜 |
| 90 条边，`mc-greedy:64` 对 `greedy`，400 局 | 399 胜，约 82 s |
| seed 12345 的 512 条边棋盘，电脑对手（每步 0.2 s）对 `greedy`，4 局 | 4 胜 |
| 默认参数的 2000 块随机棋盘，`greedy` 对 `greedy`，固定座位 | 玩家 1 胜率 51.9%（49.7～54.0%） |

“平均分配”指与 `search` 每步总次数相同、但均分给所有开放边的扁平蒙特卡洛，由未收入仓库的临时程序测得。

## 解读结果时的注意事项

- **以上棋力都不代表对真人的水平。** 对手是程序，而且对 `greedy` 时，rollout 模型恰好就是对手本身。
- 随机 rollout 假设对手常常放过可以封闭的格子，因而低估送分的代价。
- 大棋盘开局时各边价值差距很小，一两秒内的排名基本是噪声；请看 `95% +-` 列。
- 搜索预算（`search:N` 的 N，或时限内能完成的次数）如果只有开放边数的几倍甚至更少，每条边只有零星样本，选择基本不可靠。
- 从大量带噪声的估计里挑最大值，榜首数值会系统性偏高。
- 95% 区间未对多重比较和提前停止做校正。

## 可能的后续方向

- 大棋盘上的搜索：只评估一部分候选边，或使用更便宜的 rollout；
- 树搜索（UCT / MCTS），注意封闭格子后同一方连续行动；
- 残局的链式策略（有意让出末尾几格以保持控制权）；
- CSV / JSON 输出。
