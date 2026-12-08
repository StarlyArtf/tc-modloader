param(
    [switch]$Record,
    [switch]$Check
)

$ErrorActionPreference = 'Stop'

if ($Record -eq $Check) {
    throw 'Choose exactly one of -Record or -Check'
}

$root = Split-Path -Parent $PSScriptRoot
$game = 'D:\p'
$runner = Join-Path $game 'hoodoo-gpu\tools\check_simplex.py'
$compiler = Join-Path $game 'compile.dll'
$resultPath = Join-Path $root 'build\simplex-array-probe-results.json'
$baselinePath = Join-Path $root 'tests\simplex-array-probe-baseline.json'
$python = if ($env:TC_PYTHON) { $env:TC_PYTHON } else { 'python.exe' }

$requiredCases = @(
    'fixed-index',
    'dynamic-index',
    'loop-write',
    'runtime-allocation',
    'reset-reinitialize',
    'reference-write',
    'reference-alias',
    'local-alias-direct',
    'local-alias-value-param',
    'local-alias-reference-param',
    'local-alias-reallocate',
    'local-alias-multiple',
    'local-alias-cross-helper',
    'global-reallocate-isolation',
    'dual-isolation',
    'nested-array',
    'nested-struct',
    'u1-128',
    'u8-128',
    'u16-64',
    'u32-32',
    'u64-16',
    'u1-1024',
    'u8-512'
)

$probes = @(
    @{
        source = 'tests/simplex-state-array-probe.si'
        cases = @('fixed-index', 'dynamic-index', 'loop-write',
                  'runtime-allocation', 'reset-reinitialize')
    },
    @{
        source = 'tests/simplex-state-array-multiwidth-probe.si'
        cases = @('u1-128', 'u8-128', 'u16-64', 'u32-32', 'u64-16')
    },
    @{
        source = 'tests/simplex-state-array-reference-probe.si'
        cases = @('reference-write')
    },
    @{
        source = 'tests/simplex-state-array-alias-probe.si'
        cases = @('reference-alias')
    },
    @{
        source = 'tests/simplex-state-array-local-alias-direct-probe.si'
        cases = @('local-alias-direct')
    },
    @{
        source = 'tests/simplex-state-array-local-alias-value-probe.si'
        cases = @('local-alias-value-param')
    },
    @{
        source = 'tests/simplex-state-array-local-alias-probe.si'
        cases = @('local-alias-reference-param')
    },
    @{
        source = 'tests/simplex-state-array-local-alias-reallocate-probe.si'
        cases = @('local-alias-reallocate')
    },
    @{
        source = 'tests/simplex-state-array-local-alias-multiple-probe.si'
        cases = @('local-alias-multiple')
    },
    @{
        source = 'tests/simplex-state-array-local-alias-cross-helper-probe.si'
        cases = @('local-alias-cross-helper')
    },
    @{
        source = 'tests/simplex-state-array-reallocate-global-probe.si'
        cases = @('global-reallocate-isolation')
    },
    @{
        source = 'tests/simplex-state-array-dual-instance-probe.si'
        cases = @('dual-isolation')
    },
    @{
        source = 'tests/simplex-state-array-large-probe.si'
        cases = @('u1-1024', 'u8-512')
    },
    @{
        source = 'tests/simplex-state-array-nested-struct-probe.si'
        cases = @('nested-struct')
    },
    @{
        source = 'tests/simplex-state-array-nested-probe.si'
        cases = @('nested-array')
    }
)

if (!(Test-Path -LiteralPath $runner)) {
    throw "Original compiler runner not found: $runner"
}
if (!(Test-Path -LiteralPath $compiler)) {
    throw "Original compile.dll not found: $compiler"
}

