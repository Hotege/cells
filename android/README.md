# Cells for Android

手机版的 Cells：棋盘生成、规则和电脑对手用的就是仓库里的 C++ 代码（`cells_core` 与 `cells_mc`，未作任何修改），只有界面是新写的。

- 点一条边把它连上；围成格子得分并继续行动，规则与桌面版完全一致。
- 捏合缩放、拖动平移。边挨得太近、一指点不准时，第一次点击只标出最可能的那条（橙色），再点一次才连上；"更多"菜单里可以改成每步都二次确认。
- 四种对局方式（底部"对手"按钮）：人机对弈（你先手或电脑先手）、**双人对弈**（两个人在同一台设备上轮流点，界面会提示轮到谁）、电脑对电脑（观战）。也可以点玩家卡片上的"真人 / 电脑"标签直接切换那个座位。
- 电脑对手：随机 / 贪心 / 蒙特卡洛搜索，每步思考 0.3 / 1 / 3 / 10 秒；双人对弈时这些设置灰掉。电脑只在应用显示、且没有对话框打开时思考。
- 未连接的边画成虚线（太短放不下两段的画实线），已连接的边是实线。刚连上的那一条（不论谁走的，电脑连走时只算最后一步）用带白边的亮绿色标出；点选待确认的边是橙色。
- 棋盘参数（w、h、r、k、n）可调，带小/中/大预设；按屏幕方向自动选横竖版尺寸。改参数沿用当前种子，方便对比。
- 太短、手指点不中的边在建棋盘时就当作已连接的墙：长度阈值是 `0.35 · r`（桌面版默认 `0.12 · r`）。整块棋盘显示在手机上时，大预设最短的边约 8dp，中预设约 12dp，约 15% 的边因此变成墙（原来约 5%）。要调整改 `app/src/main/cpp/session.hpp` 里的 `kMinEdgeFraction`；改动后旧存档的校验会失败，只是不再恢复，不会出错。
- 折叠后只剩一条可连边的格子（多在角上，约每五块棋盘有一个）一步就能围合，先手会白拿，所以这条边也开局标记为已连接，格子成为灰色的"死格"：开局即围合，不显示分数，谁也拿不到。标记可能连锁到邻格，直到没有格子只剩一条边为止。是否为死格由 C++ 库回答（`Cell::dead()`，经 JNI 的 `cellDead` 取得），界面不自己推断。
- 对局自动保存，下次打开接着走（保存的是种子、参数和走法序列，恢复时会校验棋盘是否一致）。
- 可导出当前局面为 SVG；界面有中文和英文。
- 不需要任何权限，没有联网代码，没有第三方运行时依赖（不使用 androidx）。

## 构建

需要：JDK 17 或更新、Android SDK（平台 36）、NDK `28.2.13676358`、CMake `3.22.1`。后三项由 Android Studio 的 SDK Manager 安装；命令行构建时 Gradle 也会在许可已接受的情况下自动下载。

CDT 是 git 子模块，先取出来：

```bash
git submodule update --init
```

然后任选其一：

- 用 Android Studio 打开 `android/` 目录，运行 `app`。
- 命令行：

  ```bash
  cd android
  ./gradlew assembleDebug        # 生成 app/build/outputs/apk/debug/app-debug.apk
  ./gradlew testDebugUnitTest    # JVM 单元测试
  ```

APK 包含 `arm64-v8a`、`armeabi-v7a`、`x86_64` 三种 ABI，`minSdk 24`（Android 7.0），`targetSdk 36`。默认只有 debug 签名的包；发布需要自己配置 release 签名。

仓库里的 `.github/workflows/android.yml` 在 GitHub Actions 上跑同样的步骤，并把 debug APK 作为构建产物上传。

> **状态说明**：`.github/workflows/android.yml` 在 GitHub Actions 上的第一次运行已经成功：Gradle 9.6 / AGP 9.5.3 / NDK 28 构建出三种 ABI 的 debug APK，桌面集成测试和 JVM 单元测试都通过。**还没有在真机或模拟器上跑过**：界面的实际外观、触摸手感、边到边显示的边距都没人看过，第一次安装后请重点看这些。

## 没有 Android SDK 时能做的测试

```bash
android/hosttest/run.sh            # 需要 JDK 17+、CMake 和 C++17 编译器
```

它在桌面 JVM 上加载同一份 JNI 库（`-Xcheck:jni` 开启，出现任何 JNI 警告即失败），逐项检查：各种尺寸的棋盘能建出来、玩一局的走法与状态一致、电脑能走子且会赢过乱走的玩家、保存/恢复、暂停与恢复、400 个会话反复创建销毁（检查全局引用不泄漏）。

`testDebugUnitTest` 测的是不依赖 Android 类的部分：参数校验、存档编码、视口与缩放、选边与二次点击、棋盘绘制。

## 代码结构

```text
android/
  app/src/main/cpp/
    CMakeLists.txt       以子目录方式引入仓库根的 CMake 工程，只构建 cells_mc 与 JNI 库
    session.hpp          一局游戏：棋盘 + 对局 + 电脑对手（复用 apps/opponent.hpp）
    jni_bridge.cpp       JNI 入口；C++ 异常转成 Java 异常，后台线程回调主线程
  app/src/main/java/io/github/hotege/cells/
    engine/              Java 侧的游戏模型：棋盘数据、状态、参数、存档、GameController
    render/              绘制与手势逻辑（不依赖 Android 类，所以能在 JVM 上测试）
    ui/                  Activity、BoardView、与 android.graphics 的对接
  app/src/test/          JVM 单元测试
  hosttest/              桌面 JVM 上的 JNI 集成测试
```

要点：

- **线程**：搜索在 C++ 线程里跑；电脑走完一步时通过 JNI 回调把通知投递到主线程，由 `GameController` 取回结果。过期的通知（局已换、界面已销毁）按序号丢弃。除此之外所有 Java 代码只在主线程使用。
- **旋转与分屏**：Activity 自己处理尺寸、方向、字体、深浅色等配置变化，原地换一套布局，电脑不会被打断；万一进程被系统重建，存档会把对局接回来。
- **渲染**：每次重绘只画屏幕内的格子、边和分数，屏幕外的按包围盒跳过；格子太小时不画分数，放大后才出现。
- **数值一致性**：为了让不同 ABI 上同一个种子生成同一块棋盘，原生库统一使用 `-O3 -ffp-contract=off`。

## 限制

- 构建 `armeabi-v7a` 时编译器会对 CDT 的 `#pragma float_control` 给出 3 条警告（32 位 ARM 不支持该指令）。工程没有使用 `-ffast-math`，浮点本来就是精确语义，这个指令只是 CDT 的保险，警告可以忽略。
- 单一界面，没有联机、悔棋或回放。
- 棋盘过密（`w·h/r² > 6000`）会被拒绝，避免手机上建图过慢；接近这个上限（几千个格子）时，缩小到能看见整块棋盘时每次重绘都要画全部内容，拖动和缩放可能不够流畅。
- 导出 SVG 依赖系统的文件选择器（`ACTION_CREATE_DOCUMENT`）。

## 许可

应用代码与仓库其余部分相同。Delaunay 三角剖分使用 [CDT](https://github.com/artem-ogre/CDT)（MPL-2.0，源码在 `third_party/CDT`）；"关于"对话框里也有说明。
