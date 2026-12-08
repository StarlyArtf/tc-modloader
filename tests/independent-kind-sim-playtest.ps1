param(
  [string]$GameSource,
  [string[]]$Cases = @('kind-4', 'kind-125', 'kind-126', 'kind-128', 'kind-255', 'kind-255-reopen')
)

$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'game-playtest-round.ps1')
$repository = Split-Path $PSScriptRoot
if (!$GameSource) { $GameSource = Split-Path $repository }
$compiler = if ($env:TC_MINGW_BIN) { $env:TC_MINGW_BIN } else { 'C:/msys64/ucrt64/bin' }

Invoke-GamePlaytestRound -Repository $repository -GameSource $GameSource -Name 'independent-kind-sim' -Run {
  param($game, $sandbox, $report)
  $package = Join-Path $sandbox 'package'
  New-Item -ItemType Directory -Force -Path (Join-Path $package 'native') | Out-Null
  & "$compiler/g++.exe" -std=c++17 -O2 -static -shared "-I$repository/sdk" `
    (Join-Path $PSScriptRoot 'independent-kind-sim-probe.cpp') -o (Join-Path $package 'native/probe.dll')
  if ($LASTEXITCODE) { throw 'Could not compile the AND simulator probe' }
  '{"format":2,"id":"test.independent-sim","name":"Independent AND simulator probe","version":"0.0.1","native":{"api":1,"entry":"native/probe.dll"}}' |
    Set-Content -LiteralPath (Join-Path $package 'mod.json') -Encoding utf8
  & (Join-Path $repository 'tools/Pack-Mod.ps1') -Source $package -Output (Join-Path $game 'mods/truth.mod') | Out-Null
  Copy-Item -LiteralPath (Join-Path $repository 'dist/example.independent-and.mod') -Destination (Join-Path $game 'mods')

  $halfAdder = Join-Path $game 'campaign/bit_adder'
  @'
import pathlib
import sys
sys.dont_write_bytecode = True
sys.path.insert(0, sys.argv[1])
import circuit_format as cf
board = cf.read_circuit(pathlib.Path(sys.argv[2]))
gates = [part for part in board.components if part.kind == 4]
if len(gates) != 1 or (gates[0].x, gates[0].y) != (0, 3):
    raise RuntimeError("Half-adder fixture no longer has its one AND at (0,3)")
board.components = [part for part in board.components if part.kind != 4]
pathlib.Path(sys.argv[3]).write_bytes(cf.encode_circuit(board))
'@ | python - (Join-Path $repository 'tools') (Join-Path $halfAdder 'hint_solution.data') (Join-Path $halfAdder 'circuit.data')
  if ($LASTEXITCODE) { throw 'Could not build the wired half-adder fixture' }

  $environment = @{ TC_KIND_ORACLE_X = '0'; TC_KIND_ORACLE_Y = '3';
    TC_KIND_ORACLE_ROTATION = '0'; TC_KIND_ORACLE_RUN = '0';
    TC_KIND_ORACLE_SWEEP_INPUT = '-1'; TC_KIND_ORACLE_EXTRA = ''; TC_KIND_ORACLE_KIND = '';
    TC_INDEPENDENT_AND_PHASE = '' }
  $previous = @{}
  $savedId = ''
  try {
    foreach ($entry in $environment.GetEnumerator()) {
      $previous[$entry.Key] = [Environment]::GetEnvironmentVariable($entry.Key, 'Process')
      [Environment]::SetEnvironmentVariable($entry.Key, $entry.Value, 'Process')
    }
    foreach ($case in $Cases) {
      $kind = [int]($case.Split('-')[1])
      $phase = if ($kind -eq 4) { 'stock' } elseif ($case.EndsWith('-reopen')) { 'reopen' } else { 'save' }
      $profile = Join-Path $sandbox "home-$kind"
      $circuit = Join-Path $profile 'AppData/Roaming/Turing Complete Mods/profiles/default/schematics/bit_adder/Default/circuit.data'
      $sidecar = "$circuit.tcmod.json"
      $mods = @('test.independent-sim')
      if ($kind -ne 4) { $mods += 'example.independent-and' }
      if ($phase -ne 'reopen') {
        & (Join-Path $repository 'dist/tcmod-cli.exe') $game apply @mods
        if ($LASTEXITCODE) { throw "Could not apply Mods for kind $kind" }
      }
      $env:TC_KIND_ORACLE_KIND = [string]$kind
      $env:TC_INDEPENDENT_AND_PHASE = $phase
      $data = Join-Path $game 'tc-modloader-data/plugin-data/test.independent-sim'
      $result = Join-Path $data 'truth-table.txt'
      $log = Join-Path $game 'tc-modloader-data/loader.log'
      foreach ($path in @($result, (Join-Path $data 'result.txt'), $log)) {
        if (Test-Path -LiteralPath $path -PathType Leaf) { Remove-Item -LiteralPath $path }
      }
      try {
        Invoke-GamePlaytestCase -Game $game -Profile $profile -Check {
          param($process)
          $deadline = [DateTime]::UtcNow.AddSeconds(40)
          while (!$process.HasExited -and [DateTime]::UtcNow -lt $deadline -and
                 !(Test-Path -LiteralPath $result -PathType Leaf)) {
            if ((Test-Path -LiteralPath $log -PathType Leaf) -and
                (Select-String -LiteralPath $log -Pattern 'FAIL independent allocation' -SimpleMatch -Quiet)) {
              throw (Select-String -LiteralPath $log -Pattern 'FAIL independent allocation' -SimpleMatch).Line
            }
            Start-Sleep -Milliseconds 250
          }
          if (!(Test-Path -LiteralPath $result -PathType Leaf)) { throw "No truth-table result for $case" }
          $text = [IO.File]::ReadAllText($result)
          Copy-Item -LiteralPath $result -Destination (Join-Path $report "$case.txt")
          if (!$text.StartsWith("PASS AND truth table kind=$kind")) { throw $text }
          if ($kind -ne 4 -and !(Select-String -LiteralPath $log -Pattern 'PASS original menu contains all 131 independent kinds' -SimpleMatch -Quiet)) {
            throw 'The original menu did not contain every independent kind'
          }
          if ($phase -eq 'reopen' -and $text -notmatch "(?m)^gate_id=$savedId wires=6\r?$") {
            throw 'The reopened board did not retain the saved gate ID and its wires'
          }
          Write-Host $text
        }
      } finally {
        if (Test-Path -LiteralPath $log -PathType Leaf) {
          Copy-Item -LiteralPath $log -Destination (Join-Path $report "$case.log")
        }
      }
      if ($phase -eq 'save') {
        # CloseMainWindow in Invoke-GamePlaytestCase lets the game write its own save.
        $idMatch = [regex]::Match([IO.File]::ReadAllText($result), '(?m)^gate_id=([1-9][0-9]*) wires=6\r?$')
        if (!$idMatch.Success) { throw 'No saved gate ID to compare after restart' }
        $savedId = $idMatch.Groups[1].Value
      }
      if ($phase -ne 'stock') {
        if (!(Test-Path -LiteralPath $circuit -PathType Leaf) -or !(Test-Path -LiteralPath $sidecar -PathType Leaf)) {
          throw 'Save did not create the schematic and its adjacent Mod data'
        }
        $bindings = Get-Content -LiteralPath $sidecar -Raw | ConvertFrom-Json
        $owner = if ($kind -eq 125) { 'example.independent-and' } else { 'test.independent-sim' }
        $localId = if ($kind -eq 125) { 9 } else { $kind - 117 }
        if ($bindings.version -ne 1 -or $bindings.bindings.Count -ne 1 -or
            $bindings.bindings[0].kind -ne $kind -or $bindings.bindings[0].mod_id -cne $owner -or
            $bindings.bindings[0].local_id -ne $localId -or
            $bindings.circuit_sha256 -ne (Get-FileHash -LiteralPath $circuit -Algorithm SHA256).Hash -or
            ([IO.File]::ReadAllBytes($circuit))[0] -ne 16) {
          throw 'Saved v16 circuit and its adjacent Mod data failed validation'
        }
        if ($phase -eq 'save') { Copy-Item -LiteralPath $sidecar -Destination (Join-Path $report "$case.tcmod.json") }
      }
    }
  } finally {
    foreach ($entry in $previous.GetEnumerator()) {
      [Environment]::SetEnvironmentVariable($entry.Key, $entry.Value, 'Process')
    }
  }
}