if ($Record) {
    New-Item -ItemType Directory -Force (Split-Path -Parent $resultPath) | Out-Null
    $scratch = Join-Path $root 'build\simplex-array-probe-scratch'
    New-Item -ItemType Directory -Force $scratch | Out-Null
    $results = @()
    foreach ($probe in $probes) {
        $sourcePath = Join-Path $root $probe.source
        if (!(Test-Path -LiteralPath $sourcePath)) {
            throw "Probe source not found: $sourcePath"
        }
        $stem = [IO.Path]::GetFileNameWithoutExtension($sourcePath)
        $compileStdoutPath = Join-Path $scratch ($stem + '.compile.stdout.txt')
        $compileStderrPath = Join-Path $scratch ($stem + '.compile.stderr.txt')
        $runStdoutPath = Join-Path $scratch ($stem + '.run.stdout.txt')
        $runStderrPath = Join-Path $scratch ($stem + '.run.stderr.txt')
        Remove-Item -LiteralPath $compileStdoutPath,$compileStderrPath,$runStdoutPath,$runStderrPath `
            -Force -ErrorAction SilentlyContinue

        $started = [Diagnostics.Stopwatch]::StartNew()
        & $python $runner $sourcePath --game $game 1> $compileStdoutPath 2> $compileStderrPath
        $compileExitCode = $LASTEXITCODE
        $compiled = $null
        $compileStdout = if (Test-Path -LiteralPath $compileStdoutPath) {
            Get-Content -LiteralPath $compileStdoutPath -Raw
        } else {
            ''
        }
        foreach ($line in ($compileStdout -split "`r?`n")) {
            if (!$line.StartsWith('{"bytes"')) { continue }
            try { $compiled = $line | ConvertFrom-Json } catch { }
        }
        $compileStderr = if (Test-Path -LiteralPath $compileStderrPath) {
            Get-Content -LiteralPath $compileStderrPath -Raw
        } else {
            ''
        }
        $exitCode = $null
        $runStdout = ''
        $runStderr = ''
        if ($compiled -and [string]::IsNullOrEmpty($compiled.error)) {
            & $python $runner $sourcePath --game $game --execute `
                1> $runStdoutPath 2> $runStderrPath
            $exitCode = $LASTEXITCODE
            $runStdout = if (Test-Path -LiteralPath $runStdoutPath) {
                Get-Content -LiteralPath $runStdoutPath -Raw
            } else {
                ''
            }
            $runStderr = if (Test-Path -LiteralPath $runStderrPath) {
                Get-Content -LiteralPath $runStderrPath -Raw
            } else {
                ''
            }
        }
        $started.Stop()

        $classification = if (!$compiled -or $compileExitCode -ne 0) {
            'COMPILE_FAIL'
        } elseif ($exitCode -eq 0) {
            'PASS'
        } elseif ($exitCode -gt 0 -and $exitCode -le 127) {
            'SEMANTIC_FAIL'
        } else {
            'RUNTIME_CRASH'
        }
        $results += [ordered]@{
            source = $probe.source
            cases = @($probe.cases)
            compile = $compiled
            compileExitCode = $compileExitCode
            exitCode = $exitCode
            classification = $classification
            elapsedMs = [math]::Round($started.Elapsed.TotalMilliseconds, 1)
            compileStdout = $compileStdout
            compileStderr = $compileStderr
            runStdout = $runStdout
            runStderr = $runStderr
        }
        Write-Host ("{0}: {1} (exit {2})" -f $probe.source, $classification, $exitCode)
    }
    $document = [ordered]@{
        version = 1
        game = $game
        compilerSha256 = (Get-FileHash -Algorithm SHA256 -LiteralPath $compiler).Hash.ToLowerInvariant()
        cases = $requiredCases
        results = $results
    }
    $document | ConvertTo-Json -Depth 12 | Set-Content -LiteralPath $resultPath -Encoding utf8
    Write-Host "Recorded $($results.Count) probes in $resultPath"
    exit 0
}

if (!(Test-Path -LiteralPath $resultPath)) {
    throw "Probe result file not found: $resultPath"
}
if (!(Test-Path -LiteralPath $baselinePath)) {
    throw "Probe baseline not found: $baselinePath"
}

$actual = Get-Content -LiteralPath $resultPath -Raw | ConvertFrom-Json
$baseline = Get-Content -LiteralPath $baselinePath -Raw | ConvertFrom-Json
if ($actual.compilerSha256 -ne $baseline.compilerSha256) {
    throw "Compiler hash changed: expected $($baseline.compilerSha256), got $($actual.compilerSha256)"
}

$actualCases = @{}
foreach ($result in $actual.results) {
    foreach ($case in $result.cases) {
        if ($actualCases.ContainsKey($case)) {
            throw "Duplicate probe case: $case"
        }
        $actualCases[$case] = $result.classification
    }
}
$baselineCases = @{}
foreach ($result in $baseline.results) {
    foreach ($case in $result.cases) {
        $baselineCases[$case] = $result.classification
    }
}
foreach ($case in $requiredCases) {
    if (!$actualCases.ContainsKey($case)) {
        throw "Required probe case missing: $case"
    }
    if (!$baselineCases.ContainsKey($case)) {
        throw "Baseline probe case missing: $case"
    }
    if ($actualCases[$case] -ne $baselineCases[$case]) {
        throw "Probe classification changed for ${case}: expected $($baselineCases[$case]), got $($actualCases[$case])"
    }
}
Write-Host "PASS original-compiler array probe matrix: $($requiredCases.Count) cases match $baselinePath"
