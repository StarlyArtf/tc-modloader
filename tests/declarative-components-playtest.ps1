param(
    [string]$GameSource = 'D:/p',
    [ValidateSet('source', 'inline', 'multi', 'state', 'chain', 'counter',
        'counter1', 'counter2', 'counter4', 'counter7', 'counter8', 'counter9',
        'counter16', 'counter32', 'counter64', 'ramone', 'dualram', 'ram-u1',
        'ram-u8', 'ram-u16', 'ram-u32', 'ram-u64', 'ram-large-u1',
        'dualram-multiwidth', 'dualram-same-kind', 'reopen', 'reopen-dualram', 'missing-dualram-kind')]
    [string[]]$Cases = @('source', 'reopen', 'inline', 'multi', 'state', 'chain', 'counter',
        'ramone', 'dualram', 'reopen-dualram', 'missing-dualram-kind')
)

$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'game-playtest-round.ps1')
$repository = Split-Path $PSScriptRoot
$compiler = if ($env:TC_MINGW_BIN) { $env:TC_MINGW_BIN } else { 'C:/msys64/ucrt64/bin' }
$verifiedCompiler = '95a1de0c1cda0844946435a846e64b45a18af5575221c3dab169074b91e60aec'
if ((Get-FileHash -LiteralPath (Join-Path $GameSource 'compile.dll') -Algorithm SHA256).Hash -ne $verifiedCompiler) {
    throw 'The game source does not have the verified 2.1.334 Simplex compiler'
}

function New-CounterSource([int]$bits) {
    $modulus = [Numerics.BigInteger]::Pow(2, $bits)
    $edgeStart = $modulus / 2 - 1
    $wrapStart = $modulus - 2
    $edgeLiteral = '0x' + $edgeStart.ToString('x')
    $wrapLiteral = '0x' + $wrapStart.ToString('x')
    $checks = foreach ($tick in 0..4) {
        $expectedCount = '0x' + ($tick % $modulus).ToString('x')
        $expectedEdge = '0x' + (($edgeStart + $tick) % $modulus).ToString('x')
        $expectedWrap = '0x' + (($wrapStart + $tick) % $modulus).ToString('x')
        "    if state.ticks == (U8 $tick) && (state.count != (U$bits $expectedCount) || state.edge != (U$bits $expectedEdge) || state.wrap != (U$bits $expectedWrap)) { return result ^ (U1 1) }"
    }
    @"
type State Struct {count: U$bits, edge: U$bits, wrap: U$bits, ticks: U8,}
def reset(`$state: State) None {
    state.count = U$bits 0
    state.edge = U$bits $edgeLiteral
    state.wrap = U$bits $wrapLiteral
    state.ticks = U8 0
}
def next_count(value: U$bits) U$bits { return value + (U$bits 1) }
def step(`$state: State, a: U1, b: U1) None {
    state.count = next_count(state.count)
    state.edge = next_count(state.edge)
    state.wrap = next_count(state.wrap)
    state.ticks += U8 1
}
def evaluate(state: State) U1 {
    let result = U1 (state.count & (U$bits 1))
$($checks -join "`n")
    return result
}
"@
}

