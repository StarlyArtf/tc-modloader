# 自定义元件接口目标摘要

这份旧计划设想让 Mod 元件同时具备仿真、外观、输入、配置、实例状态和原版交互。Keyboard 与 Screen 是当时提出的综合验收目标。

旧计划的阶段 1 已拆成若干公开接口。看当前能力时，以[原生元件指南](../sdk/native-components.md)、[服务参考](../sdk/services.md)和仓库中的 `sdk/tc_component_*.h` 为准。

| 能力 | 核对入口 |
|---|---|
| 注册、引脚、回调 | [原生元件指南](../sdk/native-components.md)和[原生逻辑接口](../sdk/custom-logic.md) |
| 图形、输入、属性配置与状态 | [服务参考](../sdk/services.md)中的版本化服务 |
| 组合电路与原版器件复用 | [服务参考](../sdk/services.md)中的 `tc.component.compose` |
| 独立元件类型身份和存档 | [当前独立编号方向](../workstreams/independent-components.md) |

旧计划中的图标、焦点、图形和持久化探索保留在历史原文及相应研究日志。当前验收先以[开发路线](../roadmap.md)里的单个 AND 闭环为准。

## 历史原文

在仓库根目录运行 `git show ff60047:docs/PLAN-custom-components.md` 可查看原计划的完整章节与记录。
