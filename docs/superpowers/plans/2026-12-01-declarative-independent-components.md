# 声明式独立元件实施计划

> 实施时用 superpowers:executing-plans 逐项执行。每项先运行预期失败的用例，再实现和复测。勾选以测试结果为准。

**目标**　一个 Mod 包可以发布多种独立元件。作者为每种元件提供自己的 YAML、PNG 和可选的 Simplex 源码，能做组合逻辑、时序逻辑、RAM 和三态元件。

**架构**　包读取层保留元件私有资源，声明解析层生成独立注册表使用的定义，游戏接入层为扩展 kind 提供原型和仿真代码。保存和重开继续由稳定身份及现有 v16 绑定流程负责。

**技术栈**　Windows x64、C++17、MinGW、现有 ZIP/WIC 代码、游戏 Simplex 编译器、PowerShell 测试。

**设计**　[声明式独立 Mod 元件](../specs/2026-12-01-declarative-independent-components-design.md)

## 实施约束

- `components/<元件目录>/component.yaml` 一目录一元件。资源相对该目录解析。独立槽位为 `125–255`，长期身份为 `(Mod ID, kind.id)`。
- 沿用现有游戏构建兼容检查、安全模式、v16 配对存档和 Mod 失败回收。包内 PNG、YAML、Simplex 作为私有数据读取。纯声明包可以省略 `native`。
- 使用 `D:/p` 的游戏 2.1.334 和已验证的原版 `compile.dll`。不使用用户 Steam 安装中的修改版 DLL。每轮游戏用例通过 `Invoke-GamePlaytestRound` 共用一份副本，结束后关闭本轮进程、在 `finally` 清理副本，只保留报告。
- 无状态 Simplex 是一个集成里程碑。状态、RAM 和三态验收通过后才算完成。

## 优先检查的失败场景

- 同名贴图和源码必须取自各自目录，指向兄弟目录的路径必须明确失败。任务 1 和 3。
- 同包第二个元件出错时，第一个也不出现在菜单，编号及资源可回收。任务 2 和 3。
- 不同 Mod 声明相同的本地 ID、文件名和 Simplex 辅助函数名时各自生效。任务 4。
- 同拍反馈、重新编译和重复刷新不能让状态多走一拍，也不能串到另一实例。任务 5。
- 保存后换目录名、换槽位仍按稳定身份恢复，缺失定义交由原有缺失依赖路径处理。任务 7。

## 任务 1　打包和发现

**位置**　`tools/ReleaseTools.psm1`、`src/core.hpp`。新增 `tests/declarative-component-package.ps1`。

- [x] 构造 format 2 的纯声明包，两个元件的文件都叫 `component.yaml`、`sprite.png` 和 `logic.si`。用 `tools/Pack-Mod.ps1` 打包后通过现有 `Core::scan` 入口读取。断言两套字节均保留，`Mod::files` 为空，包可正常启用。先运行并确认当前路径白名单拒绝该包。
- [x] 让 `Read-TcModArchive` 和 `Core::scan` 同时接受 `components/`。为 `Mod` 增加 `std::map<std::string,std::string> components`，以完整归档路径为键。format 2 有声明或资源内容即可，存在 `native/` 文件时仍要求有效原生入口。沿用归档大小、路径及忽略大小写的重名检查。将组件包纳入已启用包的摘要核对，覆盖包内容替换后重新应用的流程。
- [x] 通过 `pwsh -File tests/declarative-component-package.ps1` 复测。检查普通资源包、原生包和没有有效负载的包仍各自按原规则处理。组件文件不进入游戏资源覆盖列表。

## 任务 2　声明解析和整包注册

**位置**　新增 `src/declarative_components.hpp`、`tests/declarative-components.cpp` 及同名 PowerShell 入口。修改 `src/independent_kinds.hpp`、`src/native.hpp`、`build.ps1`。

- [x] 写解析测试，断言示例得到本地 ID 9、矩形 `(0,-1,5,3)`、第一脚 `(-1,-2)`、四输入两输出和正确的资源字节。覆盖两个直接子目录、重复本地 ID、错误位宽、缺 PNG、越界路径、重复 YAML 键和同时填写两种仿真定义。先运行并确认入口尚不存在。
- [x] 实现 `parseComponents(const Mod&) -> std::vector<DeclarativeComponent>`。用随构建固定版本的 YAML 解析库读取标准块写法和行内映射，由 Loader 校验字段及类型。解析结果保留身份、几何、PNG、仿真定义和用于诊断的归档路径。只扫描直接子目录的 `component.yaml`，使用经校验的归档键查找当前目录资源。
- [ ] 将独立类型定义扩展为原版别名和自有定义两种。继续用 `Registry::stage/publish/reject` 管理编号。修改 `NativeRuntime::boot` 的 Mod 加载分支，让有声明的 Mod 即使没有 DLL 也能注册。对含 DLL 的包，先运行其加载入口以注册按 Mod 隔离的命名处理器，再解析处理器引用。所有定义和产品资源就绪后统一发布。同包失败回收暂存编号、原型、贴图及处理器。
- [x] 运行 `pwsh -File tests/declarative-components.ps1` 和 `pwsh -File tests/independent-kinds.ps1`。断言第二项失败时没有任何已发布定义，原有 AND 别名仍可注册。

## 任务 3　原版原型、贴图与接线

**位置**　`src/independent_kind_menu.hpp`、`src/native_component.hpp`、`src/component_geometry.hpp`、`src/ui_texture.hpp`、`src/native.hpp`。新增包级测试夹具和 `tests/declarative-components-playtest.ps1`。