function New-RamSource([int]$bits, [int]$capacity) {
    $values = switch ($bits) {
        1 { @{ first = '1'; second = '0'; overwrite = '1'; last = '1' } }
        8 { @{ first = '0x12'; second = '0xA5'; overwrite = '0x5A'; last = '0x81' } }
        16 { @{ first = '0x1234'; second = '0xA5C3'; overwrite = '0x5A3C'; last = '0x8101' } }
        32 { @{ first = '0x12345678'; second = '0xA5C3F00D'; overwrite = '0x5A3C0FF0'; last = '0x8100FFFF' } }
        64 { @{ first = '0x0123456789ABCDEF'; second = '0xA5C3F00DDEADBEEF'; overwrite = '0x5A3C0FF012345678'; last = '0x81000000FFFFFFFF' } }
        default { throw "Unsupported RAM width: $bits" }
    }
    @"
type State Struct {cells: Arr[U$bits], previous_a: U1, writes: U8, ok: U1,}
def allocate_cells(`$cells: Arr[U$bits], capacity: Int) None {
    cells = array(<U$bits>, capacity)
}
def write_cell(`$cells: Arr[U$bits], index: Int, value: U$bits) None {
    cells[index] = value
}
def read_cell(cells: Arr[U$bits], index: Int) U$bits {
    return cells[index]
}
def reset(`$state: State) None {
    allocate_cells(`$state.cells, $capacity)
    write_cell(`$state.cells, 2, U$bits 1)
    state.previous_a = U1 0
    state.writes = U8 0
    state.ok = U1 1
}
def step(`$state: State, a: U1, b: U1) None {
    if a == (U1 1) && state.previous_a == (U1 0) {
        if state.writes == (U8 0) {
            write_cell(`$state.cells, 0, U$bits $($values.first))
            write_cell(`$state.cells, 1, U$bits $($values.second))
            write_cell(`$state.cells, $($capacity - 1), U$bits $($values.last))
            write_cell(`$state.cells, 0, U$bits $($values.overwrite))
        }
        state.writes += U8 1
    }
    state.previous_a = a
}
def evaluate(state: State, in1: U1) U1 {
    if state.writes == (U8 0) {
        if read_cell(state.cells, 2) != (U$bits 1) { return U1 1 }
        if read_cell(state.cells, 0) != (U$bits 0) { return U1 1 }
        if read_cell(state.cells, 1) != (U$bits 0) { return U1 1 }
        if read_cell(state.cells, $($capacity - 1)) != (U$bits 0) { return U1 1 }
        return U1 0
    }
    if state.writes != U8 1 { return U1 0 }
    if state.ok == (U1 0) { return U1 0 }
    if read_cell(state.cells, 0) != U$bits $($values.overwrite) { return U1 0 }
    if read_cell(state.cells, 1) != U$bits $($values.second) { return U1 0 }
    if read_cell(state.cells, $($capacity - 1)) != U$bits $($values.last) { return U1 0 }
    var expected = U$bits $($values.overwrite)
    if in1 == (U1 1) { expected = U$bits $($values.second) }
    if read_cell(state.cells, Int in1) != expected { return U1 0 }
    return U1 1
}
"@
}

function New-RamZeroSource([int]$bits, [int]$capacity) {
    @"
type State Struct {cells: Arr[U$bits], started: U1,}
def reset(`$state: State) None {
    state.cells = array(<U$bits>, $capacity)
    state.started = U1 0
}
def step(`$state: State, a: U1, b: U1) None {
    state.started = U1 1
}
def evaluate(state: State, in1: U1) U1 {
    if state.started == (U1 0) { return U1 0 }
    if state.cells[0] != U$bits 0 { return U1 0 }
    if state.cells[1] != U$bits 0 { return U1 0 }
    if state.cells[$($capacity - 1)] != U$bits 0 { return U1 0 }
    return U1 1
}
"@
}

$sameKindRamSource = @'
type State Struct {cells: Arr[U8], previous: U1, written: U1, bank: U1,}
def reset($state: State) None {
    state.cells = array(<U8>, 128)
    state.cells[0] = U8 0x11
    state.cells[1] = U8 0x33
    state.previous = U1 0
    state.written = U1 0
    state.bank = U1 0
}
def step($state: State, clock: U1, bank: U1) None {
    if clock == (U1 1) && state.previous == (U1 0) {
        var data = U8 0xa5
        if bank == (U1 1) { data = U8 0x5a }
        state.cells[Int bank] = data
        state.written = U1 1
        state.bank = bank
    }
    state.previous = clock
}
def evaluate(state: State, in1: U1) U1 {
    var first = U8 0x11
    var second = U8 0x33
    if state.written == (U1 1) {
        if state.bank == (U1 0) { first = U8 0xa5 }
        if state.bank == (U1 1) { second = U8 0x5a }
    }
    let selected = state.cells[Int in1]
    var expected = first
    if in1 == (U1 1) { expected = second }
    if selected != expected || state.cells[0] != first || state.cells[1] != second { return state.written ^ (U1 1) }
    return state.written
}
'@

