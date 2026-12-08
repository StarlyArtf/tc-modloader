# 单窗口安装器实施摘要

单窗口安装器已列入 [0.8.5 版本说明](../releases/0.8.5.md)。玩家操作以[安装指南](../install.md)为准，发布构建以仓库的 `build.ps1` 为准。

| 原章节 | 保留的实现边界 |
|---|---|
| §3 界面结构 | `src/setup_window.cpp` 负责窗口展示与交互，`src/setup.cpp` 是入口。 |
| §4 状态模型 | `src/setup_state.cpp` 集中计算界面状态和可用操作，测试在 `tests/setup-state.cpp`。 |
| §5 游戏位置发现 | `src/setup_discovery.cpp` 负责发现和识别安装位置。 |
| §6 技术方案 | `src/setup_core.cpp` 负责安装、升级和卸载的文件处理，状态、发现和界面各有实现文件。 |
| §10 测试计划 | 当前入口为 `tools/test.ps1 -Name installer`，证据说明见[验证文档](../verification.md)。 |

## 历史原文

在仓库根目录运行 `git show ff60047:docs/PLAN-installer-ui.md` 可查看原计划的完整章节与记录。
