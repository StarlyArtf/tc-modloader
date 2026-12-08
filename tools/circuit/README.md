# 电路与网表工具

从仓库根目录运行。工具按用途选用，读写电路格式的代码由同目录的 `circuit_format.py` 共用。

| 用途 | 入口 |
|---|---|
| 读取或检查电路定义 | `circuit_format.py`、`definition-check.py`、`definition-layout.py` |
| 查看网表、引脚及位宽 | `netlist-view.py`、`pin-slots.py`、`kind-wire-widths.py` |
| 生成测试电路 | `kind-fixture.py`、`level-circuit.py`、`sandbox-sim-boards.py` |
| 核对内置元件覆盖、生成引脚表 | `kind-coverage.py`、`kind-pins.py` |

```powershell
python tools/circuit/circuit_format.py --help
python tools/circuit/kind-fixture.py --help
python tools/circuit/kind-pins.py --check
```

`kind-pins.py --check` 需要事先导出 `build/kinds.txt`。相关背景见[元件覆盖率记录](../../docs/research/simcore-kind-coverage.md)。
