# 蒙特卡洛模拟架构

在现有核心库之上新增一个独立的模拟层 `cells_mc`，用于批量对局、走法评估和随机棋盘统计。核心库与各个 UI 不依赖它，可用 `-DCELLS_BUILD_MONTECARLO=OFF` 整体关闭。

## 分层

```text
apps/cells_sim.cpp            命令行前端：解析参数、组装实验、打印报告
        │
experiments.hpp / .cpp        实验层：对局胜率 · 走法评估 · 随机棋盘集合
        │
        ├── engine.hpp        并行引擎：分块调度、按序归并、提前停止（与游戏无关）
        ├── policy.hpp/.cpp   策略层：random · greedy · flat Monte Carlo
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

模拟层的随机数不使用实现相关的标准库分布。但棋盘生成（`buildBoard`）使用了 `std::uniform_real_distribution` 等，所以**不同标准库**（libstdc++ / libc++ / MSVC）下同一个棋盘种子可能得到不同棋盘。

## 状态层

`cells::Game` 持有完整的 `Board`（站点、三角形、多边形），适合交互对局，不适合每个试次重建。模拟层改用：

- `Topology`：每条边分隔哪两个格子、每个格子需要几条边、值多少分。构造后只读，所有线程共享。
- `PlayoutState`：每格剩余边数、开放边列表、比分和行动方。一步为 O(1)，复制开销小；可从开局构造，也可从进行中的 `cells::Game` 导入。`Topology` 的生命周期必须长于引用它的状态。

**这里重新实现了一遍规则。** 修改 `src/game.cpp` 中的规则时必须同步修改 `src/mc/playout.cpp`；`testPlayoutMatchesGame` 会让两套实现逐步对拍，规则不一致时测试失败。

## 策略

| 名称 | 说明 |
| --- | --- |
| `random` | 在开放边中均匀随机选择。基线，也是最便宜的 rollout |
| `greedy` | 能封闭就封闭（取分最多）；否则走不会让任何格子只差一条边的安全边；否则让出的即时分数最少 |
| `mc:N` | 扁平蒙特卡洛：每条开放边用随机策略模拟 N 局，取平均分差最大者 |
| `mc-greedy:N` | 同上，但模拟时双方使用 `greedy` |

策略对象在线程间共享，必须是只读的，随机性只能来自传入的 `Rng`。

## 命令行

建议用 Release 构建（单配置生成器默认不开优化）：

```bash
git submodule update --init
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build --output-on-failure
```

多配置生成器（Visual Studio）改用 `cmake --build build --config Release` 和 `ctest --test-dir build -C Release`。

```bash
# 两种策略在同一块棋盘上对局；--swap-seats 让双方轮流先手
./build/cells_sim match --seed 12345 --a greedy --b random --swap-seats --trials 20000

# A 的胜率 95% 区间收窄到 ±0.01 时提前停止
./build/cells_sim match --a greedy --b greedy --trials 100000 --target-ci 0.01

# 先随机走 20 步，再评估当前局面的每条开放边
./build/cells_sim moves --width 400 --height 300 --seed 7 --after 20 --rollout greedy --trials 4000

# 对大量随机棋盘做几何与胜负统计
./build/cells_sim boards --a greedy --b greedy --trials 2000
```

`moves` 输出的边编号与 `cells_cli` 在同一棋盘参数下一致。完整参数见 `cells_sim --help`。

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
- `PlayoutState` 与 `cells::Game` 逐步对拍；
- 在 9～13 条边的小棋盘上用动态规划求出随机对局的**精确解**，胜率、平均分差和每条边的价值估计都须落在 5 个标准误之内；
- 贪心策略的行为、策略强弱关系、实验结果跨线程一致。

## 实测参考

环境：2 核 Linux 云端虚拟机，GCC 13，Release。数字只用于了解量级。

| 场景 | 结果 |
| --- | --- |
| 1000×700、seed 12345 棋盘（512 条边），random 对 random，10 万局，2 线程 | 约 0.33 s |
| 默认种子的 1000×700 棋盘（521 条边），greedy 对 greedy，10 万局 | 1 线程 47.8 s，2 线程 24.6 s |
| 默认参数的 2000 块随机棋盘，greedy 对 greedy | 玩家 1 胜率 0.507，95% 区间 [0.485, 0.529] |
| 默认种子的 400×300 棋盘（90 条边），`mc:64` 对 `greedy`，400 局轮换先手 | `mc:64` 胜 0 局 |
| 同一棋盘，`mc-greedy:64` 对 `greedy`，400 局轮换先手 | `mc-greedy:64` 胜 400 局，约 313 s |

## 解读结果时的注意事项

- **rollout 策略决定扁平蒙特卡洛的强弱。** 随机 rollout 假设对手常常放过可以封闭的格子，因而低估送分的代价。
- `mc-greedy` 的模拟恰好就是对手 `greedy` 的行为模型，上表的胜率不能推广到其他对手。
- 默认大棋盘开局时各边价值差距很小，几百次 rollout 的排名基本是噪声；请看 `95% +-` 列。
- 从大量带噪声的估计里挑最大值，榜首数值会系统性偏高。
- 95% 区间未对多重比较和提前停止做校正。

## 可能的后续方向

- 树搜索（UCT / MCTS），复用 `PlayoutState` 与现有策略作为 rollout；
- `greedy` 增量维护候选边（目前每步扫描全部开放边，比 `random` 慢很多）；
- CSV / JSON 输出；
- 在 UI 中把 `FlatMonteCarloPolicy` 接成电脑对手。
