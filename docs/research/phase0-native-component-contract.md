# 2.1.334 元件原版契约 · 阶段 0 调查

日期 2026-12-02。**阶段 0 尚未通过全部验收。** 原版位宽查询、工具和 settings 已有实机证据。独立 kind 的 settings 重开在隔离修正后通过，独立 kind 的端到端 Simplex 动态宽度、范围选择及配置事务仍有阻塞。这里的「实机确认」限于所列夹具和操作，「静态确认」来自指定二进制或工作树源码，「推断」需要新实验，「未确认」表示缺少该断言的证据。

2026-12-04 后续验证见 [P2 动态位宽实机验收](independent-kind-p2-dynamic-width.md)，覆盖声明式 NOT 的改宽、仿真、原版撤销重做与 v16 重分配重开。

本轮新增隔离探针、运行脚本、v16 检查工具及此报告。检查工具默认只读，可在新复制的测试 profile 上生成零槽对照。独立实现和对应的 `dist` 来自现有 `independent-mod-kinds` 工作树。原版 EXE SHA-256 为 `8875da0e88cc878cb0fce30cfb63d20c5500cae341608af4d786649b88c8eb21`，`compile.dll` 为 `95a1de0c1cda0844946435a846e64b45a18af5575221c3dab169074b91e60aec`，Loader 为 `3b3f41f511ccb14728140e2517d6ce32d0650579743627522e6f14849ce04277`。每轮复制这套游戏，使用独立 `USERPROFILE`、`APPDATA`、`LOCALAPPDATA`。位宽工具由游戏的 ImGui 事件进入实际棋盘处理函数。探针直接设置请求宽度为 `3`，因此本轮覆盖工具应用路径，右键输入框的约束另待验证。

## A · 动态测量

下表字段均以元件记录本体为基准。立即值在原版 `set_component_size_to_word_size` 返回时读取，稳定值在后续帧读取。两轮的每个样本保留 kind、永久 ID、坐标、旋转、引脚数量和局部坐标，以及原型 footprint 的矩形数量和半径。对实测位宽编辑，所记录的这些身份和几何值保持一致。

| kind / 对照 | 初始 `E0/E8/F0` | 请求 3 后立即 | 稳定值 | 证据 |
| --- | --- | --- | --- | --- |
| `04` 固定 AND | `1/2/0` | `1/2/0`，拒绝 | `1/2/0` | 实机确认，2 入 1 出均为 1 |
| `12` NOT | `8/8/0` | `3/3/0` | `3/3/0` | 实机确认，输入输出均 8→3 |
| `2f` Splitter ×2 | `8/8/0` | `3/3/0` | `3/3/0` | 实机确认，输入 16→6，输出 8→3 |
| `63` Splitter ×4 | `8/8/0` | `3/3/0` | `3/3/0` | 实机确认，输入 32→12，输出 8→3 |
| `64` Splitter ×8 | `8/8/0` | `3/3/0` | `3/3/0` | 实机确认，输入 64→24，输出 8→3 |
| `5a` Static Value | `8/8/0` | `3/8/0` | `3/3/0` | 实机确认，第一输出 64，第二输出查询透传 ALT |
| `26` Counter | `8/8/0` | `3/3/0` | `3/3/0` | 实机确认，输出 8→3，撤销/重做 3→8→3 |
| `76` RAM | `8/8/0` | `8/8/0`，拒绝 | `8/8/0` | 实机确认，三个原生默认 settings 槽均为 0 |
| `7d` 独立 kind，只有标记 | `1/2/0` | `1/2/0`，拒绝 | `1/2/0` | 实机确认，两实例 |
| `7d` 独立 kind，标记加原型首字节 `4→0` | `8/8/0` | `3/3/0` | `3/3/0` | 实机确认，两实例，第二实例撤销/重做 3→8→3 |

