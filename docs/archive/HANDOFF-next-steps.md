# 早期棋盘与游戏服务交接

这份交接写于 2026 年 9 月，记录从读取棋盘到编辑棋盘的过渡。当前安排见[开发路线](../roadmap.md)。

- **关卡加载事件**：早期交接记录了真实关卡名的验证。当前事件契约见[游戏生命周期](../sdk/lifecycle.md)和[能力参考](../reference/capabilities.md)。
- **删除、撤销与重做**：当前 SDK 公开 `TC_COMMAND_BOARD_DELETE_COMPONENT`、`TC_COMMAND_BOARD_UNDO` 和 `TC_COMMAND_BOARD_REDO`。从[命令接口](../sdk/commands.md)查看授权和结果，从[事务接口](../sdk/transactions.md)查看批处理边界。
- **Mod 配置**：当前 SDK 提供[存储](../sdk/mod-storage.md)与[设置页](../sdk/mod-settings.md)。
- **关卡、棋盘和跨 Mod 协作**：早期候选方向留在历史原文。可用接口以[服务参考](../sdk/services.md)和仓库中的公开 SDK 头文件为准。

## 历史原文

在仓库根目录运行 `git show ff60047:docs/HANDOFF-next-steps.md` 可查看原计划的完整章节与记录。
