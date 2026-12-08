# TC Mod Loader 文档

根目录 `README.md` 是项目入口。本页记录各方向的现状，并提供使用指南与历史材料的入口。

## 项目现状

TC Mod Loader 的发布主线是 Windows x64 加载器、安装器、CLI、Mod SDK 和随附示例。当前版本见[版本说明](releases/0.8.5.md)。

| 入口 | 内容 |
|---|---|
| [开发路线](roadmap.md) | 发布主线、当前研发重点与验收范围 |
| [编译期 Simplex 元件](guides/component-with-simplex.md) | 当前重点，先用自定义元件挂载验收 AND |
| [独立 Mod 元件编号](workstreams/independent-components.md) | 单独验证类型身份、菜单和存档 |
| [TC-Verilog 离线元件包](workstreams/offline-verilog.md) | 独立编译与打包设计 |
| [沙盒独立仿真](workstreams/sandbox-simulator.md) | 独立内核及沙盒接入 |
| [独立 JIT 优化工具](workstreams/jit-optimizer.md) | 游戏外使用的仿真代码优化 CLI |
| [历史计划与交接](archive/README.md) | 早期计划、已完成阶段与搁置事项 |

## 我该看哪一篇

| 你的目标 | 文档 |
|---|---|
| 安装、升级、卸载、存档隔离、兼容性 | [install.md](install.md) |
| 打包或发布一个 Mod（含原生插件） | [mod-format.md](mod-format.md) |
| 随附示例怎么用 | [examples.md](examples.md) |
| 写第一个原生 Mod | [guides/first-native-mod.md](guides/first-native-mod.md) |
| 编写由游戏原生编译器执行的 Mod 元件 | [编译期 Simplex 指南](guides/component-with-simplex.md) |
| 选择 C++ 运行时回调 | [C++ 回调教程](guides/component-with-cpp-logic.md) |
| SDK 总览、头文件地图、编译打包 | [sdk/README.md](sdk/README.md) |
| 命令总线：排队修改、状态与错误 | [sdk/commands.md](sdk/commands.md) |
| 游戏生命周期与结构/选择变化事件 | [sdk/lifecycle.md](sdk/lifecycle.md) |
| 事务预检、原生撤销/重做与保存屏障 | [sdk/transactions.md](sdk/transactions.md) |
| 宿主 API、Hook、线程与生命周期 | [sdk/host-api.md](sdk/host-api.md) |
| 版本化游戏服务与 Board 句柄 | [sdk/services.md](sdk/services.md) |
| Mod 自己的全局设置、随存档数据与 schema 迁移 | [sdk/mod-storage.md](sdk/mod-storage.md) |
| 统一声明式 Mod 设置页 | [sdk/mod-settings.md](sdk/mod-settings.md) |
| 元件原型、电路导入、内置表、代价与延迟 | [sdk/game-model.md](sdk/game-model.md) |
| 原生逻辑回调（形状、位宽、相位） | [sdk/custom-logic.md](sdk/custom-logic.md) |
| 用可综合 Verilog 编写元件逻辑（寄存器、RAM、三态） | [sdk/tc-verilog.md](sdk/tc-verilog.md) |
| 插件界面（面板、控件、视口、热键） | [sdk/ui.md](sdk/ui.md) |
| 仿真、board、导线、存档、游戏状态 | [sdk/simulation.md](sdk/simulation.md) |
| 上限与约束速查 | [reference/limits.md](reference/limits.md) |
| 加载器能力（插件能拿到什么、包怎么声明） | [reference/capabilities.md](reference/capabilities.md) |
| 符号别名与钩子链（多个 Mod 共用同一个游戏函数） | [reference/symbols.md](reference/symbols.md) |
| 日志与故障排查 | [reference/diagnostics.md](reference/diagnostics.md) |
| 未使用接口登记（已交付、当前没人用、怎么接回来） | [reference/unused-interfaces.md](reference/unused-interfaces.md) |
| 验证体系、场景清单、复现命令 | [verification.md](verification.md) |
| 电路格式、网表检查和测试电路生成 | 源码仓库的 `tools/circuit/README.md` |
| 游戏兼容性画像、离线识别与 SDK ABI 基线 | [compatibility.md](compatibility.md) |
| 维护者发布加载器、确定性打包、发布清单 | [releasing.md](releasing.md) |
| 版本历史 | [changelog.md](changelog.md) |

## 目录结构

```text
docs/
  roadmap.md       发布主线和当前研发重点
  workstreams/     各技术方向的入口
  archive/         历史计划和交接
  guides/          按步骤使用指南
  sdk/             SDK 接口文档
  reference/       速查表和诊断
  releases/        版本说明
  research/        内部研究与验证记录
  superpowers/     设计文档与阶段实施计划
```

源码仓库中的 `examples/<名称>/` 保存示例源码和专用构建脚本，`tools/circuit/` 保存电路格式、网表及测试电路工具。构建和分发产物分别写入 `build/` 和 `dist/`。

## 用词约定

- “游戏”：Windows x64《Turing Complete》2.1.334 的指定构建（哈希见 [install.md](install.md)）。
- “加载器”：TC Mod Loader，安装后以 `game_engine.dll` 代理身份进入游戏进程。
- “原生插件 / 原生 Mod”：含 DLL 的 `format: 2` 包；`format: 1` 是纯资源包。
- “元件定义 / 定义文件”：描述一个电路封装元件的 `circuit.data` 序列化内容。
- 所有“已验证”结论都指在隔离游戏副本 + 独立存档中真机跑过；证据与复现见
  [verification.md](verification.md)。
