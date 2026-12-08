param(
  [Parameter(Mandatory)][string]$GameSource,
  [Parameter(Mandatory)][string]$LoaderRepository,
  [string]$LoaderBinary,
  [switch]$EnableFixtureWidth,
  [switch]$DynamicWidth,
  [string]$DynamicWidthEditProfile,
  [switch]$WireControl,
  [switch]$MeasureCounter,
  [switch]$ClipboardControl,
  [switch]$ClipboardOriginal,
  [switch]$ClipboardPasteOnly,
  [switch]$PlacementControl,
  [switch]$PlacementOriginal,
  [switch]$PanelControl,
  [switch]$PanelReject,
  [switch]$PanelLifecycle,
  [switch]$DeleteControl,
  [switch]$SelectionControl,
  [switch]$SelectionUi,
  [switch]$SelectionVisual,
  [switch]$TransparentSelectionSprite,
  [int]$ShotDelay = 12000,
  [string]$ReopenProfile,
  [switch]$ReassignKind,
  [switch]$ClearFixtureSettings,
  [switch]$VaryFixtureSettings
)
$ErrorActionPreference = 'Stop'
if ($SelectionUi -or $SelectionVisual) { $SelectionControl = $true }
if ($ClipboardOriginal) { $ClipboardControl = $true }
if ($ClipboardPasteOnly) { $ClipboardControl = $true }
if ($PlacementOriginal) { $PlacementControl = $true }
if ($PanelControl) { $SelectionControl = $true }
if ($PanelReject) { $PanelControl = $true; $SelectionControl = $true }
if ($PanelLifecycle) { $PanelControl = $true; $SelectionControl = $true }
if ($SelectionVisual -and !$PSBoundParameters.ContainsKey('ShotDelay')) { $ShotDelay = 13000 }
if (@($ClipboardControl, $DeleteControl, $SelectionControl).Where({ $_ }).Count -gt 1) {
  throw 'Run the clipboard, delete and selection controls separately'
}
if ($SelectionControl -and $ReassignKind -and !$PanelControl) {
  throw 'The selection fixture assigns its own three consecutive kinds'
}
$repo = Split-Path $PSScriptRoot
$exe = 'Turing Complete.exe'
$hash = (Get-FileHash -LiteralPath (Join-Path $GameSource $exe)).Hash
if ($hash -ne '8875DA0E88CC878CB0FCE30CFB63D20C5500CAE341608AF4D786649B88C8EB21') {
  throw "Expected the pinned 2.1.334 EXE, got $hash"
}
if ((Get-FileHash -LiteralPath (Join-Path $GameSource 'compile.dll')).Hash -ne
    '95A1DE0C1CDA0844946435A846E64B45A18AF5575221C3DAB169074B91E60AEC') {
  throw 'Expected the verified 2.1.334 compiler'
}
$run = Join-Path $repo ('build/phase0/run-' + [guid]::NewGuid().ToString('N').Substring(0, 8))
$game = Join-Path $run 'game'
$profile = Join-Path $run 'home'
$package = Join-Path $run 'package'
$fixture = Join-Path $run 'fixture'
$component = Join-Path $fixture 'components/gate'
New-Item -ItemType Directory -Force (Join-Path $game 'mods'), (Join-Path $package 'native') | Out-Null
Write-Host "Evidence directory $run"
$compiler = if ($env:TC_MINGW_BIN) { $env:TC_MINGW_BIN } else { 'C:/msys64/ucrt64/bin' }
& "$compiler/g++.exe" -std=c++17 -O2 -Wall -Wextra -Werror -static -shared `
  (Join-Path $PSScriptRoot 'phase0-native-contract-probe.cpp') -o (Join-Path $package 'native/probe.dll')
"compiler=$LASTEXITCODE" | Set-Content (Join-Path $run 'exit-codes.txt')
if ($LASTEXITCODE) { throw 'Probe build failed' }
foreach ($name in @('asset', 'campaign', 'translations')) {
  Copy-Item -LiteralPath (Join-Path $GameSource $name) -Destination $game -Recurse
}
foreach ($name in @($exe, 'compile.dll', 'tc_game_engine.dll', 'soft_oal.dll', 'steam_api64.dll', 'libgcc_s_seh-1.dll', 'libwinpthread-1.dll')) {
  Copy-Item -LiteralPath (Join-Path $GameSource $name) -Destination $game
}
if (!$LoaderBinary) { $LoaderBinary = Join-Path $LoaderRepository 'dist/tc-loader.dll' }
"loader-sha256=$((Get-FileHash -LiteralPath $LoaderBinary).Hash.ToLowerInvariant())" |
  Add-Content (Join-Path $run 'exit-codes.txt')
Copy-Item -LiteralPath $LoaderBinary -Destination (Join-Path $game 'game_engine.dll')
Copy-Item -LiteralPath (Join-Path $LoaderRepository 'dist/dev.enter-board.mod') -Destination (Join-Path $game 'mods')
if ($PanelControl) {
  Copy-Item -LiteralPath (Join-Path $LoaderRepository 'dist/local.editor-demo.mod') -Destination (Join-Path $game 'mods')
}
'{"format":2,"id":"test.phase0-native-contract","name":"Phase 0 native contract probe","version":"0.0.1","capabilities":["log","services","symbol","symbol_alias","hook","game_handles","events"],"native":{"api":1,"entry":"native/probe.dll"}}' |
  Set-Content (Join-Path $package 'mod.json') -Encoding ascii
& (Join-Path $repo 'tools/Pack-Mod.ps1') -Source $package -Output (Join-Path $game 'mods/probe.mod')
New-Item -ItemType Directory -Force $component | Out-Null
'{"format":2,"id":"test.phase0-fixture","name":"Phase 0 independent fixture","version":"1"}' |
  Set-Content (Join-Path $fixture 'mod.json') -Encoding ascii
@'
kind:
  id: 9
  name: Phase 0 gate
  geometry:
    rectangles: [{x: -1, y: -1, width: 3, height: 3}]
    inputs: [{x: -2, y: 0, bits: 1}]
    outputs: [{x: 2, y: 0, bits: 1}]
  sprite: {resource: sprite}
  simulation: {simplex: {source: logic.si}}
'@ | Set-Content (Join-Path $component 'component.yaml') -Encoding ascii
'def evaluate(a: U1) U1 { return a ^ (U1 1) }' | Set-Content (Join-Path $component 'logic.si') -Encoding ascii
if ($DynamicWidth) {
  $yamlPath = Join-Path $component 'component.yaml'
  (Get-Content -LiteralPath $yamlPath -Raw).Replace('name: Phase 0 gate', "name: Phase 0 gate`n  prototype: not").
    Replace('bits: 1', 'bits: variable') |
    Set-Content -LiteralPath $yamlPath -Encoding ascii
  'def evaluate(a: TemplateU1) TemplateU1 { return ~a }' |
    Set-Content (Join-Path $component 'logic.si') -Encoding ascii
}
[IO.File]::WriteAllBytes((Join-Path $component 'sprite.png'),
  [Convert]::FromBase64String('iVBORw0KGgoAAAANSUhEUgAAAFAAAABQCAYAAACOEfKtAAAAq0lEQVR4nO3QwQmAQBAEwT3zz/lMQWgU1Kr3PIaeAQAAeNq6Otyz9/zImnWpzXH/lW8TMBIwEjASMBIwEjASMBIwEjASMBIwEjASMBIwEjASMBIwEjASMBIwEjASMBIwEjASMBIwEjASMBIwEjASMBIwEjASMBIwEjASMBIwEjASMBIwEjASMBIwEjASMBIwEjASMBIwEjASMBIwEjASMBIwEjASMBIwEjASMBIwEjASMBIwEjASEAAAYN7mBLp4A3j4UgeCAAAAAElFTkSuQmCC'))
