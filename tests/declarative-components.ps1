$ErrorActionPreference = 'Stop'
$taskRepo = Split-Path $PSScriptRoot
$taskCompiler = if ($env:TC_MINGW_BIN) { $env:TC_MINGW_BIN } else { 'C:/msys64/ucrt64/bin' }
$taskBuild = Join-Path $taskRepo 'build'
New-Item -ItemType Directory -Force $taskBuild | Out-Null
$taskExe = Join-Path $taskBuild 'declarative-components-test.exe'
$taskHeader = Join-Path $taskRepo 'src/declarative_components.hpp'
if (!(Test-Path -LiteralPath $taskHeader)) { throw 'Declarative component parser is missing' }
$taskYaml = & "$taskRepo/tools/Build-LibYaml.ps1" -Compiler $taskCompiler -OutputDirectory $taskBuild
& "$taskCompiler/g++.exe" -std=c++17 -O2 -Wall -Wextra -Werror -Wno-misleading-indentation -static `
    -I "$taskRepo/vendor" "$PSScriptRoot/declarative-components.cpp" @taskYaml -o $taskExe
if ($LASTEXITCODE) { throw 'Declarative components test did not compile' }
& $taskExe
if ($LASTEXITCODE) { throw 'Declarative components test failed' }
