param([string]$GameSource = 'D:/p', [int]$ShotDelay = 12000)

$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'game-playtest-round.ps1')
$repository = Split-Path $PSScriptRoot
$compiler = if ($env:TC_MINGW_BIN) { $env:TC_MINGW_BIN } else { 'C:/msys64/ucrt64/bin' }
if ((Get-FileHash -LiteralPath (Join-Path $GameSource 'compile.dll')).Hash -ne
    '95A1DE0C1CDA0844946435A846E64B45A18AF5575221C3DAB169074B91E60AEC') {
    throw 'The playtest requires the pinned 2.1.334 compiler'
}

Invoke-GamePlaytestRound -Repository $repository -GameSource $GameSource -Name 'declarative-appearance' -Run {
    param($game, $sandbox, $report)
    $probe = Join-Path $sandbox 'probe'
    $fixture = Join-Path $sandbox 'fixture'
    $level = Join-Path $game 'campaign/bit_adder'
    New-Item -ItemType Directory -Path (Join-Path $probe 'native') -Force | Out-Null
    & "$compiler/g++.exe" -std=c++17 -O2 -static -shared "-I$repository/sdk" `
        (Join-Path $PSScriptRoot 'declarative-appearance-probe.cpp') -o (Join-Path $probe 'native/probe.dll') -lopengl32
    if ($LASTEXITCODE) { throw 'Could not build the appearance probe' }
    '{"format":2,"id":"test.appearance","name":"Appearance probe","version":"1","native":{"api":1,"entry":"native/probe.dll"}}' |
        Set-Content -LiteralPath (Join-Path $probe 'mod.json')
    @'
from pathlib import Path
import struct
import sys
import zlib

sys.dont_write_bytecode = True
sys.path.insert(0, sys.argv[1])
import circuit_format as cf

fixture, level = map(Path, sys.argv[2:])
fixture.mkdir()
(fixture / "mod.json").write_text('{"format":2,"id":"test.appearance-types","name":"Appearance types","version":"1"}')

def chunk(tag, payload):
    return struct.pack(">I", len(payload)) + tag + payload + struct.pack(">I", zlib.crc32(tag + payload))

def appearance_png(width_cells, height_cells, colour):
    cell = 20
    width, height = width_cells * cell, height_cells * cell
    half_x, half_y = width_cells / 2, height_cells / 2
    pixels = bytearray(width * height * 4)

    def fill(x0, y0, x1, y1, rgba):
        for y in range(max(0, int(y0)), min(height, int(y1))):
            for x in range(max(0, int(x0)), min(width, int(x1))):
                at = 4 * (y * width + x)
                pixels[at:at + 4] = bytes(rgba)

    def at(local_x, local_y):
        return (round((local_x + half_x) * cell), round((local_y + half_y) * cell))

    def marker(local_x, local_y, rgba, size=6):
        centre_x, centre_y = at(local_x, local_y)
        fill(centre_x - size // 2, centre_y - size // 2,
             centre_x + (size + 1) // 2, centre_y + (size + 1) // 2, rgba)

    body_x0, body_y0 = at(-0.5, -1.5)
    body_x1, body_y1 = at(4.5, 1.5)
    fill(body_x0, body_y0, body_x1, body_y1, (*colour, 255))

    # Integer local coordinates are cell centres. Grid lines therefore sit on
    # the half-integer boundaries of the declared 5x3 footprint.
    for x in range(-1, 6):
        gx, _ = at(x + 0.5, 0)
        fill(gx, body_y0, gx + 1, body_y1, (24, 24, 24, 255))
    for y in range(-2, 3):
        _, gy = at(0, y + 0.5)
        fill(body_x0, gy, body_x1, gy + 1, (24, 24, 24, 255))

    marker(-0.5, -1.5, (255, 0, 0, 255), 8)
    marker(4.5, -1.5, (0, 255, 0, 255), 8)
    marker(-0.5, 1.5, (0, 0, 255, 255), 8)
    marker(4.5, 1.5, (255, 255, 0, 255), 8)
    marker(0, 0, (255, 255, 255, 255), 6)
    marker(1, -1, (0, 128, 0, 255), 10)
    for y in (-2, -1, 0, 1):
        marker(-1, y, (255, 128, 0, 255), 6)
    for y in (-1, 1):
        marker(5, y, (0, 128, 255, 255), 6)

    scanlines = b"".join(b"\0" + bytes(pixels[y * width * 4:(y + 1) * width * 4])
                         for y in range(height))
    header = struct.pack(">IIBBBBB", width, height, 8, 6, 0, 0, 0)
    return b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", header) + chunk(b"IDAT", zlib.compress(scanlines)) + chunk(b"IEND", b"")

for directory, index, width_cells, colour in (
    ("a-odd", 9, 11, (255, 0, 255)),
    ("b-even", 10, 12, (0, 255, 255)),
):
    component = fixture / "components" / directory
    component.mkdir(parents=True)
    (component / "sprite.png").write_bytes(appearance_png(width_cells, 5, colour))
    (component / "component.yaml").write_text(f"""kind:
  id: {index}
  name: Appearance {directory}
  geometry:
    rectangles: [{{x: 0, y: -1, width: 5, height: 3}}]
    inputs: [{{x: -1, y: -2, bits: 1}}, {{x: -1, y: -1, bits: 1}}, {{x: -1, y: 0, bits: 1}}, {{x: -1, y: 1, bits: 1}}]
    outputs: [{{x: 5, y: -1, bits: 1}}, {{x: 5, y: 1, bits: 1}}]
  sprite: {{resource: sprite}}
  simulation: {{simplex: {{outputs: [in0, in1]}}}}
""")

circuit = cf.read_circuit(level / "hint_solution.data")
circuit.components.clear()
circuit.wires.clear()
for rotation, (x, y) in enumerate(((-13, -7), (0, -7), (13, -7), (-13, 6))):
    for pin, (dx, dy) in enumerate(((-1, -2), (-1, -1), (-1, 0), (-1, 1), (5, -1), (5, 1))):
        for turn in range(rotation):
            dx, dy = -dy, dx
        direction = ((4 if pin < 4 else 0) + rotation * 2) % 8
        circuit.wires.append(cf.Wire(0, "", x + dx, y + dy, [(direction << 13) | 3, 0]))
(level / "circuit.data").write_bytes(cf.encode_circuit(circuit))
'@ | python - (Join-Path $repository 'tools') $fixture $level
    if ($LASTEXITCODE) { throw 'Could not generate the appearance fixture' }

    $pack = Join-Path $repository 'tools/Pack-Mod.ps1'
    & $pack -Source $probe -Output (Join-Path $game 'mods/probe.mod') | Out-Null
    & $pack -Source $fixture -Output (Join-Path $game 'mods/fixture.mod') | Out-Null
    & (Join-Path $repository 'dist/tcmod-cli.exe') $game apply test.appearance-types test.appearance
    if ($LASTEXITCODE) { throw 'Could not apply the appearance fixture' }

    $profile = Join-Path $sandbox 'profile'
    $circuit = Join-Path $profile 'AppData/Roaming/Turing Complete Mods/profiles/default/schematics/bit_adder/Default/circuit.data'
    $result = Join-Path $game 'tc-modloader-data/plugin-data/test.appearance/appearance.txt'
    $log = Join-Path $game 'tc-modloader-data/loader.log'
    $previousKind, $previousPhase = $env:TC_KIND_ORACLE_KIND, $env:TC_APPEARANCE_REOPEN
    try {
        $env:TC_KIND_ORACLE_KIND = '125'
        $placed = $null
        foreach ($phase in 'placed','reopened') {
            $env:TC_APPEARANCE_REOPEN = if ($phase -eq 'reopened') { '1' } else { '0' }
            foreach ($path in $result,$log) {
                if (Test-Path -LiteralPath $path -PathType Leaf) { Remove-Item -LiteralPath $path }
            }
            $shot = Join-Path $report "$phase.bmp"
            $previousShot, $previousShotDelay = $env:TC_MODLOADER_SHOT, $env:TC_MODLOADER_SHOT_DELAY
            try {
                $env:TC_MODLOADER_SHOT = $shot
                $env:TC_MODLOADER_SHOT_DELAY = [string]$ShotDelay
                Invoke-GamePlaytestCase -Game $game -Profile $profile -Check {
                param($process)
                $deadline = [DateTime]::UtcNow.AddSeconds(35)
                while (!$process.HasExited -and [DateTime]::UtcNow -lt $deadline) {
                    if ((Test-Path -LiteralPath $log) -and ($failure = Select-String -LiteralPath $log -Pattern 'Native failed: test\.appearance')) {
                        throw $failure.Line
                    }
                    if (Test-Path -LiteralPath $result -PathType Leaf) { break }
                    Start-Sleep -Milliseconds 200
                }
                if (!(Test-Path -LiteralPath $result)) { throw "The appearance probe did not finish during $phase" }
                $shotDeadline = [DateTime]::UtcNow.AddSeconds(8)
                while (!$process.HasExited -and !(Test-Path -LiteralPath $shot) -and
                       [DateTime]::UtcNow -lt $shotDeadline) {
                    Start-Sleep -Milliseconds 100
                }
                if (!(Test-Path -LiteralPath $shot)) { throw "The appearance screenshot was not captured during $phase" }
                Start-Sleep -Seconds 2
                }
            } finally {
                $env:TC_MODLOADER_SHOT = $previousShot
                $env:TC_MODLOADER_SHOT_DELAY = $previousShotDelay
            }
            Add-Type -AssemblyName System.Drawing
            $image = [System.Drawing.Image]::FromFile($shot)
            $image.Save((Join-Path $report "$phase.png"), [System.Drawing.Imaging.ImageFormat]::Png)
            $image.Dispose()
            $logDeadline = [DateTime]::UtcNow.AddSeconds(10)
            do {
                $logText = [IO.File]::ReadAllText($log)
                $stageMatches = [regex]::Matches($logText, 'Declarative picture: kind (125|126) id (\d+) -> ([^\r\n]+)')
                $serveMatches = [regex]::Matches($logText, 'Component picture: com_custom_(\d+) is served from "([^"]+)"')
                if ($stageMatches.Count -eq 2 -and $serveMatches.Count -ge 2) { break }
                Start-Sleep -Milliseconds 200
            } while ([DateTime]::UtcNow -lt $logDeadline)
            $staged = @{}
            foreach ($entry in $stageMatches) {
                $staged[[int]$entry.Groups[1].Value] = @{
                    id = $entry.Groups[2].Value
                    source = $entry.Groups[3].Value
                }
            }
            $served = @{}
            foreach ($entry in $serveMatches) {
                $served[$entry.Groups[1].Value] = $entry.Groups[2].Value
            }
            foreach ($kind in 125,126) {
                if (!$staged.ContainsKey($kind)) { throw "Kind $kind has no declarative picture registration in the menu" }
                $id = $staged[$kind].id
                if (!$served.ContainsKey($id)) { throw "The menu did not load the picture for kind $kind (id $id)" }
                $source = $staged[$kind].source
                if (!(Test-Path -LiteralPath $source -PathType Leaf)) { throw "Missing declarative picture $source" }
                if ((Get-FileHash -LiteralPath $source).Hash -ne (Get-FileHash -LiteralPath $served[$id]).Hash) {
                    throw "The menu picture for kind $kind differs from its registered PNG"
                }
            }
            if ($staged[125].source -eq $staged[126].source -or
                $staged[125].id -eq $staged[126].id -or
                $served[$staged[125].id] -eq $served[$staged[126].id]) {
                throw 'The two declarative kinds shared one menu picture resource'
            }
            $observed = Get-Content -LiteralPath $result -Raw
            Copy-Item -LiteralPath $log -Destination (Join-Path $report "$phase.log")
            Copy-Item -LiteralPath $result -Destination (Join-Path $report "$phase.txt")
            foreach ($name in 'preview','selection') {
                $source = Join-Path $game "tc-modloader-data/plugin-data/test.appearance/$name.bmp"
                if (Test-Path -LiteralPath $source -PathType Leaf) {
                    $target = Join-Path $report "$phase-$name.bmp"
                    Copy-Item -LiteralPath $source -Destination $target
                    $probeImage = [System.Drawing.Image]::FromFile($target)
                    $probeImage.Save((Join-Path $report "$phase-$name.png"),
                                     [System.Drawing.Imaging.ImageFormat]::Png)
                    $probeImage.Dispose()
                }
            }
            if (!$observed.StartsWith('PASS declarative board appearance')) { throw $observed }
            $rows = (Select-String -LiteralPath $result -Pattern '^kind=').Line
            if ($phase -eq 'placed') {
                $placed = $rows -join "`n"
                $sidecar = Get-ChildItem -LiteralPath $profile -Recurse -File -Filter 'circuit.data.tcmod.json' |
                    Sort-Object LastWriteTime -Descending |
                    Where-Object { (Get-Content -LiteralPath $_.FullName -Raw | ConvertFrom-Json).bindings.Count -eq 2 } |
                    Select-Object -First 1
                if (!$sidecar) { throw 'The appearance board did not save a two-binding type sidecar' }
                $bindings = (Get-Content -LiteralPath $sidecar.FullName -Raw | ConvertFrom-Json).bindings
                if ($bindings.Count -ne 2 -or $bindings[0].local_id -ne 9 -or $bindings[1].local_id -ne 10) {
                    throw 'The appearance board did not save both stable type bindings'
                }
                Copy-Item -LiteralPath $sidecar.FullName -Destination (Join-Path $report 'circuit.data.tcmod.json')
            } elseif (($rows -join "`n") -ne $placed) {
                throw 'The reopened board changed an instance ID, kind, or rotation'
            }
            Write-Host "$phase $observed"
        }
    } finally {
        $env:TC_KIND_ORACLE_KIND, $env:TC_APPEARANCE_REOPEN = $previousKind,$previousPhase
    }
}
