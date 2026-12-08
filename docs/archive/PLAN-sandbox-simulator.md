# 沙盒独立仿真实施摘要

沙盒可以接入 `simcore/` 自己运行事件驱动仿真。游戏负责棋盘编辑、绘制和存档。当前接口和运行范围见[沙盒仿真方向](../workstreams/sandbox-simulator.md)及源码仓库的 `simcore/README.md`。

| 原章节 | 已有实现或验证入口 |
|---|---|
| §4 内核分层 | `simcore/include/tcsim/` 内的值、时间、时序弧、调度器、网表、器件和观测模块。 |
| §5、§6、§7 游戏边界与 S1/S2 | `simcore` 用例验证离线内核，`sandbox-sim` 真机用例验证绑定板级网表、推进周期和写回。器件和板级支持范围以测试目录和实现为准。 |
| §8.2、§13.1 交叉验证 | `simcore-iverilog` 用例和 `simcore/tests/semantics-probes.ps1`，分别用于交叉比较和测量外部仿真器语义。 |
| §14.7、§14.8 瞬态与输入 | 脉冲和开关的测试条件见 `tests/test-catalog.json` 的沙盒用例。 |
| §15.3、§16、§17 内存、字宽和查看器 | `sandbox-memory`、`simcore-view` 等相关用例，以及仓库中的 `simcore/view/README.md`。 |

旧计划中的其余阶段与实验数据见历史原文。

## 历史原文

在仓库根目录运行 `git show ff60047:docs/PLAN-sandbox-simulator.md` 可查看原计划的完整章节与记录。