- [ ] 为测试驱动增加几何和外观用例。按扩展 kind 读取原型，断言四次旋转时矩形、六个脚和实际选中区域一致，并能在伸出占地的脚接上线。使用两张同名、颜色各异的 PNG 验证菜单和棋盘的实例查找。先确认目前的别名原型无法满足测试。
- [ ] 复用现有几何与引脚构造及 WIC 图片加载。在独立原型查询处按注册定义返回由 Loader 持有的原型。将图片按类型和 Mod 所有者绑定，使用放置点居中及每格 20 像素。放置、旋转、碰撞和接线共用同一份几何数据。
- [ ] 复跑几何用例，确认仍以扩展 kind 记录，不落到自定义容器编号。以原版 AND 和独立 AND 覆盖兼容回归。该阶段的游戏用例集中在同一轮沙箱内。

## 任务 4　组合 Simplex 接入整板编译

**位置**　新增 `src/independent_kind_simplex.hpp`。修改 `src/independent_kind_menu.hpp`、`src/native_logic.hpp` 和包级测试夹具。

- [ ] 在受支持版本上先做最小编译探针。验证 `add_circuit_code` 能为扩展 kind 提供输入和输出，在同一次整板编译中插入一次顶层函数，多个实例能以不同参数调用。单输出 `U1` 与返回 `out0/out1` 的结构体各有一个断言。保存生成的 Simplex 作为证据。
- [ ] 将生成器的一次编译上下文用于类型定义去重、实例连线和诊断映射。只解析入口签名及符号作用域所需的信息，重命名按 Mod 和 kind 隔离，函数体由原版 `compile.dll` 编译。同类型多个实例共同使用函数定义，各自写回输出槽。复用已有内联表达式能力。显式选择 `handler` 时把独立 kind 的输入输出交给同 Mod 的处理器。
- [ ] 在包级实机脚本中加入 16 组输入真值表，分别测试外部 `.si`、内联表达式和等价回调。验证同类型两实例及两个 Mod 的同名顶层符号均无串扰。坏签名在注册时报出声明，函数体编译失败能定位到来源，Simplex 路径的回调次数为零。新增步骤只在已经核验的游戏和编译器上执行。

## 任务 5　实例状态、时序与 RAM

**位置**　`src/independent_kind_simplex.hpp`、`src/native_logic.hpp`、`src/simulation_jit.hpp` 和包级测试驱动。

- [ ] 先在原版编译器验证 `State`、实例状态的存取、固定数组和复位调用。用真游戏确定周期入口和暂停刷新入口。构造两个 D 触发器串联，输入为 1 时第一个上升沿得到 `(1,0)`，下一次上升沿得到 `(1,1)`，中间重复刷新得到相同读数。先确认当前无状态入口无法通过。
- [ ] 为每个实例在板级仿真拥有独立的状态，并以仿真生命周期管理。生成器按 `reset`、`step`、`evaluate` 或 `evaluate_outN` 的契约生成调用。输出先读取已提交的旧状态，待稳定输入得到后为每个实例计算一次下一状态，最后统一提交。刷新只读。用独立的周期阶段处理 `step`，允许只有周期副作用而当前无输出消费者的实例继续推进。
- [ ] 依照求值签名落下每路即时依赖。验证寄存器反馈可运行，RAM 改变读地址会立即改变输出，写入只在约定边沿和使能同时满足时发生。对两颗 RAM 写不同值，确认独立，重启仿真后都按 `reset` 初始化。用计数器验证多拍计数及暂停刷新。保存原理图的契约继续由现有 v16 流程处理。

## 任务 6　三态接口

**位置**　`src/independent_kind_simplex.hpp`、`src/native_logic.hpp` 和包级测试驱动。

- [ ] 先用原版三态器件或既有驱动掩码通路建立参照结果，记录单方驱动、双方释放和相反值同时驱动的行为。
- [ ] 给 Simplex 入口增加显式读取输入是否被驱动及返回输出驱动使能的约定。在现有游戏引脚语义上实现整脚驱动或释放。先用一个极小的编译夹具把具体入口签名、类型和编译器表现写回设计，再将该契约接入独立生成器和作者示例。
- [ ] 比对新元件与参照结果，覆盖收到 `Z` 时的读数、主动释放和游戏原有的冲突处理。重复执行暂停刷新和周期测试。

## 任务 7　存档往返与交付验收

**位置**　`src/independent_kind_save.hpp`、`src/independent_kind_v16.hpp`、`tests/declarative-components-playtest.ps1`、`tests/test-catalog.json`。

- [x] 保存两个独立元件并核对 `circuit.data.tcmod.json` 的稳定身份。重命名一个元件目录并加入另一 Mod 后重开，检查两个重新分配的类型、实例 ID、连线和仿真结果。删去一项声明再重开，检查缺失依赖诊断和存档文件摘要。
- [ ] 实机检查旋转和贴图随存档恢复。优先复用现有读取和保存逻辑，仅修复新增定义触发的回归。
- [ ] 执行 `pwsh -File tests/independent-kind-save.ps1` 后运行 `pwsh -File build.ps1`，再用 `pwsh -File tests/declarative-components-playtest.ps1 -GameSource D:/p` 汇总本轮全部实机用例。在报告中记录真值表、触发器、计数器、RAM、三态、回调、存档及原版与独立 AND 的回归结果，确认沙箱已经删除。
