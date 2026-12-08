# 独立 kind P2 动态位宽实机验收

2026-12-04，游戏及原版编译器为 2.1.334。使用 `independent-mod-kinds` 工作树现有的生产 DLL，SHA-256 为 `b80d2a3300b9ea16bd6c812224273f6729a2ffa1cecb5006cde066f0e5e9f827`。

测试将两颗同类型元件放在棋盘上。元件用 `prototype: not`、`bits: variable` 和 `TemplateU1` 声明。将一条连线写入一次性测试配置的 v16 夹具，打开后通过原版 Bit size 工具把上游从 8 位改成 3 位，再用 Ctrl+Z 和 Ctrl+Shift+Z 撤销与重做。每阶段执行原生仿真并检查稳定读数、原版导线位宽、有效引脚位宽和生成的 Simplex 签名及调用。下游一直保留 8 位。

| 阶段 | 上游输入与输出 | 导线位宽 | 稳定读数 |
| --- | --- | --- | --- |
| 原始棋盘 | U8 → U8 | 8 | 255 |
| 工具改宽 | U3 → U3 | 3 | 7 |
| 撤销 | U8 → U8 | 8 | 255 |
| 重做 | U3 → U3 | 3 | 7 |
| 新进程重开并将 kind 125 重分配为 126 | U3 → U3 | 3 | 7 |

保存文件保留两颗元件的永久 ID、`word_size` 3/8 和一条连线。重开后仍读到这两个 ID，新生成源码调用 kind 126 的位宽特化函数。两轮游戏进程正常退出，探针和 v16 检查均通过。改宽时原版处理函数成功返回，导线位宽在随后的棋盘刷新中更新。

| 证据 | 目录（主工作树下） |
| --- | --- |
| 改宽、撤销、重做、v16 落盘 | `build/phase0/run-2fe2faf3` |
| 重分配、重开、仿真 | `build/phase0/run-ccc14bb1` |

每个目录的 `samples/measurements.txt` 记录运行值，`samples/dynamic-*.si` 保留各阶段的整板源码，`saved-v16.json` 记录磁盘上的实例与连线。

使用 [阶段 0 实机脚本](../../tests/phase0-native-contract-playtest.ps1) 复跑，三个步骤使用同一游戏源和 Loader 工作树路径。

1. 传入 `-DynamicWidth`，生成一个无连线的原版保存配置。
2. 传入 `-DynamicWidth -DynamicWidthEditProfile <上一步目录>/home`，在配置副本内加入夹具连线并执行编辑和历史操作。
3. 传入 `-DynamicWidth -ReopenProfile <上一步目录>/home -ReassignKind`，在新进程核对重分配、编译和实际仿真结果。

独立 Splitter 的 `variable2` 位宽特化和声明解析通过单测，实机结果限于上述无状态 NOT 夹具。SDK 命令总线直接调用撤销时曾恢复元件记录但保留旧线宽和仿真值。原版键盘撤销会刷新整个棋盘，这条路径已通过。
