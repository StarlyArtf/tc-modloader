# 历史计划与交接

这里保存早期计划、阶段交接和验收记录。当前安排见[开发路线](../roadmap.md)，公开行为以 [SDK 索引](../sdk/README.md)、[安装指南](../install.md)和对应源码为准。

旧计划摘要保留仍有用的结论与证据入口，完整原文可在各页按所列 Git 命令查看。专题交接和源码仓库的 `docs/research/` 继续提供具体实现与实测记录。

## 方向变更

| 早期方向 | 当前去向 |
|---|---|
| 在游戏生成的程序里插入门级延迟 | 旧实现已退役。[沙盒独立仿真](../workstreams/sandbox-simulator.md)由 `simcore` 推进电路，另有独立测试和开发包。 |
| 自定义元件挂载与 C++ 回调结合 | 自定义元件挂载继续可用。新元件优先走[编译期 Simplex](../guides/component-with-simplex.md)，C++ 回调用于可选的运行时逻辑。独立编号另行验证。 |
| 调查和优化原版仿真程序 | 已交付的内置优化见 [0.8.5 版本说明](../releases/0.8.5.md)。[独立 JIT 工具](../workstreams/jit-optimizer.md)单独构建与分发。 |

## 历史材料

| 主题 | 计划与交接 |
|---|---|
| 加载器与棋盘服务 | [安装器界面](PLAN-installer-ui.md) · [游戏服务](HANDOFF-game-services.md) · [对象句柄](HANDOFF-game-handles.md) · [早期接手事项](HANDOFF-next-steps.md) |
| 自定义元件 SDK | [总体计划](PLAN-custom-components.md) · [类型目录](HANDOFF-component-registry.md) · [V2 扩展](HANDOFF-component-v2.md) · [实例与生命周期](HANDOFF-component-m2.md) · [存储与状态](HANDOFF-component-m3.md) · [组合](HANDOFF-component-m4.md) · [几何与渲染](HANDOFF-component-m5.md) · [属性编辑器](HANDOFF-component-editor.md) |
| 棋盘与示例界面 | [选中提示](HANDOFF-selection-hint.md) · [引脚顺序](HANDOFF-pin-order.md) · [打孔纸带运行时常量](HANDOFF-punch-tape-runtime-constants.md) |
| 仿真与数值元件 | [独立沙盒仿真](PLAN-sandbox-simulator.md) · [浮点元件](PLAN-float-components.md) |
| 早期待办 | [2026 年 9 月待办表](PLAN-backlog.md) |

## 已退役的实现

早期门级延迟源码改写已从工作树清理。源码仓库的 `unused/gate-delay/README.md` 记录替代路线和原实现、样本的 Git 历史入口。
