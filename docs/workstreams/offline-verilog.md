# TC-Verilog 离线元件包

**状态：设计已记录，单独排期。** 现有 SDK 已可通过[编译期 Simplex 路径](../guides/component-with-simplex.md)执行符合条件的组合元件。离线方向是在游戏外把 Verilog 源文件与元件清单编译成可分发的 `.mod`，由加载器读取并注册产物。

[离线打包设计](../superpowers/specs/2026-11-30-tc-verilog-offline-components-design.md)记录了编译器、包格式和加载器的职责。首个验收对象是无状态字节加法器，覆盖离线打包、游戏内放置和保存重开。
