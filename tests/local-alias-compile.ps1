$ErrorActionPreference = 'Stop'

$repo = Split-Path $PSScriptRoot
$compiler = if ($env:TC_MINGW_BIN) { $env:TC_MINGW_BIN } else { 'C:/msys64/ucrt64/bin' }
$game = 'D:\p'
$runner = Join-Path $game 'hoodoo-gpu\tools\check_simplex.py'
$python = if ($env:TC_PYTHON) { $env:TC_PYTHON } else { 'python.exe' }
$build = Join-Path $repo 'build'
$scratch = Join-Path $build 'local-alias-compile'
$dumper = Join-Path $build 'declarative-alias-flat-dump.exe'
$rebindDumper = Join-Path $build 'declarative-alias-rebind-dump.exe'
$source = Join-Path $scratch 'local-alias.si'
New-Item -ItemType Directory -Force $build,$scratch | Out-Null

$yaml = & (Join-Path $repo 'tools\Build-LibYaml.ps1') `
    -Compiler $compiler -OutputDirectory $build
& (Join-Path $compiler 'g++.exe') -std=c++17 -O2 -Wall -Wextra -Werror `
    -Wno-misleading-indentation -Wno-free-nonheap-object -static `
    -I (Join-Path $repo 'vendor') `
    (Join-Path $PSScriptRoot 'declarative-alias-flat-dump.cpp') @yaml -o $dumper
if ($LASTEXITCODE) { throw 'Local-alias source dumper did not compile' }
& (Join-Path $compiler 'g++.exe') -std=c++17 -O2 -Wall -Wextra -Werror `
    -Wno-misleading-indentation -Wno-free-nonheap-object -static `
    -I (Join-Path $repo 'vendor') `
    (Join-Path $PSScriptRoot 'declarative-alias-rebind-dump.cpp') @yaml -o $rebindDumper
if ($LASTEXITCODE) { throw 'Local-alias rebind dumper did not compile' }

& $dumper 1> $source
if ($LASTEXITCODE) { throw 'Local-alias source generation failed' }

$compileOut = Join-Path $scratch 'compile.out'
$compileErr = Join-Path $scratch 'compile.err'
& $python $runner $source --game $game 1> $compileOut 2> $compileErr
if ($LASTEXITCODE) {
    throw ("Local-alias source did not compile: " +
        (Get-Content -LiteralPath $compileErr -Raw))
}

$runOut = Join-Path $scratch 'run.out'
$runErr = Join-Path $scratch 'run.err'
& $python $runner $source --game $game --execute 1> $runOut 2> $runErr
$runExitCode = $LASTEXITCODE
if ($runExitCode) {
    throw ("Local-alias source failed with exit ${runExitCode}: " +
        (Get-Content -LiteralPath $runErr -Raw))
}

Write-Host 'PASS local array aliases through six-case normalization'

$rebindSource = Join-Path $scratch 'local-alias-rebind.si'
& $rebindDumper 1> $rebindSource
if ($LASTEXITCODE) { throw 'Local-alias rebind source generation failed' }

$rebindCompileOut = Join-Path $scratch 'rebind.compile.out'
$rebindCompileErr = Join-Path $scratch 'rebind.compile.err'
& $python $runner $rebindSource --game $game 1> $rebindCompileOut 2> $rebindCompileErr
if ($LASTEXITCODE) {
    throw ("Local-alias rebind source did not compile: " +
        (Get-Content -LiteralPath $rebindCompileErr -Raw))
}

$rebindRunOut = Join-Path $scratch 'rebind.run.out'
$rebindRunErr = Join-Path $scratch 'rebind.run.err'
& $python $runner $rebindSource --game $game --execute 1> $rebindRunOut 2> $rebindRunErr
$rebindExitCode = $LASTEXITCODE
if ($rebindExitCode) {
    throw ("Local-alias rebind source failed with exit ${rebindExitCode}: " +
        (Get-Content -LiteralPath $rebindRunErr -Raw))
}

Write-Host 'PASS local array alias rebinding preserves the original payload'
