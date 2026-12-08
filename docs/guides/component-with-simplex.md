# 编写由游戏编译的 Mod 元件

新元件优先在整板编译过程中发射自己的 Simplex 计算，由游戏原生编译并执行。元件仍可挂载在游戏的自定义元件目录下。目录、类型身份与存档属于注册方式，计算方式可以独立选择。

## 从无状态组合逻辑开始

现有的 [TC-Verilog SDK](../sdk/tc-verilog.md) 可以把符合条件的组合逻辑降成 Simplex 表达式。例如：

```verilog
module mod_and(input wire a, input wire b, output wire y);
    assign y = a & b;
endmodule
```

按 [TC-Verilog 项目注册说明](../sdk/tc-verilog.md#磁盘项目与持久工作区)注册元件。支持内联的定义带有 `TC_COMPONENT_TYPE_INLINE_EXPRESSIONS`。加载器在生成整板程序时，将该元件的逻辑发射到 `CYCLE` 和 `REFRESH`，交给游戏编译。

## 确认走的是内联路径

1. 查看注册日志中的 `jit=inline`。
2. 在隔离游戏副本里接线，检查 AND 的四组输入及暂停时的刷新。
3. 必要时设置 `TC_MODLOADER_DUMP_SOURCE=1`，检查生成程序里该元件的输出表达式。确认这一输出使用内联计算。一块板可以同时包含其他使用 `tc_logic_*` 的回调元件。
4. 保存并重开，核对元件身份、连线和输出。

当前内联范围是可完整求值的无状态二态组合逻辑。修改内联程序需要重新注册并重新编译电路，通常通过重启游戏完成。寄存器、RAM、三态等超出内联范围的模块，仍可由 TC-Verilog 的 V3 回调执行。需要插件自有运行时逻辑时，可选择 [C++ 回调](component-with-cpp-logic.md)。
