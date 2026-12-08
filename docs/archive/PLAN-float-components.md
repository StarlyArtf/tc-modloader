# Float Ops 实施摘要

`local.float-ops` 是独立原生 Mod。仓库中的 `examples/float-ops/README.md`、`mod.json` 与 `components.cpp` 分别记录使用方式、包版本和实际元件目录。玩家包范围由 `release/manifest.json` 决定。

| 原章节 | 保留的结论与验证入口 |
|---|---|
| §4、§4.4 兼容性 | `float-compat-game` 覆盖公开元件接口的兼容性。§4.2 的状态槽现象是指定测试场景的历史观测，见[上限说明](../reference/limits.md)及 `tests/float-boundary-playtest.ps1`。 |
| §5、§10.1 数值内核 | 项目使用 SoftFloat 并有 CPU 快速路径。当前默认行为和回退边界见示例 README，硬件对照在 `tests/float-hardware.cpp`。 |
| §6.1、§7、§10.2 真机垂直切片 | `float-m2-game` 验证 FP32 常量、加法器和显示器的整条链路。 |
| §6.2、§6.3、§11 元件目录 | `float-catalogue-game` 覆盖扩展目录，以 `examples/float-ops/components.cpp` 的 `kFamilies` 为准。 |
| §6.4.1 位宽 | binary16、binary32 和 binary64 各自注册对应类型。引脚宽度在注册时固定，宽度回归用例是 `float-widths-game`。 |
| §7、§8 显示与菜单 | 现有外观、属性交互和目录表现以示例实现为准；原计划里的实测和取舍可回看历史原文。 |

## 历史原文

在仓库根目录运行 `git show ff60047:docs/PLAN-float-components.md` 可查看原计划的完整章节与记录。