**静态确认。** `set_component_size` 的写地址 `+0xe8/+0xf0` 在这些分支相对于 seq 元素前的基址。减去 8 字节序列头后，对应实例的 `+0xe0/+0xe8`。`0x5a` 分支仅立即写记录 `+0xe0`，并在进入通用 `add_undo_changes` 前返回。`0x5a` 单独撤销及 `+0xe8` 精确更新阶段未确认。当前夹具没有观测到 `+0xf0` 变化，不能把它统一定义为位宽镜像。`get_clamped_word_size` 的 Win64 ABI 为 `(uint8 kind, int64 Bits, bool)`，输入输出查询为 `(uint8 kind, uint16 pin, int64 Bits)`，由参数寄存器和原版调用点核对。查询在棋盘帧对有效原型及合法引脚索引执行。

### WordSize 对应关系

| 符号 / 情形 | 原始值 | 解析和证据 |
| --- | --- | --- |
| 固定引脚 | `1..64` | 数值即位宽。实机验证了 `1`、`64`，直接返回规则静态确认。 |
| `AUTO_SIZE` | `0x8000000000000000` | 独立的自动尺寸哨兵。符号值实机确认。普通输入输出查询对 AUTO base 使用 2 继续解析，静态确认。clamp 查原型首字节与第三参数选择保留 AUTO 或返回 8。自动选宽和网络推断需要另外跟踪。 |
| `VARIABLE_WIDTH` | `0x7fffffffffffffff` | ×1。NOT 两端、Splitter 输出实机确认，base 3 得 3。 |
| `VARIABLE_WIDTH2` | `0x7ffffffffffffffe` | ×2。2 输出 Splitter 的输入实机确认，base 3 得 6。 |
| `VARIABLE_WIDTH4` | `0x7ffffffffffffffd` | ×4。4 输出 Splitter 的输入实机确认，base 3 得 12。 |
| `VARIABLE_WIDTH8` | `0x7ffffffffffffffc` | ×8。8 输出 Splitter 的输入实机确认，base 3 得 24。 |
| `VARIABLE_WIDTH_ALT` | `0x7ffffffffffffffb` | Static Value 第二输出的普通宽度查询原样返回。静态可见 `proto_word_size` 的 ALT 路径从非空序列取最后一项，调用上下文和空序列行为待验证。 |
| `MEM_VARIABLE_WIDTH` | `0x7fffffffffffffff` | 与 ×1 原始值相同，运行时符号实机确认。内存专用路径的完整语义未确认。 |
| `0` | `0` | 前次原型枚举见 Auto Register 等触发引脚。静态/历史原型证据，本轮未测触发行为。 |

**实机确认。** `clamp` 以 `false` 为第三参数，采样 `-1,0,1,2,3,5,7,8,9,15,16,17,31,32,33,63,64,65,100`。NOT 的范围为 `1..64`。三个 Splitter 的范围分别为 `1..32`、`1..16`、`1..8`，范围内保留非整字节值。固定 AND、Counter 和 `7d` 的查询给出 `2..64`，工具是否接受还受原型与实例条件约束。Static Value 的查询对这些值原样返回。RAM 的正值样本向上对齐到 8 的倍数并上限 64，`-1/0→2`，但本轮普通工具对 RAM 实例拒绝。以上边界来自直接查询，界面输入框是否允许提交每个越界值未确认。

### 导线、编译和独立 kind

