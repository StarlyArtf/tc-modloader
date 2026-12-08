# Checks the example custom AND in an isolated game. Optionally place a built-in
# AND in the same round using the kind oracle.
param([string]$GameSource, [switch]$CheckBuiltinAnd)

$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'game-playtest-round.ps1')
$taskRepo = Split-Path $PSScriptRoot
if (!$GameSource) { $GameSource = Split-Path $taskRepo }
$taskSeconds = if ($env:TC_SMOKE_SECONDS) { [int]$env:TC_SMOKE_SECONDS } else { 20 }
$taskMod = Join-Path $taskRepo 'dist/example.circuit-and.mod'
if (!(Test-Path -LiteralPath $taskMod)) { throw 'Missing example.circuit-and.mod; run build.ps1 first' }

Invoke-GamePlaytestRound -Repository $taskRepo -GameSource $GameSource -Name 'circuit-and-playtest' -Run {
  param($game, $sandbox, $report)
  Copy-Item -LiteralPath $taskMod -Destination (Join-Path $game 'mods')
  $customData = Join-Path $game 'tc-modloader-data/plugin-data/example.circuit-and'
  New-Item -ItemType Directory -Force -Path $customData | Out-Null
  if ($env:TC_DESIGN_STATS) {
    Set-Content -LiteralPath (Join-Path $customData 'design-stats.txt') -Value $env:TC_DESIGN_STATS -Encoding ascii
  }

  $mods = @('example.circuit-and')
  $result = Join-Path $game 'tc-modloader-data/plugin-data/test.kind-oracle/result.txt'
  if ($CheckBuiltinAnd) {
    $compiler = if ($env:TC_MINGW_BIN) { $env:TC_MINGW_BIN } else { 'C:/msys64/ucrt64/bin' }
    $package = Join-Path $sandbox 'oracle-package'
    New-Item -ItemType Directory -Force -Path (Join-Path $package 'native') | Out-Null
    & "$compiler/g++.exe" -std=c++17 -O2 -static -shared "-I$taskRepo/sdk" `
      (Join-Path $PSScriptRoot 'kind-oracle-probe.cpp') -o (Join-Path $package 'native/probe.dll')
    if ($LASTEXITCODE) { throw 'Could not compile built-in AND oracle' }
    '{"format":2,"id":"test.kind-oracle","name":"Built-in AND oracle","version":"0.0.1","native":{"api":1,"entry":"native/probe.dll"}}' |
      Set-Content -LiteralPath (Join-Path $package 'mod.json') -Encoding utf8
    & (Join-Path $taskRepo 'tools/Pack-Mod.ps1') -Source $package -Output (Join-Path $game 'mods/oracle.mod') | Out-Null
    $mods += 'test.kind-oracle'
  }
  & (Join-Path $taskRepo 'dist/tcmod-cli.exe') $game apply @mods
  if ($LASTEXITCODE) { throw 'Example package apply failed' }

  $oldKind = $env:TC_KIND_ORACLE_KIND
  try {
    if ($CheckBuiltinAnd) { $env:TC_KIND_ORACLE_KIND = '4' }
    $log = Join-Path $game 'tc-modloader-data/loader.log'
    Invoke-GamePlaytestCase -Game $game -Profile (Join-Path $sandbox 'profile') -Check {
      param($process)
      $deadline = [DateTime]::UtcNow.AddSeconds($taskSeconds)
      $registered = $false
      while (!$process.HasExited -and [DateTime]::UtcNow -lt $deadline) {
        if (!$registered -and (Test-Path -LiteralPath $log -PathType Leaf)) {
          $registered = Select-String -LiteralPath $log -Pattern 'registered AND2 Test' -Quiet
        }
        if ($registered -and (!$CheckBuiltinAnd -or (Test-Path -LiteralPath $result -PathType Leaf))) { break }
        Start-Sleep -Milliseconds 250
      }
      if (!$registered) { throw 'Example Mod did not register its custom AND' }
      'PASS legacy custom AND registration'
      if ($CheckBuiltinAnd) {
        if (!(Test-Path -LiteralPath $result -PathType Leaf)) { throw 'Built-in AND oracle did not finish' }
        Copy-Item -LiteralPath $result -Destination (Join-Path $report 'board-dump.txt')
        $text = [IO.File]::ReadAllText($result)
        if (!$text.StartsWith('PASS ')) { throw "Built-in AND oracle failed: $text" }
        "PASS built-in AND placement"
      }
    }
  } finally {
    $env:TC_KIND_ORACLE_KIND = $oldKind
  }
}
