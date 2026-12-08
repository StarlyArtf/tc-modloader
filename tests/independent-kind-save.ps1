param([string[]]$CircuitFixture = @())

$ErrorActionPreference = 'Stop'
$taskRepo = Split-Path $PSScriptRoot
$taskCompiler = if ($env:TC_MINGW_BIN) { $env:TC_MINGW_BIN } else { 'C:\msys64\ucrt64\bin' }
$taskBuild = Join-Path $taskRepo 'build'
New-Item -ItemType Directory -Force $taskBuild | Out-Null
$taskExe = Join-Path $taskBuild 'independent-kind-save-test.exe'
& "$taskCompiler\g++.exe" -std=c++17 -O2 -static "-I$taskRepo\vendor" `
  (Join-Path $PSScriptRoot 'independent-kind-save.cpp') -o $taskExe -lbcrypt
if ($LASTEXITCODE) { throw 'Independent kind save test did not compile' }
$taskCase = Join-Path $taskBuild ('independent-kind-save-' + [Guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $taskCase | Out-Null
try {
  & $taskExe $taskCase @CircuitFixture
  if ($LASTEXITCODE) { throw 'Independent kind save test failed' }
} finally {
  $taskResolved = (Resolve-Path -LiteralPath $taskCase).ProviderPath
  $taskParent = (Resolve-Path -LiteralPath $taskBuild).ProviderPath
  if ([IO.Path]::GetDirectoryName($taskResolved) -eq $taskParent -and
      [IO.Path]::GetFileName($taskResolved) -match '^independent-kind-save-[a-f0-9]{32}$') {
    Remove-Item -LiteralPath $taskResolved -Recurse -Force
  }
}