- **实机确认。** 接线对照里，NOT 输出和 Splitter ×2 输入的两个线段共享记录端点，模拟偏移均为 `256`。NOT 位宽处理函数返回前后两个 `Wire +0x30` 都还是 `8`，至下一个元件编辑前已变成 `3`。生成程序用 `U3 vid256` 驱动 Splitter 的 `U6` 输入，从而区分导线的 3 位网络和接收端 6 位操作数。该轮的单次撤销/重做针对最后编辑的独立实例，线宽仍为 3。原生 v16 保存了两条路线，线宽在存档中没有独立字段。用隔离 parser 修正重开，两条导线运行时仍为 3 位，端点与状态偏移一致。
- **实机确认。** Counter 的 8 位运行态在周期 0 累计到 1、周期 3 累计到 4。位宽修改后进入 3 位程序，首次原版 Step 后周期重新从 0 开始、计数为 1，原值 4 未延续。重编译与首步之间采样处于周期 -1，样本为 0 且 `stable=0`。本结果限于 Counter，RAM 工具请求被拒绝，旧 RAM 数据、复位和初始化文件语义仍待专测。
- **实机确认。** 独立夹具的原型标记被普通 PE 内的宽度查询接受，在 base 3 时得到 `6/3`。沿原版鼠标点击，仅改标记时返回拒绝。夹具的原型首字节为 `4`，NOT 为 `0`。只在后续隔离运行把该字节复制为 `0`，两个实例都走普通工具更新了 `word_size`，并写入原生 v16。**静态确认** 原函数对一般分支检查原型首字节 `<=1`，另有实例级条件。首字节还参与 AUTO clamp 路径，生产接口应继续核对其余消费者。
- **实机确认。** 即使 `7d` 的位宽字段变为 3，生成程序的 `store_output` 周围可见 `U3`，独立 `evaluate` 签名、调用入参和结果仍为 `U1`。动态宽度只抵达部分原版发射路径。**静态确认** 当前 `independent_kind_codegen.hpp` 的 `bindInputs`、输出表达式和程序签名使用 `Program::inputWidths/outputWidths`。禁止以查询成功替代独立 kind 仿真验收。

## B · 原版 settings

- **静态确认。** `board_add_component` 查询 `COMPONENT_DEFAULT_SETTING`，在拷贝后补到相应 kind 的默认数量。部分旧版本读取器也使用同一表。记录 `+0xa8/+0xb0` 分别为槽数和 seq payload。验明原版 `setLen__modelZsave95mongerZcommon_u4438` 在 settings 深拷贝链路上分配 `uint64` 元素，本探针仅对刚创建、长度和指针均为零的夹具记录调用。所有内存由原版管理。原版 getter 直接读槽，setter 对现有槽写入，setter 这一层没有扩容与历史事务。
- **实机确认。** `7d` 两个实例原生创建时均为 0 槽。原版 allocator 扩成 2 槽得到 `[0,0]`，经原版 setter 分别写 `[109,209]` 和 `[110,210]`，原版 getter、编辑后的读数及成功落盘的 v16 均有对应证据。测试的 width history 不等于 settings history。在一次未进入 Bit size 的早期运行里，撤销/重做的是放置而非配置，后放置的实例恢复为 0 槽，证明放置后的裸写没进入初始放置快照。
- **实机确认的基线失败。** 现有 Loader 下，有两组非空 settings 的混合棋盘在保留 kind 和重分配 `125→126` 时都报告 `Game v16 parser returned an unexpected component array`。仅清空两个 settings 向量的副本同样失败。既有 `declarative-components-playtest` 的 `source,reopen` 对照通过，固定一位 AND 从 `125` 换到 `126`，永久 ID `7344199051370976266`、真值表与 6 条连线均保留，其夹具没有自定义槽位。
- **实机确认的选择框阻塞。** 切到原版选择框后，在独立 kind `125` 上按下鼠标即触发 `IndexDefect`，实际索引 `125`、上限 `124`。还未发送 Ctrl+C。原版栈为 `handle_drag_select → select_range → select_component → get_selection → raiseIndexError2`。**静态确认** `get_selection`（`0x140148219`）先做范围检查，再读取定长 `selection_kind_cache`（`0x146220cc0`）；同函数在 cache miss 时使用 `PROTOTYPES` 和 `process_prototype`。第一次原版弹窗退出 `1`，复测捕获栈后在隔离进程内以 `86` 中止。复制粘贴、删除恢复因此未走到验收断言。
- **未确认。** 补测尝试经棋盘工具直接移除独立实例，绕过先选中步骤。点击后目标仍在，探针止于“目标应已删除”的断言，因而没有执行撤销。该次结果尚不能判定原版删除函数对独立 kind 的支持。
- **推断。** Float Ops schema 3 配置为 20、24 或 28 字节，含格式、rounding 或显示模式、最多 64 位浮点位型和 16 字节标签。原生无符号 64 位槽可以编码这些数据。下一轮应验证带显式 schema、明确长度和小端打包的 codec，以及 schema 1/2 的已有迁移输入。**未确认**自定义默认值进入创建/粘贴、配置改动的撤销重做、删除恢复、槽数增减和旧存档加载、既有 `0x4e` 实例的生命周期对照。