Invoke-GamePlaytestRound -Repository $repository -GameSource $GameSource -Name 'declarative-components' -Run {
    param($game, $sandbox, $report)
    $fixture = Join-Path $sandbox 'components-package'
    $probe = Join-Path $sandbox 'probe-package'
    New-Item -ItemType Directory -Force (Join-Path $fixture 'components/and'), (Join-Path $probe 'native') | Out-Null
    & "$compiler/g++.exe" -std=c++17 -O2 -static -shared -DTC_DECLARATIVE_COMPONENT_PROBE "-I$repository/sdk" `
        (Join-Path $PSScriptRoot 'independent-kind-sim-probe.cpp') -o (Join-Path $probe 'native/probe.dll')
    if ($LASTEXITCODE) { throw 'Could not compile the declarative simulation probe' }
    '{"format":2,"id":"test.declarative-probe","name":"Declarative probe","version":"1","native":{"api":1,"entry":"native/probe.dll"}}' |
        Set-Content -LiteralPath (Join-Path $probe 'mod.json')
    '{"format":2,"id":"test.declarative-and","name":"Declarative gates","version":"1"}' |
        Set-Content -LiteralPath (Join-Path $fixture 'mod.json')
    $yaml = @"
kind:
  id: 9
  name: Declarative AND
  geometry:
    rectangles: [{x: -1, y: -1, width: 3, height: 3}]
    inputs:
      - {x: -2, y: -1, bits: 1}
      - {x: -2, y: 1, bits: 1}
    outputs: [{x: 2, y: 0, bits: 1}]
  sprite: {resource: sprite}
  simulation: {simplex: {source: logic.si}}
"@
    $singleSource = @"
def evaluate(a: U1, b: U1) U1 {
    return a & b
}
"@
    $multiSource = @"
type Outputs Struct {out0: U1, out1: U1,}
def evaluate(a: U1, b: U1) Outputs {
    return Outputs {out0: a & b, out1: a ^ b}
}
"@
    $stateSource = @"
type State Struct {q: U1,}
def reset(`$state: State) None { state.q = U1 0 }
def step(`$state: State, a: U1, b: U1) None { state.q = state.q ^ (U1 1) }
def evaluate(state: State) U1 { return state.q }
"@
    $chainSource = @"
type State Struct {shift: U2,}
def reset(`$state: State) None { state.shift = U2 0 }
def step(`$state: State, a: U1, b: U1) None {
    state.shift = U2 ((state.shift << 1) | U2 a)
}
def evaluate(state: State) U1 { return U1 (state.shift >> 1) }
"@
    $ramOneSource = @"
type State Struct {cells: Arr[U1], previous_a: U1,}
def reset(`$state: State) None {
    state.cells = array(<U1>, 2)
    state.previous_a = U1 0
}
def step(`$state: State, a: U1, b: U1) None {
    if a == (U1 1) && state.previous_a == (U1 0) {
        state.cells[0] = U1 1
    }
    state.previous_a = a
}
def evaluate(state: State, in1: U1) U1 { return state.cells[Int in1] }
"@
    $ramZeroSource = @"
type State Struct {cells: Arr[U1],}
def reset(`$state: State) None { state.cells = array(<U1>, 2) }
def step(`$state: State, a: U1, b: U1) None { }
def evaluate(state: State, in1: U1) U1 { return state.cells[Int in1] }
"@
    [IO.File]::WriteAllBytes((Join-Path $fixture 'components/and/sprite.png'),
        [Convert]::FromBase64String('iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAQAAAC1HAwCAAAAC0lEQVR42mP8/x8AAwMCAO+aRFsAAAAASUVORK5CYII='))
    $pack = Join-Path $repository 'tools/Pack-Mod.ps1'
    & $pack -Source $probe -Output (Join-Path $game 'mods/probe.mod') | Out-Null
    $level = Join-Path $game 'campaign/bit_adder'
    $testScript = Join-Path $level 'test.si'
    $originalTest = [IO.File]::ReadAllText($testScript)
    $stateTest = @"
def get_input(cycle: Int) Input {
    return Input {a: U1 cycle, b: U1 (cycle >> 1)}
}
def check_output(cycle: Int, input: Input, output: Output) TestResult {
    if output.carry_is_z { return fail }
    if (cycle == 1 || cycle == 3) && output.carry != U1 1 { return fail }
    if (cycle == 0 || cycle == 2 || cycle == 4) && output.carry != U1 0 { return fail }
    if cycle == 4 { return win }
    return pass
}
"@
    $chainTest = @"
def get_input(cycle: Int) Input {
    return Input {a: U1 1, b: U1 0}
}
def check_output(cycle: Int, input: Input, output: Output) TestResult {
    if output.carry_is_z || output.carry != U1 (cycle >= 2) { return fail }
    if cycle == 4 { return win }
    return pass
}
"@
    $counterTest = @"
def get_input(cycle: Int) Input {
    return Input {a: U1 1, b: U1 0}
}
def check_output(cycle: Int, input: Input, output: Output) TestResult {
    if output.carry_is_z || output.carry != U1 (cycle & 1) { return fail }
    if cycle == 4 { return win }
    return pass
}
"@
    $ramOneTest = @"
def get_input(cycle: Int) Input {
    var a = U1 0
    var b = U1 0
    if cycle == 1 { a = U1 1 }
    if cycle == 3 { b = U1 1 }
    return Input {a: a, b: b}
}
def check_output(cycle: Int, input: Input, output: Output) TestResult {
    if output.carry_is_z { return fail }
    if cycle <= 1 && output.carry != U1 0 { return fail }
    if cycle == 2 && output.carry != U1 1 { return fail }
    if cycle == 3 && output.carry != U1 0 { return fail }
    if cycle == 4 && output.carry != U1 1 { return fail }
    if cycle == 4 { return win }
    return pass
}
"@
    $ramDualTest = @"
def get_input(cycle: Int) Input {
    var a = U1 0
    var b = U1 0
    if cycle == 1 { a = U1 1 }
    if cycle == 3 { b = U1 1 }
    return Input {a: a, b: b}
}
def check_output(cycle: Int, input: Input, output: Output) TestResult {
    if output.carry_is_z { return fail }
    if cycle <= 1 && output.carry != U1 0 { return fail }
    if cycle == 2 && output.carry != U1 1 { return fail }
    if cycle == 3 && output.carry != U1 0 { return fail }
    if cycle == 4 && output.carry != U1 1 { return fail }
    if output.sum_is_z || output.sum != U1 0 { return fail }
    if cycle == 4 { return win }
    return pass
}
"@
    $ramWidthTest = @"
def get_input(cycle: Int) Input {
    var a = U1 0
    var b = U1 0
    if cycle == 1 || cycle == 2 { a = U1 1 }
    if cycle == 3 || cycle == 4 { b = U1 1 }
    return Input {a: a, b: b}
}
def check_output(cycle: Int, input: Input, output: Output) TestResult {
    if output.carry_is_z { return fail }
    if cycle == 1 && output.carry != U1 0 { return fail }
    if cycle >= 2 && output.carry != U1 1 { return fail }
    if cycle == 4 { return win }
    return pass
}
"@
    $ramDualWidthTest = @"
def get_input(cycle: Int) Input {
    var a = U1 0
    var b = U1 0
    if cycle == 1 || cycle == 2 { a = U1 1 }
    if cycle == 3 || cycle == 4 { b = U1 1 }
    return Input {a: a, b: b}
}
def check_output(cycle: Int, input: Input, output: Output) TestResult {
    if output.carry_is_z || output.sum_is_z { return fail }
    if cycle == 4 && output.carry == U1 1 && output.sum == U1 1 { return win }
    if cycle == 4 { return fail }
    return pass
}
"@
    $savedIds = @{}
    foreach ($case in $Cases) {
        $reopen = $case -in 'reopen', 'reopen-dualram'
        $missing = $case -eq 'missing-dualram-kind'
        $variant = switch ($case) {
            'reopen' { 'source' }
            'reopen-dualram' { 'dualram' }
            'missing-dualram-kind' { 'dualram' }
            default { $case }
        }
        $kind = switch ($case) {
            'reopen' { 126 }
            # The order Mod takes 125 and ram-zero sorts before renamed in the package.
            'reopen-dualram' { 127 }
            default { 125 }
        }
        $secondKind = if ($variant -eq 'dualram-same-kind') { $kind } else { 126 }
        $phase = if ($reopen -or $missing) { 'reopen' } else { 'save' }
        $profile = Join-Path $sandbox "profile-$variant"
        $circuit = Join-Path $profile 'AppData/Roaming/Turing Complete Mods/profiles/default/schematics/bit_adder/Default/circuit.data'
        $sidecar = "$circuit.tcmod.json"
        if (($reopen -or $missing) -and !$savedIds.ContainsKey($variant)) {
            throw "Run $variant before $case"
        }
        $componentFolder = Join-Path $fixture 'components/and'
        if ($reopen) {
            Rename-Item -LiteralPath $componentFolder -NewName 'renamed'
            $componentFolder = Join-Path $fixture 'components/renamed'
        } elseif (Test-Path -LiteralPath (Join-Path $fixture 'components/renamed')) {
            Rename-Item -LiteralPath (Join-Path $fixture 'components/renamed') -NewName 'and'
        }
        $caseReport = (New-Item -ItemType Directory (Join-Path $report $case) -Force).FullName
        $secondFolder = Join-Path $fixture 'components/ram-zero'
        if (Test-Path -LiteralPath $secondFolder) {
            Remove-Item -LiteralPath $secondFolder -Recurse -Force
        }
        $secondDefinition = !$missing -and $variant -in 'dualram', 'dualram-multiwidth'
        if ($secondDefinition) {
            New-Item -ItemType Directory -Force $secondFolder | Out-Null
        }
        $ramWidth = switch ($variant) {
            'ram-u1' { 1 }
            'ram-u8' { 8 }
            'ram-u16' { 16 }
            'ram-u32' { 32 }
            'ram-u64' { 64 }
            'ram-large-u1' { 1 }
            'dualram-multiwidth' { 8 }
            'dualram-same-kind' { 8 }
            default { 0 }
        }
        $ramCapacity = switch ($variant) {
            'ram-u1' { 128 }
            'ram-u8' { 128 }
            'ram-u16' { 64 }
            'ram-u32' { 32 }
            'ram-u64' { 16 }
            'ram-large-u1' { 1024 }
            'dualram-multiwidth' { 128 }
            'dualram-same-kind' { 128 }
            default { 0 }
        }
        $counterWidth = if ($variant -eq 'counter') {
            4
        } elseif ($variant -match '^counter([0-9]+)$') {
            [int]$Matches[1]
        } else {
            0
        }
        $counterSource = if ($counterWidth) { New-CounterSource $counterWidth } else { $null }
        $declaration = switch ($variant) {
            'source' { $yaml }
            'state' { $yaml }
            'chain' { $yaml }
            'counter' { $yaml }
            'ramone' { $yaml }
            'dualram' { $yaml }
            'ram-u1' { $yaml }
            'ram-u8' { $yaml }
            'ram-u16' { $yaml }
            'ram-u32' { $yaml }
            'ram-u64' { $yaml }
            'ram-large-u1' { $yaml }
            'dualram-multiwidth' { $yaml }
            'dualram-same-kind' { $yaml }
            'inline' { $yaml.Replace('source: logic.si', 'outputs: ["in0 & in1"]') }
            'multi' { $yaml.Replace('outputs: [{x: 2, y: 0, bits: 1}]',
                'outputs: [{x: 2, y: 0, bits: 1}, {x: 2, y: -6, bits: 1}]') }
        }
        if ($counterWidth) { $declaration = $yaml }
        $declaration | Set-Content -LiteralPath (Join-Path $componentFolder 'component.yaml')
        $logicSource = if ($counterWidth) {
            $counterSource
        } elseif ($variant -eq 'dualram-same-kind') {
            $sameKindRamSource
        } elseif ($ramWidth) {
            New-RamSource $ramWidth $ramCapacity
        } else { switch ($variant) {
            'multi' { $multiSource }
            'state' { $stateSource }
            'chain' { $chainSource }
            'ramone' { $ramOneSource }
            'dualram' { $ramOneSource }
            default { $singleSource }
        } }
        $logicSource | Set-Content -LiteralPath (Join-Path $componentFolder 'logic.si')
        if ($secondDefinition) {
            $yaml.Replace('id: 9', 'id: 10').Replace('name: Declarative AND', 'name: Declarative RAM zero') |
                Set-Content -LiteralPath (Join-Path $secondFolder 'component.yaml')
            $secondSource = if ($ramWidth) {
                New-RamZeroSource $ramWidth $ramCapacity
            } else {
                $ramZeroSource
            }
            $secondSource | Set-Content -LiteralPath (Join-Path $secondFolder 'logic.si')
            Copy-Item -LiteralPath (Join-Path $componentFolder 'sprite.png') -Destination $secondFolder
        }
        $archive = Join-Path $sandbox "$case.mod"
        & $pack -Source $fixture -Output $archive | Out-Null
        Copy-Item -LiteralPath $archive -Destination (Join-Path $game 'mods/declarative.mod') -Force
        $mods = @('test.declarative-and', 'test.declarative-probe')
        if ($reopen) {
            $orderPackage = Join-Path $sandbox "order-$case-package"
            $orderComponents = Join-Path $orderPackage 'components'
            New-Item -ItemType Directory -Path $orderComponents -Force | Out-Null
            Copy-Item -LiteralPath $componentFolder -Destination $orderComponents -Recurse -Force
            '{"format":2,"id":"test.a-order","name":"Slot order fixture","version":"1"}' |
                Set-Content -LiteralPath (Join-Path $orderPackage 'mod.json')
            $orderArchive = Join-Path $sandbox "order-$case.mod"
            & $pack -Source $orderPackage -Output $orderArchive | Out-Null
            Copy-Item -LiteralPath $orderArchive -Destination (Join-Path $game 'mods/order.mod') -Force
            $mods += 'test.a-order'
        }
        & (Join-Path $repository 'dist/tcmod-cli.exe') $game apply @mods
        if ($LASTEXITCODE) { throw 'Could not apply declarative package and probe' }
        $levelTest = if ($counterWidth) {
            $counterTest
        } elseif ($ramWidth) {
            switch ($variant) {
                'dualram-same-kind' {
                    $ramDualWidthTest.Replace('cycle == 1 || cycle == 2', 'cycle >= 1').Replace(
                        '    if cycle == 4 &&', "    if cycle >= 2 && output.carry != U1 1 { return fail }`n" +
                        "    if cycle < 4 && output.sum != U1 0 { return fail }`n    if cycle == 4 &&")
                }
                'dualram-multiwidth' { $ramDualWidthTest }
                default { $ramWidthTest }
            }
        } else {
            switch ($variant) {
                'state' { $stateTest }
                'chain' { $chainTest }
                'ramone' { $ramOneTest }
                'dualram' { $ramDualTest }
                default { $originalTest }
            }
        }
        [IO.File]::WriteAllText($testScript,$levelTest)
        @"
