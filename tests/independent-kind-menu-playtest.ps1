param([string]$GameSource)

$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'game-playtest-round.ps1')
$repository = Split-Path $PSScriptRoot
if (!$GameSource) { $GameSource = Split-Path $repository }
$compiler = if ($env:TC_MINGW_BIN) { $env:TC_MINGW_BIN } else { 'C:/msys64/ucrt64/bin' }

Invoke-GamePlaytestRound -Repository $repository -GameSource $GameSource -Name 'independent-kind-menu' -Run {
  param($game, $sandbox, $report)
  $package = Join-Path $sandbox 'package'
  New-Item -ItemType Directory -Force -Path (Join-Path $package 'native') | Out-Null
  & "$compiler/g++.exe" -std=c++17 -O2 -static -shared "-I$repository/sdk" `
    (Join-Path $PSScriptRoot 'independent-kind-menu-probe.cpp') -o (Join-Path $package 'native/probe.dll')
  if ($LASTEXITCODE) { throw 'Could not compile the menu probe' }
  '{"format":2,"id":"test.independent-menu","name":"Independent AND menu probe","version":"0.0.1","native":{"api":1,"entry":"native/probe.dll"}}' |
    Set-Content -LiteralPath (Join-Path $package 'mod.json') -Encoding utf8
  & (Join-Path $repository 'tools/Pack-Mod.ps1') -Source $package -Output (Join-Path $game 'mods/menu.mod') | Out-Null
  Copy-Item -LiteralPath (Join-Path $repository 'dist/example.independent-and.mod') -Destination (Join-Path $game 'mods')
  Copy-Item -LiteralPath (Join-Path $repository 'dist/example.circuit-and.mod') -Destination (Join-Path $game 'mods')
  # Same definition and local ID as the example, with a distinct package ID.
  $contender = Join-Path $sandbox 'contender'
  Add-Type -AssemblyName System.IO.Compression.FileSystem
  [IO.Compression.ZipFile]::ExtractToDirectory((Join-Path $game 'mods/example.independent-and.mod'), $contender)
  $manifestPath = Join-Path $contender 'mod.json'
  $manifest = Get-Content -LiteralPath $manifestPath -Raw -Encoding utf8 | ConvertFrom-Json
  $manifest.id = 'test.independent-contender'
  $manifest.name = 'Independent AND contender'
  $manifest | ConvertTo-Json -Depth 5 | Set-Content -LiteralPath $manifestPath -Encoding utf8
  & (Join-Path $repository 'tools/Pack-Mod.ps1') -Source $contender -Output (Join-Path $game 'mods/contender.mod') | Out-Null
  & (Join-Path $repository 'dist/tcmod-cli.exe') $game apply example.independent-and example.circuit-and test.independent-contender test.independent-menu
  if ($LASTEXITCODE) { throw 'Could not apply the menu probe' }
  $fixtureTool = Join-Path $sandbox 'fixtures.exe'
  & "$compiler/g++.exe" -std=c++17 -O2 -static "-I$repository/vendor" `
    (Join-Path $PSScriptRoot 'independent-kind-save.cpp') -o $fixtureTool -lbcrypt
  if ($LASTEXITCODE) { throw 'Could not compile the wired board fixture generator' }
  & $fixtureTool --game-fixtures (Join-Path $sandbox 'fixtures')
  if ($LASTEXITCODE) { throw 'Could not generate the wired board fixture' }
  Copy-Item -LiteralPath (Join-Path $sandbox 'fixtures/empty-wired.data') `
    -Destination (Join-Path $game 'campaign/sandbox/circuit.data') -Force
  $oldKind = $env:TC_KIND_ORACLE_KIND
  $oldExtra = $env:TC_KIND_ORACLE_EXTRA
  try {
    $env:TC_KIND_ORACLE_KIND = '125'
    $env:TC_KIND_ORACLE_EXTRA = '4@10,0'
    $log = Join-Path $game 'tc-modloader-data/loader.log'
    $result = Join-Path $game 'tc-modloader-data/plugin-data/test.independent-menu/result.txt'
    Invoke-GamePlaytestCase -Game $game -Profile (Join-Path $sandbox 'profile') -Check {
      param($process)
      $deadline = [DateTime]::UtcNow.AddSeconds(40)
      while (!$process.HasExited -and [DateTime]::UtcNow -lt $deadline) {
        if (Test-Path -LiteralPath $log -PathType Leaf) {
          $failure = Select-String -LiteralPath $log -Pattern 'FAIL independent kind' | Select-Object -Last 1
          if ($failure) { throw $failure.Line }
        }
        if ((Test-Path -LiteralPath $result -PathType Leaf) -and
            (Select-String -LiteralPath $log -Pattern 'PASS 125 pins, wire, sprite and cost' -SimpleMatch -Quiet)) { break }
        Start-Sleep -Milliseconds 250
      }
      if (!(Test-Path -LiteralPath $result -PathType Leaf)) { throw 'No placement result from the menu probe' }
      $dump = [IO.File]::ReadAllText($result)
      Copy-Item -LiteralPath $result -Destination (Join-Path $report 'board-dump.txt')
      if ($dump -notmatch 'component index=\d+ kind=0x7d') { throw "Independent kind is absent from the board: $dump" }
      if (!(Select-String -LiteralPath $log -Pattern 'PASS original component menu contains kinds 125 and 126' -SimpleMatch -Quiet)) {
        throw 'An independent kind is absent from the original menu'
      }
      if (!(Select-String -LiteralPath $log -Pattern 'Independent AND registered as kind 125' -SimpleMatch -Quiet)) {
        throw 'The example Mod did not register kind 125'
      }
      if (!(Select-String -LiteralPath $log -Pattern '[test.independent-contender] Independent AND registered as kind 126' -SimpleMatch -Quiet) -or
          !(Select-String -LiteralPath $log -Pattern 'Native loaded: test.independent-contender;' -SimpleMatch -Quiet)) {
        throw 'The second independent Mod did not register kind 126'
      }
      if (!(Select-String -LiteralPath $log -Pattern 'registered AND2 Test' -SimpleMatch -Quiet)) {
        throw 'The existing custom AND did not register with the independent example enabled'
      }
      if (!(Select-String -LiteralPath $log -Pattern 'PASS 125 pins, wire, sprite and cost' -SimpleMatch -Quiet)) {
        throw 'Independent AND pin, wire, sprite and cost verification did not pass'
      }
      'PASS original menu contains kind 125, and the board retains its kind, pins, wire, sprite and cost'
      'PASS second Mod with the same local ID registered as kind 126 and appeared in the menu'
    }
  } finally {
    $env:TC_KIND_ORACLE_KIND = $oldKind
    $env:TC_KIND_ORACLE_EXTRA = $oldExtra
  }
}
