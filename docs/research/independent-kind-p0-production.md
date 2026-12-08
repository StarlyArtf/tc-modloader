# 2.1.334 独立 kind 生产修复

日期 2026-12-02。阶段 0 仍有未验收项。生产改动位于 `independent-mod-kinds/tc-modloader` 工作树。

## P0-A · v16 头部解析

**PASS。** `detourCircuitParse` 的已准备输入在 mode 1 调回原版解析。模式 0 和其他模式保留原分支条件，完整记录、绑定与哈希的检查仍在。

| 验证 | 状态 | 证据 |
| --- | --- | --- |
| 修前生产 DLL 复现 | FAIL，测试退出 1 | `build/phase0/run-736e9c68`，两个 mode 1 空数组，Loader 报数组异常 |
| 新生产构建 | PASS，退出 0 | `build/phase0/p0-a/build.log`，DLL 哈希 `18bce27c924e5226abfdb7cce067785b1e8113253e6d15f42ec90aa2de6c2acd` |
| 10 条记录，保留 kind | PASS，测试和游戏 0 | `run-d7606911` |
| 10 条记录，125→126 | PASS，测试和游戏 0 | `run-d90d32de` |
| 重分配与零槽、混合 1/4 槽 | PASS，测试和游戏 0 | `run-ef2d182b`、`run-c4c60f61`。含 `18446744073709551615` |
| 重分配、原版导线、动态原型恢复 | PASS，测试和游戏 0 | `run-02cfb1fa`，宽度 3 的导线两条，10 个 ID 核对一致 |
| 侧车、原版 AND、独立 AND 及固定宽度声明式 | PASS，退出 0 | `build/phase0/p0-a/sidecar.log`、`independent.log`、`declarative.log` |
| Legacy custom 保存与重开 | PASS，短路径重跑退出 0 | `build/phase0/p0-a/legacy-short.log`。原长目录副本构建 Mod 缓存路径失败，退出 1 |

实机断言汇总见 `build/phase0/p0-a/assertions.log`，脚本退出码见该目录的 `exit-codes.txt`。子项中 `run-*` 均位于主工作区 `build/phase0/`。

## P0-B · 原版选择缓存

**PASS。** `get_selection` 使用每个 kind 16 字节的原版几何缓存；首双精度
`0.0` 是 miss，miss 路径继续查 `PROTOTYPES` 并调用 `process_prototype`。
静态交叉引用确认整个 EXE 只有 `get_selection` 的三处 RIP 相对引用。生产修复
保留原几何计算，把同一缓存扩展到 256 个 kind，并在发布独立类型后清空独立槽。

| 验证 | 状态 | 证据 |
| --- | --- | --- |
| 修前生产红测 | FAIL，退出 1 | `build/phase0/run-8d39d86a`，kind 125 触发 `IndexDefect 125 > 124` |
| 原版 kind、125、125 不同占地/旋转、126、127、128 | PASS，退出 0 | `build/phase0/run-4aef0c40` |
| 8 项混合选择、从非空集合清除 | PASS，退出 0 | 同一 `run-4aef0c40`，`native=8`，清除后 `native=0` |
| 存档重开后再选择 | PASS，退出 0 | `build/phase0/run-f63da963` |
| 选中提示与贴图共存 | PASS，退出 0 | `build/phase0/run-467ab315/selection-pixels.txt`：选中 `894` 个提示像素，未选对照 `0` |

生产增量位于同工作树 `src/independent_kind_selection.hpp`，并由
`src/native.hpp` 在 Mod 回调前安装。候选实现只在目标构建的边界字节和三处
缓存引用完全匹配时安装；不匹配时保持原版 125 项行为。

合并 P0-A/P0-B 的完整生产构建退出 `0`，桥接 DLL SHA-256 为
`cb3804b0848e6d97540228ab9a31da43022802dd3032a3c7647b24bf05ed7e58`。
构建日志为同工作树 `build/phase0/p0-b/green-build-with-game.log`。

## P0-C · 原版实例生命周期

**关键路径 PASS；V5 复合探针中的旧式合成鼠标选中步骤仍为 BLOCKED。**

| 验证 | 状态 | 证据 |
| --- | --- | --- |
| 原版与独立 kind 放置撤销/重做 | PASS，退出 0 | `run-4f5ea9ff`、`run-b12167cc`；撤销后消失，重做恢复同一永久 ID |
| 原版与独立 kind 复制粘贴 | PASS，退出 0 | 原版和 kind 125 均产生新 ID，settings 与位宽随实例复制且彼此独立 |
| kind 重分配后复制 | PASS，退出 0 | `run-4f067a2f`，实例 kind 为 `0x7E`，复制 ID 不同、settings `[110,210]` 保持 |
| 删除、撤销、重做 | PASS，退出 0 | `run-f137b914`；撤销恢复原 ID/settings/宽度，重做再次删除 |
| kind 重分配后删除/撤销/重做 | PASS，退出 0 | `run-892d2836` |
| 编译、Counter、RAM、双 RAM、保存重开、重分配重开 | PASS，退出 0 | `build/phase0/p0-c/declarative-regression.log` |
| 合并 P0-B 后重跑 P0-A | PASS，退出 0 | `run-6e67b335`，10 个 ID、两组 settings、两条 3 位导线保持 |
| 菜单、预览、落板几何 | PASS | `declarative-appearance` 已观察正常放置手势和预览；该复合探针见下 |
| V5 复合探针 | BLOCKED | `build/test-results/declarative-appearance-d002af5fc54144cb85a162602713b8a5`：sprite/preview PASS，旧式选择点击仍为 0 |

复制后直接再用删除工具点粘贴体的组合探针未通过；原版 kind 同样失败，因此不能
据此归因于独立 kind。删除本身已由原版删除工具路径和永久 ID 恢复独立验证。
该组合仍标记 BLOCKED，未改写游戏选择集合或历史来制造通过。
