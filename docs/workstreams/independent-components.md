# 独立 Mod 元件编号

**状态：类型注册方向，单独验证。** 目标是让 Mod 元件持有自己的类型身份，并走通原版菜单、棋盘、仿真和存档。

源码仓库收录了[设计](../superpowers/specs/2026-11-30-independent-mod-kinds-design.md)、[实施计划](../superpowers/plans/2026-11-30-independent-mod-kinds.md)和独立 kind 的 P0–P2 真机试验记录（`docs/research/independent-kind-p*.md`）。P2 动态位宽的实机范围为无状态 NOT 夹具，P0/P1 还记录了未通过的交互组合。2026 年 12 月 8 日归档这些证据的提交只包含文档和测试探针。

独立编号的验收仍会串起类型分配、原版菜单、仿真和重开。[编译期 Simplex](../guides/component-with-simplex.md)是元件执行路径，可以先通过现有自定义元件挂载验收。动态位宽、跨 Mod 编号重映射和其他 SDK 消费者按各自的测试范围核对。