因此 settings 仍是首选候选后端。已通过分配、写回、隔离、序列化及隔离修正后的重开。配置事务、旧版格式与 schema 迁移仍是准入条件。

### 原版 v16 重开的根因与隔离 A/B

原版 `parse__modelZsave95mongerZversionsZv16_u321` 在 `0x1400e2094` 检查第二个参数。值为 `1` 时跳过 `get_components` 与 `get_wires`，保留已解析的头部数据。该路径由 `recursive_customs` 的调用点 `0x14015a8ad` 使用。原版 `mode=0` 才走完整数组解析。现有 Loader 的 `detourCircuitParse` 在发现独立 kind 的替换项后对两个模式都要求返回完整数组。

**实机确认。** 在原 Loader 上只观察 v16 解析器输出，重开失败时依次观察到两条 `mode=1 flags=0 count=0` 和一条 `mode=0 flags=0 count=0`。隔离源码副本只在 `detourCircuitParse` 的既有空替换项分支追加 `mode==1`，让头部模式沿原版路径执行，保留读取时的侧车校验和完整模式的数组复核。使用同一 profile 副本，`mode=1` 仍返回 0 条，`mode=0` 返回 10 条，Loader 随后恢复两个独立种类记录。隔离源码副本的第一次 `-O1` 构建在进入棋盘前遇到访问异常，因此使用与生产构建一致的 `-O2` 重跑。生产工作树和发布 DLL 保持原状。

| 隔离重开 | 原版 settings 实机读回 | 永久 ID | 结果 |
| --- | --- | --- | --- |
| 保留 kind `125` | `[109,209]` 与 `[110,210]` | `9150488752012820160`、`7173718756205759993` | PASS，`run-ff26c89c` |
| 重分配为 kind `126` | `[109,209]` 与 `[110,210]` | 两个 ID 均一致 | PASS，`run-fc0ec10f` |
| 重分配为 kind `126`，副本用 1/4 槽 | `[109]` 与 `[110,210,0,18446744073709551615]` | 两个 ID 均一致 | PASS，`run-8c77e449` |
| 重分配为 kind `126`，v16 副本清空两组槽 | 两实例均为 0 槽 | 两个 ID 均一致 | PASS，`run-21e06946` |

另以改宽和接线后的存档验证了能力恢复对位宽重开的影响。两个实例均保存 `word_size=3`。原版完整 parser 接收投影后的原型类型，在结果记录中读到 `E0=3`。以原有固定引脚声明重开，棋盘把独立实例的 `E0/E8` 规整到 `1/2`。在独立类型完成注册后、读档前重新注入同样的原型标记与能力，重开后两实例的 kind 均为 `126`、`E0/E8=3/3`、引脚查询为 6/3，原永久 ID 和两组 settings 均保留。两个运行的原版导线宽度均为 3。对照为 `run-ebc90497` 和 `run-f7735841`。这项实机结果要求动态能力随类型注册重建，且不改变此前 Simplex 签名仍固定的结论。

**静态确认。** v16 的 `get_component` 仍查询 `COMPONENT_DEFAULT_SETTING` 并补足默认槽数。上表证明该原版链路可保留两种槽长度和 `uint64` 边界值，旧格式及配置 schema 的迁移需要单独验证。

