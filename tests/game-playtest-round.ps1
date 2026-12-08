function Invoke-GamePlaytestRound {
  param(
    [Parameter(Mandatory = $true)][string]$GameSource,
    [Parameter(Mandatory = $true)][string]$Repository,
    [Parameter(Mandatory = $true)][string]$Name,
    [Parameter(Mandatory = $true)][scriptblock]$Run
  )
  if ($Name -notmatch '^[a-z][a-z0-9-]+$') { throw "Invalid playtest name '$Name'" }
  $source = (Resolve-Path -LiteralPath $GameSource).ProviderPath
  $build = (New-Item -ItemType Directory -Force -Path (Join-Path $Repository 'build')).FullName
  $runId = [guid]::NewGuid().ToString('N')
  $runName = "$Name-$runId"
  # The native package cache appends a digest and payload path under game/.
  # Keep the sandbox name short for managed worktrees.
  $sandboxName = "tcm-$($runId.Substring(0, 12))"
  $sandboxParent = (Resolve-Path -LiteralPath $build).ProviderPath
  $sandbox = Join-Path $sandboxParent $sandboxName
  $report = Join-Path $build "test-results/$runName"
  $game = Join-Path $sandbox 'game'
  New-Item -ItemType Directory -Force -Path $report | Out-Null
  New-Item -ItemType Directory -Path $sandbox | Out-Null
  try {
    New-Item -ItemType Directory -Path $game,(Join-Path $game 'mods') | Out-Null
    foreach ($name in @('asset', 'campaign', 'translations')) {
      Copy-Item -LiteralPath (Join-Path $source $name) -Destination $game -Recurse
    }
    foreach ($name in @('Turing Complete.exe', 'compile.dll', 'tc_game_engine.dll',
                         'soft_oal.dll', 'steam_api64.dll', 'libgcc_s_seh-1.dll', 'libwinpthread-1.dll')) {
      Copy-Item -LiteralPath (Join-Path $source $name) -Destination $game
    }
    Copy-Item -LiteralPath (Join-Path $Repository 'dist/tc-loader.dll') -Destination (Join-Path $game 'game_engine.dll')
    & $Run $game $sandbox $report
  } finally {
    try {
      foreach ($name in @('loader.log', 'fault.log')) {
        $log = Join-Path $game "tc-modloader-data/$name"
        if (Test-Path -LiteralPath $log -PathType Leaf) {
          Copy-Item -LiteralPath $log -Destination $report -Force
        }
      }
    } finally {
      $resolved = (Resolve-Path -LiteralPath $sandbox).ProviderPath
      if ([IO.Path]::GetDirectoryName($resolved) -ne $sandboxParent -or
          [IO.Path]::GetFileName($resolved) -ne $sandboxName -or
          ((Get-Item -LiteralPath $resolved).Attributes -band [IO.FileAttributes]::ReparsePoint)) {
        throw "Unexpected playtest sandbox path: $resolved"
      }
      for ($attempt = 1; $attempt -le 5; ++$attempt) {
        try {
          Remove-Item -LiteralPath $resolved -Recurse -Force -ErrorAction Stop
          break
        } catch [IO.IOException] {
          if ($attempt -eq 5) { throw }
          Start-Sleep -Milliseconds 250
        }
      }
      Write-Host "Sandbox removed. Reports: $report"
    }
  }
}

function Invoke-GamePlaytestCase {
  param(
    [Parameter(Mandatory = $true)][string]$Game,
    [Parameter(Mandatory = $true)][string]$Profile,
    [Parameter(Mandatory = $true)][scriptblock]$Check
  )
  New-Item -ItemType Directory -Force -Path $Profile | Out-Null
  $environment = @{
    USERPROFILE = $Profile
    APPDATA = Join-Path $Profile 'AppData/Roaming'
    LOCALAPPDATA = Join-Path $Profile 'AppData/Local'
  }
  $previous = @{}
  $process = $null
  try {
    foreach ($entry in $environment.GetEnumerator()) {
      $previous[$entry.Key] = [Environment]::GetEnvironmentVariable($entry.Key, 'Process')
      [Environment]::SetEnvironmentVariable($entry.Key, $entry.Value, 'Process')
    }
    $process = Start-Process -FilePath (Join-Path $Game 'Turing Complete.exe') `
      -WorkingDirectory $Game -WindowStyle Hidden -PassThru
    & $Check $process
  } finally {
    try {
      if ($process -and !$process.HasExited) {
        [void]$process.CloseMainWindow()
        if (!$process.WaitForExit(3000)) {
          try {
            $process.Kill()
          } catch {
            $owned = Get-CimInstance Win32_Process -Filter "ProcessId=$($process.Id)"
            $executable = (Resolve-Path -LiteralPath (Join-Path $Game 'Turing Complete.exe')).ProviderPath
            if ($owned -and $owned.ExecutablePath -eq $executable) {
              $termination = Invoke-CimMethod -InputObject $owned -MethodName Terminate
              if ($termination.ReturnValue) { throw "Playtest process stop failed: $($termination.ReturnValue)" }
            }
          }
          if (!$process.WaitForExit(5000)) { throw 'Playtest game failed to exit' }
        }
      }
    } finally {
      foreach ($entry in $previous.GetEnumerator()) {
        [Environment]::SetEnvironmentVariable($entry.Key, $entry.Value, 'Process')
      }
      if ($process) { $process.Dispose() }
    }
  }
}
