# 独立 Mod 元件编号实施计划

> 实施时按任务使用 superpowers:executing-plans 或 superpowers:subagent-driven-development。每个任务先运行预期失败的用例，再实现并复测。

**目标**　让 Mod 的 AND 元件以独立编号完成原版菜单放置、仿真、v16 保存和重开。

**架构**　Loader 以稳定身份分配经过实机验证的编号。游戏接入点统一查询注册表。v16 电路旁的扩展文件以电路字节的 SHA-256 绑定保存批次。

**技术栈**　Windows x64、C++17、现有 Loader 符号配置和挂钩、PowerShell 测试目录。

**设计**　[独立 Mod 元件的 kind 注册表](../specs/2026-11-30-independent-mod-kinds-design.md)

## 约束

- 原版占用 `0x00..0x7c`。从 131 个扩展候选值中按升序分配已验证槽位，首轮验证 `0x7d` 和 `0x7e`。
- 长期身份是 `(Mod ID, 本地编号)`。只有定义和运行时接入均就绪的类型才能被游戏使用。棋盘或仿真仍持有编号时维持绑定。
- v16 读取保留完整 16 位 kind，棋盘保存当前会话的扩展编号。原版 AND 和 `0x4e + custom_id` 继续走原版路径。
- 第一版在 `circuit.data` 旁写 `circuit.data.tcmod.json`。文件包括格式版本、原版电路文件 SHA-256 和 `{kind, mod_id, local_id}` 绑定。缺失、失配或依赖缺失时拒绝打开可写棋盘。
- 现有工作区已有组件研究和 JIT 工具改动。保留这些改动，使用隔离目录和临时测试档。
- 实机验收从 `D:/p` 取游戏文件，在隔离副本运行。该目录的 EXE 和 `tc_game_engine.dll` 已与 `tc-win64-2.1.334` 画像核对。其 `compile.dll` 的 SHA-256 为 `95a1de0c1cda0844946435a846e64b45a18af5575221c3dab169074b91e60aec`，与 Steam 目录的 `compile_real.dll` 一致。Steam 当前的修改版 `compile.dll` 不作为验收基线。
- 同一轮实机测试只准备一份游戏副本。各用例使用各自的临时存档，重启和交换 Mod 加载顺序时复用游戏副本。把测试结果和诊断日志写到沙箱外的测试报告目录。无论通过、失败或超时，都在本轮结束时停止本轮启动的游戏进程，并在 `finally` 中删除本轮生成的沙箱。删除前核对解析出的绝对路径位于测试临时目录下，且属于本轮。

## 优先验证的边界

- 原版 v16 电路没有扩展文件时仍能打开，扩展 v16 电路没有扩展文件时应拒绝。由任务 3 验证。
- `0x017d` 不能截成 `0x007d`。由任务 3 验证。
- 双文件提交在任一替换点中断后只能恢复成一对匹配文件。由任务 2 验证。
- 一个 Mod 加载失败时，未安装完成的定义不能出现在菜单或解析结果里。由任务 1 和任务 4 验证。
- 棋盘或仿真正在使用的编号不能转给另一个 Mod。由任务 1 验证。

## 任务 1　注册与生命周期

涉及 `src/independent_kinds.hpp`、`src/native.hpp`、`sdk/tc_service_api.h`、`sdk/tc_component_types.h` 和 `tests/independent-kinds.cpp`。

约定 `KindIdentity` 包含 `std::string modId` 和 `uint64_t localId`。注册表通过 `find(const KindIdentity&)` 和 `find(uint8_t)` 返回相同的已发布定义，并提供已发布条目的枚举。V3 服务新增 `register_independent(void*, const TCIndependentKindDefinitionV1*, uint32_t*)`，从宿主上下文读取 Mod ID，并经输出参数返回实际编号。定义包含本地编号、名称、排序和内置原型标识。首版从该原型复用配置、引脚、位宽、图像及代价，由分派选择 AND 实现。

- [ ] 添加测试。同一个 Mod 两次注册本地 9 返回重复错误。两个 Mod 分别注册本地 9 得到 125 和 126。第三个注册在只有两个已验证槽位时返回容量错误。
- [ ] 添加测试。接入失败的定义查询和枚举均无结果。拒绝 Mod 后，已有棋盘和仿真引用保持原绑定，释放所有引用后才可复用。
- [ ] 运行 `powershell -NoProfile -ExecutionPolicy Bypass -File tests/independent-kinds.ps1`，确认失败原因是缺少独立编号接口。将测试加入 `tests/test-catalog.json` 的 fast 层。
- [ ] 实现定义校验、双向索引、失败回滚与引用生命周期。给 `queryComponentTypesService` 接入 V3，维持 V1/V2 的结构和行为。
- [ ] 运行相同测试并复测 `component-registry`、`component-compose`。