## C · 宿主身份依赖

下表是 `independent-mod-kinds` 工作树的静态审计，行号见同工作树 `src/native.hpp`、`src/native_logic.hpp` 与 `src/component_tail.hpp`。

| 服务 | 依赖或调用入口 | 最小适配位置 |
| --- | --- | --- |
| `tc.component.types` | 旧类型以 `custom_id` 登记 owner、声明、原型、scaffold。独立注册单独在 `independent_kinds.hpp`，按 `(mod_id,local_id)` 返回临时 kind。 | 共享内部类型注册查询，分别保留旧 custom 注册和独立分配。 |
| `tc.component.storage` | `tailTableFind`、`observeClipboardRecord`、`observeTailSet`、救援数据、配置读写和编辑历史都沿 `0x4e / +0x188 / custom-tail`。`native_logic` 的 `TailAccess` 和编辑项按 `(customId, instance)` 查找。 | 配置适配器接到完整原版实例事务。旧服务继续用旧 tail。 |
| `tc.component.editor` | 行描述、绘制和 commit 绑定 `customId`；实例配置和回调依赖 legacy `Binding`。 | 行布局复用。类型解析和提交交由对应适配器。 |
| `board.component_panel` | `shownComponent`（约 5536 行）读原版选中记录，遇到非 `0x4e` 返回拒绝，再拿 `+0x188` 筛选 Mod editor。 | 首个消费者可在解析选中记录后用内部身份查找，复用原版抽屉。 |
| `tc.component.render` | `dispatchComponentRender`（约 7855 行）只走 `0x4e` 并按 custom ID 查 renderer；默认绘制、ghost、选择提示、foundry 可见性的部分过滤同样按 legacy 类型。声明式 sprite 使用独立外观路径。 | 分开处理记录→类型与按类型查 renderer。 |
| `tc.component.input` | render/dispatch 以 `instanceHandleOf(customId, id)` 建目标，命中目标和回调与 legacy handle、renderer 绑定。 | 复用原版 interactables 收集和分派，目标携带内部类型与永久 ID。 |
| `tc.component.geometry` | 静态 prototype / pins 已能按 kind 读取；实例 footprint、棋盘命中 detour、实例几何更新、选择提示过滤仍有 `0x4e` 边界。 | 原型几何沿现有通路，实例几何需要内部身份查找。 |
| C++ 仿真和生命周期 | `supportedScaffold`、logic 注册和 codegen 桥按 custom ID。`Binding`、`bindingKeys`、`instanceHandleOf`、配置和生命周期派发以 `(customId, instance)` 关联。独立 Simplex 使用另一张以 kind 索引的程序表。 | 将仿真后端选择独立于类型身份。旧 C++ 回调和生命周期 ABI 继续走 legacy 适配器。 |
| 邻接路径 | `executeCommand` 的自定义 duplicate/delete、Mod 缺失救援、旧 custom-tail 的 clipboard 和 undo 观察器均有旧身份假设。板级通用句柄的记录读取只给 `0x4e` 暴露 custom prototype ID。 | 标记原版通用操作与仅面向旧 SDK 的命令边界。 |
| 原版范围选择 | `select_range → select_component` 的非 `0x4e` 分支进入 `get_selection`。它用当前 kind 索引原版 125 项缓存，有独立上限检查。 | 优先审计原版 cache miss 的几何计算、复用条件与失效点，扩展这一入口对独立原型的支持。 |

建议内部入口返回 `LegacyCustomType(customId)` 或 `IndependentKindIdentity(modId, localId)`。其中独立类型稳定身份为 `(Mod ID, local ID)`。实例键使用活动棋盘内的原版永久 ID，并在查找时核对类型。当前 kind 仅用于原型表、菜单和仿真分派；对应的配置适配器和仿真后端分别由已注册类型提供。旧 SDK 的 custom ID、句柄以及可观测行为继续由 legacy 适配器提供。