from pathlib import Path
import sys
sys.dont_write_bytecode = True
sys.path.insert(0, sys.argv[1])
import circuit_format as cf
level = Path(sys.argv[2])
circuit = cf.read_circuit(level / "hint_solution.data")
gates = [component for component in circuit.components if component.kind == 4]
assert len(gates) == 1 and (gates[0].x, gates[0].y) == (0, 3)
circuit.components.remove(gates[0])
if sys.argv[3] in ("multi", "dualram", "dualram-multiwidth", "dualram-same-kind"):
    xor = [component for component in circuit.components if component.kind == 10]
    assert len(xor) == 1
    circuit.components.remove(xor[0])
if sys.argv[3] == "dualram-same-kind":
    # Swap the upper RAM's input nets. A rises first, then B rises while A is held.
    routes = {
        ((-1, -4), (-13, -3)): [(4 << 13) | 5, (3 << 13) | 7, 0],
        ((-1, -2), (-13, 3)): [(4 << 13) | 11, (5 << 13) | 1, 0],
    }
    for wire in circuit.wires:
        endpoints = cf.wire_endpoints(wire)
        if endpoints in routes:
            wire.segments = routes.pop(endpoints)
    assert not routes
(level / "circuit.data").write_bytes(cf.encode_circuit(circuit))
"@ | python - (Join-Path $repository 'tools') $level $variant
        if ($LASTEXITCODE) { throw 'Could not create the wired half-adder fixture' }

        $environment = @{
            TC_KIND_ORACLE_X = '0'; TC_KIND_ORACLE_Y = '3'; TC_KIND_ORACLE_ROTATION = '0'
            TC_KIND_ORACLE_KIND = [string]$kind; TC_KIND_ORACLE_RUN = '0'; TC_KIND_ORACLE_SWEEP_INPUT = '-1'
            TC_DECLARATIVE_TEST = $variant
            TC_KIND_ORACLE_EXTRA = if ($variant -in 'dualram', 'dualram-multiwidth', 'dualram-same-kind') { "$secondKind@0,-3" } else { '' }
            TC_DECLARATIVE_TRACE = if ($counterWidth -or $ramWidth -or $variant -in 'ramone', 'dualram') { '1' } else { '' }
            TC_SCOPE_SKIP_PACE_TICKS = if ($counterWidth) { '1' } else { '' }
            TC_INDEPENDENT_AND_PHASE = $phase; TC_MODLOADER_DUMP_SOURCE = '1'
        }
        $previous = @{}
        foreach ($entry in $environment.GetEnumerator()) {
            $previous[$entry.Key] = [Environment]::GetEnvironmentVariable($entry.Key, 'Process')
            [Environment]::SetEnvironmentVariable($entry.Key, $entry.Value, 'Process')
        }
        try {
            $result = Join-Path $game 'tc-modloader-data/plugin-data/test.declarative-probe/truth-table.txt'
            $log = Join-Path $game 'tc-modloader-data/loader.log'
            foreach ($path in $result, $log) {
                if (Test-Path -LiteralPath $path) { Remove-Item -LiteralPath $path }
            }
            if ($missing) {
                $before = @(Get-FileHash -LiteralPath $circuit,$sidecar | ForEach-Object Hash)
                Invoke-GamePlaytestCase -Game $game -Profile $profile -Check {
                    param($process)
                    $deadline = [DateTime]::UtcNow.AddSeconds(30)
                    $expected = 'Mod extension load rejected: Missing Mod component test.declarative-and / 10'
                    do {
                        if ((Test-Path -LiteralPath $log) -and
                            (Select-String -LiteralPath $log -Pattern $expected -SimpleMatch -Quiet)) {
                            return
                        }
                        Start-Sleep -Milliseconds 250
                    } while (!$process.HasExited -and [DateTime]::UtcNow -lt $deadline)
                    throw "Expected game diagnostic $expected"
                }
                $after = @(Get-FileHash -LiteralPath $circuit,$sidecar | ForEach-Object Hash)
                if (($after -join ',') -ne ($before -join ',')) {
                    throw 'Reopening with a missing component altered the saved circuit pair'
                }
                Write-Host 'PASS game rejected the missing declaration and preserved the save'
                continue
            }
            Invoke-GamePlaytestCase -Game $game -Profile $profile -Check {
                param($process)
                $waitSeconds = if ($ramWidth) { 120 } else { 40 }
                $deadline = [DateTime]::UtcNow.AddSeconds($waitSeconds)
                while (!$process.HasExited -and [DateTime]::UtcNow -lt $deadline -and !(Test-Path -LiteralPath $result)) {
                    if ((Test-Path -LiteralPath $log) -and
                        ($failure = Select-String -LiteralPath $log -Pattern 'Native failed: test.declarative-and|FAIL kind-oracle')) {
                        throw $failure.Line
                    }
                    Start-Sleep -Milliseconds 250
                }
                if (!(Test-Path -LiteralPath $result)) {
                    $state = if ($process.HasExited) {
                        "game exited with code $($process.ExitCode)"
                    } else {
                        'game is still running'
                    }
                    throw "No truth-table report from the declarative instance: $state"
                }
                $truth = [IO.File]::ReadAllText($result)
                Copy-Item -LiteralPath $result -Destination $caseReport
                if (!$truth.StartsWith("PASS AND truth table kind=$kind")) { throw $truth }
                $expectedResetPeer = if ($variant -eq 'dualram-multiwidth') { 1 } else { 0 }
                if ($ramWidth -and $truth -notmatch "(?m)^reset_check cycle=0 stable=1 values=0,$expectedResetPeer\r?$") {
                    throw 'RAM report has no stable sample of the authored reset contents'
                }
                $expectedKinds = if ($variant -in 'dualram', 'dualram-multiwidth') { 2 } else { 1 }
                if (!(Select-String -LiteralPath $log -Pattern "Declarative loaded: test.declarative-and; kinds=$expectedKinds" -SimpleMatch -Quiet)) {
                    throw 'The instance did not come from the declaration'
                }
                if ($variant -eq 'inline') { Write-Host $truth; return }
                $generated = Join-Path $game 'native-logic-source.txt'
                if (!(Test-Path -LiteralPath $generated)) { throw 'The generated Simplex report is missing' }
                $source = [IO.File]::ReadAllText($generated)
                if ($ramWidth -and $source -match 'tc_independent_state_\d+|clone\([^\r\n]*tc_independent_field_\d+_cells') {
                    throw 'RAM emission introduced an aggregate State value or an array clone'
                }
                if ($ramWidth -or $variant -eq 'state') {
                    $measurements = @{}
                    foreach ($name in 'level_ready_ms', 'capture_elapsed_ms', 'capture_rows') {
                        $measurement = [regex]::Match($truth, "(?m)^${name}=(\d+)\r?$")
                        if (!$measurement.Success) { throw "Missing playtest measurement $name" }
                        $measurements[$name] = [long]$measurement.Groups[1].Value
                    }
                    $process.Refresh()
                    [ordered]@{
                        case = $case
                        sourceBytes = (Get-Item -LiteralPath $generated).Length
                        peakWorkingSetBytes = $process.PeakWorkingSet64
                        levelReadyMs = $measurements.level_ready_ms
                        captureElapsedMs = $measurements.capture_elapsed_ms
                        captureRows = $measurements.capture_rows
                        observedRowsPerSecond = [math]::Round(1000 * $measurements.capture_rows /
                            [math]::Max(1, $measurements.capture_elapsed_ms), 2)
                    } | ConvertTo-Json | Set-Content -LiteralPath (Join-Path $caseReport 'metrics.json')
                }
                $directEntry = if ($counterWidth -or $ramWidth -or $variant -in 'state', 'chain', 'ramone', 'dualram') {
                    $source -match 'def tc_independent_eval_\d+\(' -and
                    $source -match 'tc_independent_eval_\d+\(.*\)'
                } else {
                    [regex]::Matches($source,"def tc_kind${kind}_evaluate\(").Count -eq 1 -and
                    $source -match "let tc_independent_\d+ = tc_kind${kind}_evaluate\("
                }
                if (!$directEntry -or $source -match 'tc_logic_(invoke|tick|peek|output)') {
                    throw 'Generated Simplex did not use a single definition with a direct call'
                }
                if ($variant -eq 'multi' -and ($source -notmatch 'tc_independent_\d+\.out0' -or
                    $source -notmatch 'tc_independent_\d+\.out1')) { throw 'Missing structure field binding' }
                if ($variant -in 'state', 'chain', 'ramone', 'dualram' -or $counterWidth -or $ramWidth) {
                    if ($source -notmatch 'var tc_independent_field_\d+_' -or
                        $source -notmatch 'def tc_independent_step_\d+\(' -or
                        $source -notmatch 'def tc_independent_reset_\d+\(\)') {
                        throw 'Missing instance update or reset'
                    }
                }
                $stepOffset = $source.LastIndexOf('tc_independent_step_')
                $historyOffset = $source.LastIndexOf('store(Ptr output_history_pins + index_1 + 1,')
                $checkOffset = $source.IndexOf('if in_scope("check_output")')
                if (($variant -in 'state', 'chain', 'ramone', 'dualram' -or $counterWidth -or $ramWidth) -and
                    ($stepOffset -le $historyOffset -or $stepOffset -le $checkOffset -or
                     $source -notmatch 'U64 \(U1 load\(<U64>, #SIMULATION_STATE \+ [0-9]+\)\)')) {
                    throw 'State did not commit after published output history'
                }
                Write-Host $truth
            }
        } finally {
            foreach ($entry in $previous.GetEnumerator()) {
                [Environment]::SetEnvironmentVariable($entry.Key, $entry.Value, 'Process')
            }
            if (Test-Path -LiteralPath $log) { Copy-Item -LiteralPath $log -Destination $caseReport }
            $stable = Join-Path $game 'native-logic-source.txt'
            if (Test-Path -LiteralPath $stable) { Move-Item -LiteralPath $stable -Destination $caseReport }
            else {
                Get-ChildItem -LiteralPath $game -Filter 'native-logic-source-*.txt' |
                    Sort-Object LastWriteTime -Descending | Select-Object -First 1 |
                    Copy-Item -Destination $caseReport
            }
        }
        if ($variant -in 'source', 'dualram') {
            $bindings = Get-Content -LiteralPath $sidecar -Raw | ConvertFrom-Json
            $localIds = if ($variant -eq 'dualram') { @(9, 10) } else { @(9) }
            if ($bindings.version -ne 1 -or $bindings.bindings.Count -ne $localIds.Count -or
                $bindings.circuit_sha256 -ne (Get-FileHash -LiteralPath $circuit -Algorithm SHA256).Hash -or
                ([IO.File]::ReadAllBytes($circuit))[0] -ne 16) {
                throw 'Declarative component binding was not saved correctly'
            }
            foreach ($localId in $localIds) {
                $expectedKind = if ($localId -eq 9) { $kind } else { $secondKind }
                $binding = @($bindings.bindings | Where-Object { $_.local_id -eq $localId })
                if ($binding.Count -ne 1 -or $binding[0].mod_id -ne 'test.declarative-and' -or
                    $binding[0].kind -ne $expectedKind) {
                    throw "Incorrect stable binding for kind $expectedKind"
                }
            }
            $truth = [IO.File]::ReadAllText($result)
            $ids = @([regex]::Matches($truth, '(?m)^(?:second_)?gate_id=([1-9][0-9]*)(?: wires=6)?\r?$') |
                ForEach-Object { $_.Groups[1].Value })
            if ($ids.Count -ne $localIds.Count) { throw 'Missing gate identity in truth report' }
            $instanceIds = $ids -join ','
            if (!$reopen) { $savedIds[$variant] = $instanceIds }
            elseif ($instanceIds -ne $savedIds[$variant]) { throw 'Reopened gate lost its instance identity' }
            Copy-Item -LiteralPath $sidecar -Destination $caseReport
        }
    }
}
