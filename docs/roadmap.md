# 开发路线

## 发布主线

TC Mod Loader 负责让玩家在受支持的游戏构建上安装、启用和管理 Mod。日常维护优先处理会影响安装、启动、独立存档和现有 Mod 兼容性的回归。当前版本见 [0.8.5 说明](releases/0.8.5.md)，发布范围由 `release/manifest.json` 决定。

## 当前研发重点

[编译期 Simplex](guides/component-with-simplex.md)是新 Mod 元件的首选执行路径。加载器在整板编译过程中替换元件的 Simplex 计算，由游戏原生编译并执行。C++ 回调作为可选后备。

先用现有自定义元件挂载完成一个 AND 闭环。

1. 从元件菜单放置，确认定义注册为 `jit=inline`。
2. 核对 AND 的四组输入输出与刷新行为，检查生成程序中该元件的内联表达式。
3. 保存 v16 棋盘，重启游戏并重新打开，核对类型身份、连线和输出。
4. 把实现提交和回归证据放在一起，再确认是否扩大到其他类型。

[独立 Mod 元件编号](workstreams/independent-components.md)单独验证类型身份与存档。首个编译期闭环可以沿用现有自定义元件挂载。

## 单独维护的方向

| 方向 | 当前安排 |
|---|---|
| [TC-Verilog 离线元件包](workstreams/offline-verilog.md) | 已有设计，暂不纳入当前验收。 |
| [沙盒独立仿真](workstreams/sandbox-simulator.md) | 保留现有内核、沙盒接入与回归，后续功能单独排期。 |
| [独立 JIT 优化工具](workstreams/jit-optimizer.md) | 保留独立的构建、测试与分发流程。 |
| 示例 Mod | 随附示例按现有发布清单维护，其余示例按需求单独排期。 |

更早的待办、计划和交接记录见[历史归档](archive/README.md)。
