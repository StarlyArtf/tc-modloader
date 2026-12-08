# 旧门级延迟改写

**状态：已退役。** 这条路线通过改写游戏生成的程序来模拟门级延迟。旧实现、测试、工具和电路样本保存在 Git 历史中。

当前的[沙盒独立仿真](../../docs/workstreams/sandbox-simulator.md)使用 `simcore` 自己推进电路。在加载器中启用的原版仿真 JIT 优化见 [0.8.5 版本说明](../../docs/releases/0.8.5.md)。

在仓库根目录查看退役时保留的完整目录或设计原文：

```powershell
git ls-tree -r --name-only ff60047 -- unused/gate-delay/
git show ff60047:unused/gate-delay/docs/PLAN-gate-delay.md
```