if ($SelectionControl) {
  $yaml = Get-Content (Join-Path $component 'component.yaml') -Raw
  foreach ($localId in 10, 11, 12) {
    $extra = Join-Path $fixture "components/variant-$localId"
    Copy-Item -LiteralPath $component -Destination $extra -Recurse
    $shape = if ($localId -eq 10) { 'x: -2, y: 0, width: 5, height: 1' }
      elseif ($localId -eq 11) { 'x: 0, y: -2, width: 1, height: 5' }
      else { 'x: -2, y: -2, width: 5, height: 5' }
    $yaml.Replace('id: 9', "id: $localId").Replace('Phase 0 gate', "Selection fixture $localId").
      Replace('x: -1, y: -1, width: 3, height: 3', $shape) |
      Set-Content (Join-Path $extra 'component.yaml') -Encoding ascii
  }
  if ($TransparentSelectionSprite) {
    Get-ChildItem (Join-Path $fixture 'components') -Directory | ForEach-Object {
      [IO.File]::WriteAllBytes((Join-Path $_.FullName 'sprite.png'),
        [Convert]::FromBase64String('iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAQAAAC1HAwCAAAAC0lEQVR42mP8/x8AAwMCAO+aRFsAAAAASUVORK5CYII='))
    }
  }
}
& (Join-Path $LoaderRepository 'tools/Pack-Mod.ps1') -Source $fixture -Output (Join-Path $game 'mods/fixture.mod')
$mods = @('dev.enter-board', 'test.phase0-native-contract', 'test.phase0-fixture')
if ($PanelControl) { $mods += 'local.editor-demo' }
if ($ReassignKind) {
  $order = Join-Path $run 'order'
  New-Item -ItemType Directory (Join-Path $order 'components') -Force | Out-Null
  Copy-Item -LiteralPath (Join-Path $fixture 'components/gate') -Destination (Join-Path $order 'components') -Recurse
  '{"format":2,"id":"test.a-phase0-order","name":"Phase 0 kind ordering fixture","version":"1"}' |
    Set-Content (Join-Path $order 'mod.json') -Encoding ascii
  & (Join-Path $LoaderRepository 'tools/Pack-Mod.ps1') -Source $order -Output (Join-Path $game 'mods/order.mod')
  $mods += 'test.a-phase0-order'
}
if ($DynamicWidthEditProfile -and (!$DynamicWidth -or $ReopenProfile -or $ReassignKind)) {
  throw 'A dynamic edit profile requires -DynamicWidth without reopen or reassignment'
}
$sourceProfile = if ($DynamicWidthEditProfile) { $DynamicWidthEditProfile } else { $ReopenProfile }
if ($sourceProfile) { Copy-Item -LiteralPath $sourceProfile -Destination $profile -Recurse }
if ($DynamicWidth -and $sourceProfile) {
  $seed = Get-ChildItem -LiteralPath $profile -Filter circuit.data -Recurse |
    Where-Object { Test-Path -LiteralPath ($_.FullName + '.tcmod.json') } | Select-Object -First 1
  if (!$seed) { throw 'The dynamic fixture profile has no saved circuit' }
  $seedOptions = @()
  if ($DynamicWidthEditProfile) { $seedOptions += '--wire-dynamic-fixture' }
  & python (Join-Path $PSScriptRoot 'phase0-native-save-inspect.py') $seed.FullName @seedOptions |
    Set-Content -LiteralPath (Join-Path $run 'seed-v16.json') -Encoding utf8
  if ($LASTEXITCODE) { throw 'Could not prepare the dynamic-width fixture' }
}
if ($ClearFixtureSettings -or $VaryFixtureSettings) {
  if (!$ReopenProfile -or ($ClearFixtureSettings -and $VaryFixtureSettings)) {
    throw 'Settings variations require a copied profile and exactly one variation'
  }
  $seed = Get-ChildItem -LiteralPath $profile -Filter circuit.data -Recurse |
    Where-Object { Test-Path -LiteralPath ($_.FullName + '.tcmod.json') } | Select-Object -First 1
  if (!$seed) { throw 'The copied profile has no Stage 0 circuit' }
  $variation = if ($ClearFixtureSettings) { '--clear-fixture-settings' } else { '--vary-fixture-settings' }
  & python (Join-Path $PSScriptRoot 'phase0-native-save-inspect.py') $seed.FullName $variation |
    Set-Content (Join-Path $run 'seed-settings-control.json') -Encoding utf8
  "settings-control=$LASTEXITCODE" | Add-Content (Join-Path $run 'exit-codes.txt')
  if ($LASTEXITCODE) { throw 'Could not create the isolated settings control' }
}
& (Join-Path $LoaderRepository 'dist/tcmod-cli.exe') $game apply @mods
"apply=$LASTEXITCODE" | Add-Content (Join-Path $run 'exit-codes.txt')
if ($LASTEXITCODE) { throw 'Probe package apply failed' }
$data = Join-Path $game 'tc-modloader-data/plugin-data/test.phase0-native-contract'
$previous = @{}
$process = $null
try {
  $environment = @{
    USERPROFILE = $profile
    APPDATA = Join-Path $profile 'AppData/Roaming'
    LOCALAPPDATA = Join-Path $profile 'AppData/Local'
    TC_MODLOADER_DUMP_SOURCE = '1'
    TC_MODLOADER_SHOT = Join-Path $run 'board.bmp'
    TC_MODLOADER_SHOT_DELAY = $(if ($ReopenProfile) { '6000' } else { [string]$ShotDelay })
    TC_PHASE0_ENABLE_WIDTH = $(if ($EnableFixtureWidth) { '1' } else { $null })
    TC_PHASE0_DYNAMIC_WIDTH = $(if ($DynamicWidth) { '1' } else { $null })
    TC_PHASE0_DYNAMIC_EDIT = $(if ($DynamicWidthEditProfile) { '1' } else { $null })
    TC_PHASE0_WIRE_CONTROL = $(if ($WireControl) { '1' } else { $null })
    TC_PHASE0_MEASURE_COUNTER = $(if ($MeasureCounter) { '1' } else { $null })
    TC_PHASE0_CLIPBOARD_CONTROL = $(if ($ClipboardControl) { '1' } else { $null })
    TC_PHASE0_CLIPBOARD_ORIGINAL = $(if ($ClipboardOriginal) { '1' } else { $null })
    TC_PHASE0_CLIPBOARD_PASTE_ONLY = $(if ($ClipboardPasteOnly) { '1' } else { $null })
    TC_PHASE0_PLACEMENT_CONTROL = $(if ($PlacementControl) { '1' } else { $null })
    TC_PHASE0_PLACEMENT_ORIGINAL = $(if ($PlacementOriginal) { '1' } else { $null })
    TC_PHASE0_PANEL_CONTROL = $(if ($PanelControl) { '1' } else { $null })
    TC_PHASE0_PANEL_REJECT = $(if ($PanelReject) { '1' } else { $null })
    TC_PHASE0_PANEL_LIFECYCLE = $(if ($PanelLifecycle) { '1' } else { $null })
    TC_PHASE0_DELETE_CONTROL = $(if ($DeleteControl) { '1' } else { $null })
    TC_PHASE0_SELECTION_CONTROL = $(if ($SelectionControl) { '1' } else { $null })
    TC_PHASE0_SELECTION_UI = $(if ($SelectionUi) { '1' } else { $null })
    TC_PHASE0_SELECTION_VISUAL = $(if ($SelectionVisual) { '1' } else { $null })
    TC_PHASE0_REOPEN = $(if ($ReopenProfile) { '1' } else { $null })
    TC_PHASE0_SHIFT_KIND = $(if ($ReassignKind) { '1' } else { $null })
  }
  foreach ($item in $environment.GetEnumerator()) {
    $previous[$item.Key] = [Environment]::GetEnvironmentVariable($item.Key, 'Process')
    [Environment]::SetEnvironmentVariable($item.Key, $item.Value, 'Process')
  }
  $process = Start-Process -FilePath (Join-Path $game $exe) -WorkingDirectory $game -PassThru -WindowStyle Hidden
  $deadline = [DateTime]::UtcNow.AddSeconds($(if ($PanelLifecycle -or $DynamicWidth) { 50 } else { 32 }))
  while (!$process.HasExited -and [DateTime]::UtcNow -lt $deadline) {
    if ((Test-Path (Join-Path $data 'done.txt')) -and (Test-Path (Join-Path $run 'board.bmp'))) { break }
    Start-Sleep -Milliseconds 250
  }
  if (!(Test-Path (Join-Path $data 'done.txt'))) { throw 'Probe produced no completion marker' }
  if ((Get-Content (Join-Path $data 'done.txt') -Raw).Trim() -ne 'PASS') { throw 'Probe assertion failed' }
  if (!(Test-Path (Join-Path $run 'board.bmp'))) { throw 'The game did not capture a screenshot' }
} finally {
  foreach ($item in $previous.GetEnumerator()) {
    [Environment]::SetEnvironmentVariable($item.Key, $item.Value, 'Process')
  }
  if ($process) {
    $forced = $false
    if (!$process.HasExited) {
      [void]$process.CloseMainWindow()
      if (!$process.WaitForExit(5000)) { $forced = $true; $process.Kill(); $process.WaitForExit() }
    }
    "game=$($process.ExitCode) forced=$forced" | Add-Content (Join-Path $run 'exit-codes.txt')
  }
  if (Test-Path $data) { Copy-Item -LiteralPath $data -Destination (Join-Path $run 'samples') -Recurse }
  Get-ChildItem (Join-Path $game 'tc-modloader-data') -Filter '*.log' | Copy-Item -Destination $run
}
if ($SelectionVisual) {
  $pixelOutput = & python (Join-Path $PSScriptRoot 'phase0-selection-pixels.py') (Join-Path $run 'board.bmp') 2>&1
  $pixelOutput | Set-Content (Join-Path $run 'selection-pixels.txt')
  "selection-pixels=$LASTEXITCODE" | Add-Content (Join-Path $run 'exit-codes.txt')
  if ($LASTEXITCODE) {
    $pixelOutput | Write-Host
    throw 'The native selection hint is not visible over the independent sprite'
  }
}
if ($PanelControl) {
  $panelLog = Get-Content -LiteralPath (Join-Path $run 'loader.log') -Raw
  $firstKind = if ($ReassignKind) { '0x7e' } else { '0x7d' }
  $secondKind = if ($ReassignKind) { '0x7f' } else { '0x7e' }
  $firstInstances = [regex]::Matches($panelLog,
    ('independent mod=test\.phase0-fixture local=9 kind=' + $firstKind +
     ' instance=(0x[0-9a-f]+)')) | ForEach-Object { $_.Groups[1].Value } | Sort-Object -Unique
  $checks = [ordered]@{
    original = $panelLog -match 'showing original kind=0x4 instance=0x[0-9a-f]+'
    legacy = $panelLog -match 'showing legacy custom 0x454449545f303031 instance 0x[0-9a-f]+'
    first = $firstInstances.Count -ge 2
    second = $panelLog -match ('showing independent mod=test\.phase0-fixture local=10 kind=' +
      $secondKind + ' instance=0x[0-9a-f]+')
    clear = $panelLog -match 'selected=0 showing no component'
    rejected = !$PanelReject -or
      ($panelLog -match 'showing rejected unregistered kind=0x4e instance=0x[0-9a-f]+')
  }
  $checks.GetEnumerator() | ForEach-Object { "$($_.Key)=$([int]$_.Value)" } |
    Set-Content -LiteralPath (Join-Path $run 'panel-assertions.txt')
  if (!$PanelLifecycle -and $checks.Values -contains $false) {
    Get-Content -LiteralPath (Join-Path $run 'loader.log') |
      Select-String 'Component panel: the drawer drew' | Select-Object -Last 24 | Write-Host
    throw 'The component drawer did not resolve every internal type identity'
  }
  if ($PanelLifecycle) {
    $samples = Get-Content -LiteralPath (Join-Path $run 'samples/measurements.txt')
    $before = $samples | Select-String '^panel lifecycle before-delete id=(\d+)$' | Select-Object -First 1
    $afterDelete = $samples | Select-String '^panel lifecycle after-delete absent=1 id=(\d+)$' | Select-Object -First 1
    $afterUndo = $samples | Select-String '^panel lifecycle after-undo-reselect id=(\d+)$' | Select-Object -First 1
    if (!$before -or !$afterDelete -or !$afterUndo) {
      throw 'The panel lifecycle probe did not reach select, delete and undo-reselect'
    }
    $instance = $before.Matches[0].Groups[1].Value
    if ($afterDelete.Matches[0].Groups[1].Value -ne $instance -or
        $afterUndo.Matches[0].Groups[1].Value -ne $instance) {
      throw 'The panel lifecycle probe changed the permanent instance id'
    }
    $identity = [regex]::Escape(
      "showing independent mod=test.phase0-fixture local=9 kind=$firstKind instance=0x")
    $drawerLines = @($panelLog -split "`r?`n" |
      Where-Object { $_ -match 'Component panel: the drawer drew' })
    $first = $drawerLines | Select-String $identity | Select-Object -First 1
    $cleared = $drawerLines | Select-String 'showing no component' |
      Where-Object { $first -and $_.LineNumber -gt $first.LineNumber } | Select-Object -First 1
    $again = $drawerLines | Select-String $identity |
      Where-Object { $cleared -and $_.LineNumber -gt $cleared.LineNumber } | Select-Object -First 1
    if (!$first -or !$cleared -or !$again) {
      throw 'The real component drawer did not resolve independent -> cleared -> restored selection'
    }
    [ordered]@{
      instance = $instance
      before = $first.Line
      cleared = $cleared.Line
      restored = $again.Line
    } | ConvertTo-Json | Set-Content -LiteralPath (Join-Path $run 'panel-lifecycle.json')
    Write-Host 'PASS component drawer identity survived original delete, undo and reselect'
  }
}
$save = Get-ChildItem -LiteralPath $profile -Filter circuit.data -Recurse |
  Where-Object { Test-Path -LiteralPath ($_.FullName + '.tcmod.json') } | Select-Object -First 1
