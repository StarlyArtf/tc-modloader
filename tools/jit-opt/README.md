# TC JIT Optimizer

Windows x64 的离线机器码优化工具，复用 TC Mod Loader 的仿真优化规则和 HDE64 解码器。解压后可直接运行，无需安装游戏、Mod Loader 或 MinGW。

```powershell
.\tc-jit-opt.exe .\simulation.bin 0x2130 .\simulation-opt.bin
```

输入是裸 x64 仿真机器码。第二个参数是相对第一个机器码字节的入口偏移，支持十进制和 `0x` 十六进制。上面的偏移仅为示例，应替换为对应输入的实际入口。若捕获的文件带有 `compile.dll` 协议的 8 字节头，须先剥掉头。也可传入从游戏 JIT 执行入口截获的裸机器码。

成功时，标准输出报告 `status`、十进制的 `entry` 和输入输出字节数。下游执行改写产物时使用报告的 `entry`。`status=unchanged` 表示工具输出了原机器码和入口，可能是没有规则命中，也可能是优化器无法安全处理其布局。已有的输出文件会保留，命令返回非零。

## 优化 simplexc 产物

用 `simplexc-cli` 编译输入，同时导出节布局。例如在 `tc-toolkit` 仓库根目录运行：

```powershell
.\simplexc\build\simplexc_cli.exe --src .\circuit.si --stdlib .\simplexc\corpus\stdlib_prefix.si --out .\circuit.bin --offsets-out .\circuit.offsets
.\tc-jit-opt.exe --simplexc .\circuit.bin .\circuit.offsets .\circuit-opt.bin
```

`--simplexc` 读取含 8 字节头的完整文件，并校验 `.offsets` 的 SHA-256。工具从入口跟踪能确定的跳转和调用，只在直线代码段内改写，段内空余字节用 NOP 填充。输出仍是完整 blob，文件长度、入口偏移和外部桩偏移保持一致。若差分宿主需要 `.entry` 和 `.stubs`，可按新文件名复制原 sidecar。原 `.offsets` 记录的是输入文件的指纹，段内指令位置也可能已变化，因此原调试映射只用于输入文件。

`rewritten_regions` 报告改写的直线代码段数。无法确认的间接控制流或指令布局会使工具原样输出，并报告 `reason=unsupported_control_flow_or_encoding`。`status=optimized` 表示有代码改写，实际提速仍取决于电路和生成代码。游戏内自动使用需要调用方将结果接回仿真执行链路。

## 从源码构建

在仓库根目录运行下列命令。构建使用 MSYS2 的 UCRT64 MinGW 工具链，可用 `TC_MINGW_BIN` 指定工具目录。可执行文件和含许可证的 ZIP 包写入 `dist`。

```powershell
.\tools\jit-opt\build.ps1
python .\tests\simulation-jit-cli.py .\dist\tc-jit-opt.exe
```