## D · 更新与事务

| 操作 | 证据和范围 |
| --- | --- |
| 仅重绘 | **静态确认**原版有 `redraw_static_value`、`redraw_component_buttons` 等 mesh 路径。当前实验没量化该类操作的 upgrade 与 repaint 时序。 |
| 瞬时仿真输入 | **静态确认** `handle_push_button` 调用 `simulator_push_button`，释放走对应仿真路径。未见这条按压分支写棋盘配置。录制/链接动作本轮未动态测量。 |
| 持久化配置修改 | **静态确认** `config_label_direction` 的一条设置写回路径调用 `0x21`（`0x1403916c2`），`config_checkbox...u8033` 一条路径调用 `0x20`（`0x140398697`），另一个 `config_checkbox...u10188` 分支调用 `0x30`（`0x14039b1f1`）。直接 `set_setting` 限于槽写回。各分支是否进原版历史需分别量。 |
| 逻辑配置与缓冲区 | **静态确认** `handle_edit_buffer` 在 `set_component_init_file` 后请求 `0x30`（`0x1403414bb`）。RAM 非零数据的重新初始化待实测。 |
| 位宽 | **实机确认** Bit size handler 的原版入口、返回码、运行时字段和编译产物。**静态确认** 原版成功返回后以 presenter `+0x1a3b8` 请求 `0x30`（`0x140350197`）。保存与模拟事件记在 `events.txt`，生成源码和 Loader JIT 日志为整板编译证据。 |
| 几何/原型和选择 | **静态确认** 正常范围选择在 `select_range` 完成后请求 `0x12`（`0x140340d2e`），独立 kind 越界时提前失败。修改类型几何仍需单独核对位图、占地索引和交互缓存的重建，通用 upgrade 参数未确认。 |

`0x12/0x13/0x14` 在之前样本中出现。此次未给这些值命名。`upgrade` 包含状态比较和分派，已有代码路径不足以把数值一一等同于某个幂等动作。

## E · 下一阶段的最小生产修改条件

1. 优先处理两个已复现的原版接点。保存重开已有隔离 A/B，最小生产改动是将已确认的头部模式交回原版，完整模式保留现有类型恢复和检查，再将三组隔离夹具加入回归。范围选择先核对 `get_selection` 的 cache miss、引用所有权和失效机制，继续复用 `PROTOTYPES` 与 `process_prototype`。在原版分配和事务证实后，再接入槽初始化和配置 codec。
2. 优先落实内部类型解析，先接一个消费者，例如 `board.component_panel` 的选中记录。沿现有 SDK 向旧 Mod 提供原 custom ID 行为。独立类型从其稳定标识查到注册项，实例从活动棋盘记录解析。
3. 以一个动态引脚类型做最小生产试点。声明表达原版标记，使用经审计的原型能力位值。原版 Bit size、Component Record、历史和 upgrade 继续负责尺寸。Simplex 编译边界必须用同一有效宽度实例化签名、入参、输出及有状态布局。重编译和初始化策略由各仿真后端处理，RAM 数据保留与迁移需要独立证据。
4. 原生 settings 完成生命周期后用于配置。若有具体类型或迁移断点，再给现有 sidecar 加 `(永久 ID, 稳定类型, schema, payload)`，继续使用 circuit SHA-256、现有原子替换和事务恢复。侧车数据须由原版同一个变更动作携带前后值或可恢复引用，粘贴从原版剪贴记录取配置并绑定新永久 ID，删除/撤销从相同历史项恢复旧 ID 和数据。只有原版历史动作的安全接点确认后才实现；否则仍为设计提案。

独立验收项保留原状态。选中边界 **BLOCKED**，V5 菜单/抽屉/ghost 三表面图片回归 **BLOCKED**。104 个原版内置画布均为奇数格宽高，原版偶数对照 **N/A**。声明式 12×5、旋转和记录点验证仍按自身验收保留。参见原工作树 `docs/research/component-appearance.md`。

