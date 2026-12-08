$ErrorActionPreference = 'Stop'

$repo = Split-Path $PSScriptRoot
$compiler = if ($env:TC_MINGW_BIN) { $env:TC_MINGW_BIN } else { 'C:/msys64/ucrt64/bin' }
$game = 'D:\p'
$runner = Join-Path $game 'hoodoo-gpu\tools\check_simplex.py'
$python = if ($env:TC_PYTHON) { $env:TC_PYTHON } else { 'python.exe' }
$build = Join-Path $repo 'build'
$dumper = Join-Path $build 'declarative-flat-array-dump.exe'
$scratch = Join-Path $build 'flat-array-compile'
New-Item -ItemType Directory -Force $build,$scratch | Out-Null

$yaml = & (Join-Path $repo 'tools\Build-LibYaml.ps1') `
    -Compiler $compiler -OutputDirectory $build
& (Join-Path $compiler 'g++.exe') -std=c++17 -O2 -Wall -Wextra -Werror `
    -Wno-misleading-indentation -Wno-free-nonheap-object -static -I (Join-Path $repo 'vendor') `
    (Join-Path $PSScriptRoot 'declarative-flat-array-dump.cpp') @yaml -o $dumper
if ($LASTEXITCODE) {
    throw 'Declarative flat-array source dumper did not compile'
}

$cases = @(
    @{ width = 'scalar' },
    @{ width = 'U1'; capacity = 128; index = 127; value = '1' },
    @{ width = 'U1'; capacity = 1024; index = 1023; value = '1' },
    @{ width = 'U8'; capacity = 128; index = 127; value = '0xA5' },
    @{ width = 'U8'; capacity = 512; index = 511; value = '0x5A' },
    @{ width = 'U16'; capacity = 64; index = 63; value = '0xABCD' },
    @{ width = 'U32'; capacity = 32; index = 31; value = '0x89ABCDEF' },
    @{ width = 'U64'; capacity = 16; index = 15; value = '0x0123456789ABCDEF' }
)

$measurements = foreach ($case in $cases) {
    $name = if ($case.width -eq 'scalar') { 'scalar' } else { '{0}-{1}' -f $case.width, $case.capacity }
    $source = Join-Path $scratch ($name + '.si')
    [string[]]$arguments = if ($name -eq 'scalar') {
        '--scalar'
    } else {
        $case.width, $case.capacity, $case.index, $case.value
    }
    & $dumper @arguments 1> $source
    if ($LASTEXITCODE) {
        throw "Could not generate $name"
    }

    $compileOut = Join-Path $scratch ($name + '.compile.out')
    $compileErr = Join-Path $scratch ($name + '.compile.err')
    $compileTimer = [Diagnostics.Stopwatch]::StartNew()
    & $python $runner $source --game $game 1> $compileOut 2> $compileErr
    $compileTimer.Stop()
    if ($LASTEXITCODE) {
        throw ("$name did not compile: " + (Get-Content -LiteralPath $compileErr -Raw))
    }

    $runOut = Join-Path $scratch ($name + '.run.out')
    $runErr = Join-Path $scratch ($name + '.run.err')
    & $python $runner $source --game $game --execute 1> $runOut 2> $runErr
    $runExitCode = $LASTEXITCODE
    if ($runExitCode) {
        throw ("$name failed at runtime with exit ${runExitCode}: " +
            (Get-Content -LiteralPath $runErr -Raw))
    }
    Write-Host "PASS $name flattened State through original compiler"
    $compiled = Get-Content -LiteralPath $compileOut -Raw | ConvertFrom-Json
    [ordered]@{
        case = $name
        sourceBytes = (Get-Item -LiteralPath $source).Length
        compiledBytes = $compiled.bytes
        compilerProcessWallMs = [math]::Round($compileTimer.Elapsed.TotalMilliseconds, 1)
    }
}
$measurements | ConvertTo-Json | Set-Content -LiteralPath (Join-Path $scratch 'metrics.json')
