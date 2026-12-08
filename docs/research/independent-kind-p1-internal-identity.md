# 独立 kind P1：统一内部类型身份与面板试点

日期 2026-12-02。本轮只完成内部身份解析和 `board.component_panel`
单个消费者，没有启动 P2/P3、动态位宽、配置 codec、配置事务或全面 SDK 迁移。

## P0 安全审计

**PASS，未修改已冻结的 P0 选择实现。**

- `SelectionCache` 分配 `(0xff + 1) * 16 = 4096` 字节，完整覆盖 uint8 索引。
- 扩容只增加缓存容量，不扩大合法 kind 集合；合法内置值仍由
  `builtinKinds` 判断，独立值仍必须存在于已发布 `Registry`。
- 已验证边界字节位于 `get_selection+0x69`，三处缓存引用位于
  `+0x85`、`+0x2d5`、`+0x430`；三者与实际 4096 字节缓存一致。
- 安装先完成全部字节和相对位移校验，再分配并改写；Flush/保护恢复失败会
  回滚边界和三处引用。失败时 `independentSelection.available()` 为假，
  独立菜单/类型注册拒绝启用。
- 只复制原版 125 个槽；运行时发布独立类型后清空独立槽。没有逐帧刷新或
  Mod 专用选择机制。
- 成功分配的缓存由进程借用至退出；没有 owning pointer 或析构悬空。

当前 P1 DLL 上重新验证 P0-A：

| 样本 | 结果 |
| --- | --- |
| 零槽 | PASS，`run-48d31193` |
| 两槽 `[109,209]`、`[110,210]` | PASS，`run-6cda264e` |
| 混合 1/4 槽，含 `18446744073709551615` | PASS，`run-6c7aeee1` |
| 重分配、两条 3 位导线 | PASS，`run-6cda264e` |

## 身份模型

最小入口位于 `src/internal_type_identity.hpp`：

- `BuiltinType(kind)`：只接受启动时枚举出的原版 kind。
- `LegacyCustomType(customId)`：保留旧 SDK 的 64 位 custom ID。
- `IndependentKindIdentity(modId, localId)`：不含运行时 kind。
- `Unregistered`、`MissingDependency`、`Invalid`、`TypeMismatch` 均返回显式状态。

`resolveRecord` 接收活动棋盘的 Component Record 和现有注册表，返回：

- 永久实例 ID；
- 当前注册周期的运行时 kind；
- 与运行时 kind 分离的稳定类型身份。

它不保留记录指针，不建立实例影子表，也不伪造 legacy custom ID。

## 面板调用关系

`drawComponentPanelSlots`
→ `shownComponent`
→ `resolveRecord`
→ 原版 kind / legacy custom / independent identity

- 原版元件不走 Mod editor。
- legacy custom 继续用原 custom ID 查原有 slot 和 editor rows。
- 独立 kind 的 custom ID 固定为 `0`，因此没有注册 editor 时只会记录
  “no rows declared”，不会串到其他类型。
- 每次抽屉绘制都重新读取活动棋盘；清除、删除、撤销和重开不缓存实例指针。

## 验收

| 验收 | 状态 | 证据 |
| --- | --- | --- |
| 身份单元红测 | FAIL，退出 1 | 入口不存在，`build/p1-internal-type-identity-red.log` |
| 身份单元绿测 | PASS，退出 0 | `build/p1-internal-type-identity-green.log` |
| 全量生产构建 | PASS，退出 0 | `build/p1/build.log`；DLL SHA-256 `aeb1f6a8e7d28d98f0497a9b1b6cb9b872711b4a39a2860e13781c197f8c6e10` |
| 原版 AND、legacy custom、两个独立 kind、同类型双实例、连续切换、清除 | PASS，退出 0 | `run-82c5451e`，`panel-assertions.txt` 全 1 |
| kind `125→126/127` 重分配 | PASS，退出 0 | `run-8c632939` |
| 保存重开 | PASS，退出 0 | `run-a59b2b81`，重开后 15 条活动记录 |
| 未知/缺失类型安全拒绝 | PASS，退出 0 | `run-6d9d8613`：`showing rejected unregistered kind=0x4e` |
| 旧 SDK ABI | PASS，退出 0 | `build/p1/abi.log`：1890 条完全一致 |
| P0-A 当前 DLL 回归 | PASS，退出 0 | `run-6cda264e`、`run-6c7aeee1`、`run-48d31193` |
| P0-B 当前 DLL 回归 | PASS，退出 0 | `run-010fccc8` |
| 声明式、Counter、RAM、双 RAM、重开 | PASS，退出 0 | `build/p1/declarative-regression-current.log` |

## 保留 BLOCKED / N/A

- 旧外观复合探针和粘贴后立即删除组合继续 **BLOCKED**。
- V5 三表面图片回归 **BLOCKED 在 ghost 阶段**：card、drawer、ghost 图片帧均已生成，
  但缺少 `Component render: placement preview taken over for custom=` 证据，
  因此未执行后续图像通过判定。证据目录
  `build/picture-9abae00590c44dc8b14f371cbf1d6c2d`。
- 原版偶数尺寸画布对照继续 **N/A**；原版 104 张内置画布均为奇数逻辑格。

## 尚未迁移

render、input、geometry、storage、C++ logic、生命周期服务以及全部 SDK 服务
仍保留原有 `0x4e/customId` 路径。后续应按真实集成结果单消费者迁移，不采用
一次性全面改造。
