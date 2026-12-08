param(
  [string]$GameSource,
  [string[]]$Cases = @('vanilla', 'missing-binding', 'missing-mod', 'mismatched-binding', 'wide-kind', 'interrupted')
)

$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'game-playtest-round.ps1')
$repository = Split-Path $PSScriptRoot
if (!$GameSource) { $GameSource = Split-Path $repository }
$compiler = if ($env:TC_MINGW_BIN) { $env:TC_MINGW_BIN } else { 'C:/msys64/ucrt64/bin' }
$expected = @{
  vanilla = 'PASS kind-oracle kind=0x04'
  'missing-binding' = 'Missing Mod extension binding for kind 125'
  'missing-mod' = 'Missing Mod component test.absent / 9'
  'mismatched-binding' = 'circuit digest mismatch'
  'wide-kind' = 'Unsupported v16 kind 381'
  interrupted = 'PASS kind-oracle kind=0x04'
}
foreach ($case in $Cases) {
  if (!$expected.ContainsKey($case)) { throw "Unknown case $case" }
}

Invoke-GamePlaytestRound -Repository $repository -GameSource $GameSource -Name 'independent-kind-load' -Run {
  param($game, $sandbox, $report)
  $package = Join-Path $sandbox 'oracle-package'
  New-Item -ItemType Directory -Force -Path (Join-Path $package 'native') | Out-Null
  & "$compiler/g++.exe" -std=c++17 -O2 -static -shared "-I$repository/sdk" `
    (Join-Path $PSScriptRoot 'kind-oracle-probe.cpp') -o (Join-Path $package 'native/probe.dll')
  if ($LASTEXITCODE) { throw 'Could not compile the board probe' }
  '{"format":2,"id":"test.kind-oracle","name":"Independent kind load probe","version":"0.0.1","native":{"api":1,"entry":"native/probe.dll"}}' |
    Set-Content -LiteralPath (Join-Path $package 'mod.json') -Encoding utf8
  & (Join-Path $repository 'tools/Pack-Mod.ps1') -Source $package -Output (Join-Path $game 'mods/oracle.mod') | Out-Null
  & (Join-Path $repository 'dist/tcmod-cli.exe') $game apply test.kind-oracle
  if ($LASTEXITCODE) { throw 'Could not apply the board probe' }
  $fixtureTool = Join-Path $sandbox 'fixtures.exe'
  & "$compiler/g++.exe" -std=c++17 -O2 -static "-I$repository/vendor" `
    (Join-Path $PSScriptRoot 'independent-kind-save.cpp') -o $fixtureTool -lbcrypt
  if ($LASTEXITCODE) { throw 'Could not compile the fixture generator' }
  & $fixtureTool --game-fixtures (Join-Path $sandbox 'fixtures')
  if ($LASTEXITCODE) { throw 'Could not generate v16 fixture circuits' }

  $previousKind = $env:TC_KIND_ORACLE_KIND
  $previousX = $env:TC_KIND_ORACLE_X
  try {
    $env:TC_KIND_ORACLE_KIND = '4'
    $env:TC_KIND_ORACLE_X = '10'
    foreach ($case in $Cases) {
      $source = Join-Path $sandbox "fixtures/$case.data"
      $target = Join-Path $game 'campaign/sandbox/circuit.data'
      $binding = "$target.tcmod.json"
      $mayEdit = $case -eq 'vanilla' -or $case -eq 'interrupted'
      $journal = "$target.tcmod-transaction.json"
      $backup = "$target.tcmod-old-circuit"
      $log = Join-Path $game 'tc-modloader-data/loader.log'
      $result = Join-Path $game 'tc-modloader-data/plugin-data/test.kind-oracle/result.txt'
      foreach ($path in @($binding, $journal, $backup, $log, $result)) {
        if (Test-Path -LiteralPath $path -PathType Leaf) { Remove-Item -LiteralPath $path }
      }
      Copy-Item -LiteralPath $source -Destination $target -Force
      foreach ($suffix in @('tcmod.json', 'tcmod-transaction.json', 'tcmod-old-circuit')) {
        if (Test-Path -LiteralPath "$source.$suffix" -PathType Leaf) {
          Copy-Item -LiteralPath "$source.$suffix" -Destination "$target.$suffix"
        }
      }
      $expectedCircuit = if ($case -eq 'interrupted') { "$source.tcmod-old-circuit" } else { $source }
      $expectedHash = (Get-FileHash -LiteralPath $expectedCircuit).Hash
      $beforeBinding = if (Test-Path -LiteralPath $binding) { (Get-FileHash -LiteralPath $binding).Hash }
      try {
        Invoke-GamePlaytestCase -Game $game -Profile (Join-Path $sandbox "home-$case") -Check {
          param($process)
          $deadline = [DateTime]::UtcNow.AddSeconds(28)
          $seen = $false
          do {
            if (Test-Path -LiteralPath $log -PathType Leaf) {
              $seen = Select-String -LiteralPath $log -Pattern $expected[$case] -SimpleMatch -Quiet
            }
            if ($seen -or $process.HasExited) { break }
            if (!$mayEdit -and (Test-Path -LiteralPath $result -PathType Leaf)) { break }
            Start-Sleep -Milliseconds 250
          } while ([DateTime]::UtcNow -lt $deadline)
          if (!$seen) { throw "Expected game outcome for '$case': $($expected[$case])" }
          if (!$mayEdit) {
            Start-Sleep -Milliseconds 1500
            if (Test-Path -LiteralPath $result -PathType Leaf) {
              throw "The placement probe reached a writable board for '$case'"
            }
          } else {
            $dump = [IO.File]::ReadAllText($result)
            if ($dump -notmatch 'kind=0x04 x=0 y=0' -or $dump -notmatch 'kind=0x04 x=10 y=0') {
              throw 'The vanilla board did not retain its saved AND and accept the new AND'
            }
            Copy-Item -LiteralPath $result -Destination (Join-Path $report "$case-board.txt")
          }
        }
      } finally {
        if (Test-Path -LiteralPath $log -PathType Leaf) {
          Copy-Item -LiteralPath $log -Destination (Join-Path $report "$case.log")
        }
      }
      if ((Get-FileHash -LiteralPath $target).Hash -ne $expectedHash) { throw "Unexpected circuit bytes for '$case'" }
      if ($beforeBinding -and (Get-FileHash -LiteralPath $binding).Hash -ne $beforeBinding) {
        throw "Binding changed for '$case'"
      }
      if (!$beforeBinding -and (Test-Path -LiteralPath $binding)) {
        throw "An unexpected binding was created for '$case'"
      }
      if ($case -eq 'interrupted' -and ((Test-Path -LiteralPath $journal) -or (Test-Path -LiteralPath $backup))) {
        throw 'Recovery left a transaction journal or backup'
      }
      Write-Host "PASS v16 game load $case"
    }
  } finally {
    $env:TC_KIND_ORACLE_KIND = $previousKind
    $env:TC_KIND_ORACLE_X = $previousX
  }
}
