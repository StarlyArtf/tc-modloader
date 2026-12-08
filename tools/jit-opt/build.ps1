$ErrorActionPreference = 'Stop'
$taskRoot = Join-Path $PSScriptRoot '../..'
$taskCompiler = if ($env:TC_MINGW_BIN) { $env:TC_MINGW_BIN } else { 'C:\msys64\ucrt64\bin' }
Push-Location $taskRoot
try {
    New-Item -ItemType Directory -Force build, dist | Out-Null
    & "$taskCompiler\gcc.exe" -O2 -Wall -Wextra -c vendor/minhook/src/hde/hde64.c -o build/jit-opt-hde64.o
    if ($LASTEXITCODE) { throw 'Instruction decoder build failed' }
    & "$taskCompiler\g++.exe" -std=c++17 -O2 -Wall -Wextra -static -municode tools/jit-opt/main.cpp build/jit-opt-hde64.o -lbcrypt -o dist/tc-jit-opt.exe
    if ($LASTEXITCODE) { throw 'Standalone JIT optimizer build failed' }

    Compress-Archive -LiteralPath @('dist/tc-jit-opt.exe', 'tools/jit-opt/README.md', 'LICENSE', 'vendor/minhook/LICENSE.txt', 'vendor/JSON-LICENSE') -DestinationPath 'dist/tc-jit-opt-win-x64.zip' -Force
} finally {
    Pop-Location
}