if (!$save) { throw 'No native save with a kind-binding sidecar' }
& python (Join-Path $PSScriptRoot 'phase0-native-save-inspect.py') $save.FullName |
  Set-Content (Join-Path $run 'saved-v16.json') -Encoding utf8
"save-inspect=$LASTEXITCODE" | Add-Content (Join-Path $run 'exit-codes.txt')
if ($LASTEXITCODE) { throw 'The native v16 save could not be inspected' }
if ($DynamicWidth -and $sourceProfile) {
  $seedSave = Get-Content -LiteralPath (Join-Path $run 'seed-v16.json') -Raw | ConvertFrom-Json
  $finalSave = Get-Content -LiteralPath (Join-Path $run 'saved-v16.json') -Raw | ConvertFrom-Json
  $source = $seedSave.components | Where-Object { $_.x -eq -28 -and $_.y -eq 22 }
  $sink = $seedSave.components | Where-Object { $_.x -eq -20 -and $_.y -eq 22 }
  if (!$source -or !$sink) { throw 'The dynamic-width seed is missing an instance' }
  $phase = if ($ReopenProfile) { 'reopened' } else { 'redo' }
  $measurements = Get-Content -LiteralPath (Join-Path $run 'samples/measurements.txt') -Raw
  if ($measurements -notmatch "(?m)^dynamic phase=$phase id=$($source.id) sink=$($sink.id) e0/e8=3/3 ") {
    throw 'The dynamic-width check did not preserve both permanent instance IDs'
  }
  $finalSource = $finalSave.components | Where-Object id -eq $source.id
  $finalSink = $finalSave.components | Where-Object id -eq $sink.id
  if ($finalSource.word_size -ne 3 -or $finalSink.word_size -ne 8 -or
      $finalSave.wires.Count -ne 1 -or $finalSave.wires[0].x -ne -26 -or
      $finalSave.wires[0].y -ne 22 -or ($finalSave.wires[0].segments -join ',') -ne '4') {
    throw 'The v16 save did not preserve the two widths and the wire route'
  }
  Write-Host "PASS dynamic-width $phase with native v16, stable instance IDs and one wire"
}