### 证据索引

| 路径（`build/phase0/` 下） | 结果 |
| --- | --- |
| `run-b4eebfce` | 无原型能力修改对照。脚本 0，游戏 0，v16 检查 0。`samples/measurements.txt`、`events.txt`、`board.bmp`、`saved-v16.json`、`game/native-logic-source*.txt`。 |
| `run-c0982e84` | 允许独立夹具位宽和接线对照。脚本、游戏和 v16 检查为 0。保存中含两个不同 settings 及两条导线。 |
| `run-e419c163` | 两线段接线对照，含位宽 handler 返回前后的导线字节。脚本、游戏及 v16 检查为 0。该轮用仿真 SDK 请求步进时缺少活动仿真模型。 |
| `run-5e49079a` | 用原版 Step 启动后确认 Counter 改宽前和改宽后首周期。该轮只接成 NOT 输出的一条线，独立位宽、存档和运行态测量均有日志。脚本、游戏及 v16 检查为 0。 |
| `run-e496ab20` | 同一 profile 加排序夹具重开。脚本 1，游戏 0，`samples/done.txt` 为 FAIL，加载错误在 `loader.log`。 |
| `run-e3abc555`、`run-962aaec3` | 固定 kind 的非空槽与零槽对照。两个脚本均 1，游戏均 0；零槽对照生成步骤为 0，见 `seed-zero-settings.json`。 |
| `run-fff12bb2` | 原 Loader 的 v16 解析模式跟踪，游戏 0，探针断言失败。 |
| `run-aa342c14` | 隔离 `-O1` 构建启动异常，游戏 1，未进入棋盘。 |
| `run-ff26c89c`、`run-fc0ec10f`、`run-8c77e449` | 隔离 `-O2` 构建，原样、kind 重分配及不同槽数的重开，三个游戏、脚本和 v16 检查均 0。 |
| `run-21e06946`、`run-ebc90497`、`run-f7735841` | 零槽、固定声明位宽规整、恢复动态原型能力后重开。游戏、脚本和 v16 检查均 0。 |
| `run-c7ea76ae` | 绕过先选中的删除尝试，目标仍在，脚本 1，游戏 0。 |
| `run-c2606ffb`、`run-6203d684` | 选择框阻塞。脚本均 1，游戏依次退出 1、86。`run-6203d684/samples/measurements.txt` 记录索引、上限及原版调用栈。 |
| `run-290e07bd` | 原版 handler 未收到点击的早期对照。脚本 1，游戏 0，后置 settings 写入没有跟随放置撤销/重做快照。 |
| `symbols.txt`、`disassembly.txt` | 对本轮 EXE 的 COFF 表与原版反汇编。 |

复现入口见 `tests/phase0-native-contract-playtest.ps1`，并给 `-GameSource` 指定哈希匹配的游戏副本、给 `-LoaderRepository` 指定独立 kind 工作树。`-EnableFixtureWidth -WireControl -MeasureCounter` 增加原型能力、连线和运行态对照，`-ReopenProfile` 用已保存的 `home` 副本重开，`-ReassignKind` 启用排序夹具，`-ClearFixtureSettings` 或 `-VaryFixtureSettings` 仅编辑复制的 profile。`-LoaderBinary` 选用隔离 A/B 构建，其路径为 `build/phase0/parser-mode-control/tc-loader-o2.dll`，SHA-256 为 `c55a74963c8145f0fe8d4da1b64558ab7a8c9a4e3a5a3e470ec1d52e67db81f0`。运行目录中的 `exit-codes.txt` 区分编译、应用 Mod、游戏进程和存档检查的退出状态。既有正对照的报告保存在独立 kind 工作树的 `build/test-results/declarative-components-945dba652e82404e978d5ecb9e24be3e`，脚本退出码为 0。