## 任务 2　成对保存

涉及 `src/independent_kind_save.hpp`、`src/core.hpp` 的现有哈希和文件替换设施，以及 `tests/independent-kind-save.cpp`。

约定 `KindBinding` 包含 `uint8_t savedKind` 和 `KindIdentity identity`。实现 `writeCircuitPair(const fs::path&, const std::string&, const std::vector<KindBinding>&)`、`recoverCircuitPair(const fs::path&)` 和 `readKindBindings(const fs::path&, const std::string&)`。写入前暂存两份新文件及可恢复的旧文件，写入事务标记后才替换正式路径。事务标记包含新旧文件的预期摘要和存在状态。恢复先验证整对，再采取清理或回滚动作。无扩展的旧档视为只有原版文件的一对。

- [ ] 添加真实临时目录测试。覆盖首次保存、覆盖、去掉最后一个扩展元件后保存、交换两份电路旁的扩展文件、重复编号与重复身份、无效编号和坏 JSON。
- [ ] 在暂存完成、发布事务标记、替换两份正式文件之间及清理前逐点注入中断。新进程恢复后，两份文件应是同一批次。无法验证新旧两对时报告错误并保留恢复材料。
- [ ] 运行 `powershell -NoProfile -ExecutionPolicy Bypass -File tests/independent-kind-save.ps1`，确认失败原因是缺少成对保存。然后实现，复测并加入 fast 层。

## 任务 3　接入 v16 读写

涉及 `src/native.hpp` 中的 `detourSaveSchematic`、`src/symbol_profile.hpp`、任务 2 的保存模块、`tools/circuit/circuit_format.py` 的格式参考和新增实机探针。先确定固定构建 v16 实际加载路径、原始 16 位 kind 的读取点、两个实际落盘入口及其写入结果。校验构建指纹和接入指令。

约定 `resolveSavedKind(uint16_t, const std::vector<KindBinding>&, const IndependentKindRegistry&)` 返回原版 kind 或经稳定身份解析出的会话 kind。无法解析时返回带编号或 Mod 身份的错误。打开前先恢复事务并核对电路文件摘要，再用未截断的 kind 校验整个棋盘。写入时让原版序列化器产出暂存电路，收集该电路实际写出的扩展编号，通过任务 2 提交。纳入游戏的复制电路路径。

- [ ] 添加 v16 探针测试。覆盖 `0x007d`、`0x007e`、`0x017d`、无扩展正常读档、无绑定扩展读档、失配绑定、缺少 Mod，以及字节级确认拒绝打开后原版电路未被改写。
- [ ] 保存并重开同一 v16 文件。交换两个 Mod 的加载顺序后，再核对实际编号、原来的 Mod 身份和连线。复制电路后对副本执行同样的检查。
- [ ] 先见证旧路径把扩展编号归零，再实施并复测。其他格式的扩展导出应返回错误，原版电路的既有读写路径继续通过。

## 任务 4　原版菜单与仿真

涉及 `src/native.hpp`、`src/native_logic.hpp`、`src/board_pins.hpp`、`src/symbol_profile.hpp`、新增 `tests/independent-kind-probe.cpp` 和 `tests/independent-kind-playtest.ps1`。复用 `src/builtin_catalogue.hpp` 的内置原型查询。分别验证两个槽位的原版访问路径，所有接入通过后才对注册表公布该槽位。

菜单从注册表枚举扩展元件并传入扩展编号。创建、计分、引脚、绘制和仿真准备通过 `find(uint8_t)` 查询同一份定义。仿真在原版跳转表索引前依据定义进入扩展分派，调用 AND 分支，实例 kind 保持原值。

- [ ] 由原版菜单分别放置 125 和 126。探针核对名称、图像、两输入一输出、实际棋盘 kind、连线、代价以及 `00→0`、`01→0`、`10→0`、`11→1`。记录原版跳转表前的扩展分派证据。
- [ ] 在同一关卡放置原版 AND 和玩家自定义元件，确认两个原版路径正常。移除固定构建的接入条件后重试注册，确认没有条目出现在菜单。
- [ ] 先运行失败的探针，再逐项接入和复测。最后将读写场景与菜单和仿真探针合并到 game 层。运行 `powershell -NoProfile -ExecutionPolicy Bypass -File build.ps1` 和 `powershell -NoProfile -ExecutionPolicy Bypass -File tools/test.ps1 -Tier all -KeepGoing`，核对失败及未运行的条目。
- [ ] 核对实机运行器在正常退出、断言失败和超时时均删除本轮沙箱，测试报告仍可读取。批量运行多个实机用例前先确认它们能接收本轮共用的游戏副本路径。
