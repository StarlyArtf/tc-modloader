$ErrorActionPreference = 'Stop'
$taskRepo = Split-Path $PSScriptRoot
$taskPack = Join-Path $taskRepo 'tools/Pack-Mod.ps1'
$taskCompiler = if ($env:TC_MINGW_BIN) { $env:TC_MINGW_BIN } else { 'C:/msys64/ucrt64/bin' }
$taskRoot = Join-Path ([IO.Path]::GetTempPath()) ("tc-declarative-package-" + [guid]::NewGuid().ToString('N'))
$taskMods = Join-Path $taskRoot 'game/mods'

function New-Fixture($Id, $Format) {
    $taskSource = Join-Path $taskRoot $Id
    New-Item -ItemType Directory -Force $taskSource | Out-Null
    @{format = $Format; id = $Id; name = $Id; version = '1'} |
        ConvertTo-Json | Set-Content -LiteralPath (Join-Path $taskSource 'mod.json')
    return $taskSource
}

try {
    New-Item -ItemType Directory -Force $taskMods | Out-Null
    $taskSource = New-Fixture 'components' 2
    $taskPackage = Join-Path $taskMods 'components.mod'
    foreach ($taskName in 'first', 'second') {
        $taskComponent = Join-Path $taskSource "components/$taskName"
        New-Item -ItemType Directory $taskComponent -Force | Out-Null
        foreach ($taskFile in 'component.yaml', 'sprite.png', 'logic.si') {
            [IO.File]::WriteAllBytes((Join-Path $taskComponent $taskFile),
                [byte[]](@(0, 255) + [Text.Encoding]::ASCII.GetBytes("$taskName/$taskFile")))
        }
    }
    & $taskPack -Source $taskSource -Output $taskPackage | Out-Null

    [IO.File]::AppendAllText((Join-Path $taskSource 'components/second/logic.si'), 'changed')
    & $taskPack -Source $taskSource -Output (Join-Path $taskRoot 'updated.mod') | Out-Null

    foreach ($taskFormat in 1, 2) {
        $taskResource = New-Fixture "resource$taskFormat" $taskFormat
        New-Item -ItemType Directory (Join-Path $taskResource 'files/asset') -Force | Out-Null
        Set-Content -LiteralPath (Join-Path $taskResource "files/asset/$taskFormat.txt") -Value 'overlay'
        & $taskPack -Source $taskResource -Output (Join-Path $taskMods "resource$taskFormat.mod") | Out-Null
    }

    Import-Module (Join-Path $taskRepo 'tools/ReleaseTools.psm1') -Force
    $taskEmpty = New-Fixture 'empty' 2
    $taskOrphan = New-Fixture 'orphan' 2
    New-Item -ItemType Directory (Join-Path $taskOrphan 'native') | Out-Null
    Set-Content -LiteralPath (Join-Path $taskOrphan 'native/orphan.dll') -Value 'orphan'
    foreach ($taskInvalid in $taskEmpty, $taskOrphan) {
        $taskArchive = Join-Path $taskMods ((Split-Path -Leaf $taskInvalid) + '.mod')
        New-TcDeterministicZip -SourceDirectory $taskInvalid -Output $taskArchive | Out-Null
        $taskAccepted = $false
        try { Read-TcModArchive -Package $taskArchive | Out-Null; $taskAccepted = $true }
        catch { }
        if ($taskAccepted) { throw "Packager accepted invalid fixture: $taskInvalid" }
    }
    $taskNative = New-Fixture 'native' 2
    New-Item -ItemType Directory (Join-Path $taskNative 'native') | Out-Null
    $taskManifest = Join-Path $taskNative 'mod.json'
    @{format = 2; id = 'native'; name = 'native'; version = '1'
      native = @{api = 1; entry = 'native/example.dll'}} |
        ConvertTo-Json | Set-Content -LiteralPath $taskManifest
    [byte[]]$taskDll = [byte[]]::new(256)
    $taskDll[0] = 77
    $taskDll[1] = 90
    $taskDll[60] = 64
    $taskDll[64] = 80
    $taskDll[65] = 69
    $taskDll[68] = 100
    $taskDll[69] = 134
    $taskDll[87] = 32
    [IO.File]::WriteAllBytes((Join-Path $taskNative 'native/example.dll'), $taskDll)
    & $taskPack -Source $taskNative -Output (Join-Path $taskMods 'native.mod') | Out-Null

    $taskObjects = foreach ($taskMiniz in 'miniz', 'miniz_tdef', 'miniz_tinfl', 'miniz_zip') {
        $taskObject = Join-Path $taskRoot "$taskMiniz.o"
        & "$taskCompiler/gcc.exe" -O2 -I "$taskRepo/vendor" -c "$taskRepo/vendor/$taskMiniz.c" -o $taskObject
        if ($LASTEXITCODE) { throw "Failed to compile $taskMiniz" }
        $taskObject
    }
    $taskExe = Join-Path $taskRoot 'package-test.exe'
    & "$taskCompiler/g++.exe" -std=c++17 -O2 -static -municode -I "$taskRepo/vendor" `
        "$PSScriptRoot/declarative-component-package.cpp" @taskObjects -lbcrypt -o $taskExe
    if ($LASTEXITCODE) { throw 'Package test did not compile' }
    & $taskExe (Join-Path $taskRoot 'game') (Join-Path $taskRoot 'updated.mod')
    if ($LASTEXITCODE) { throw 'Package test failed' }
} finally {
    $taskTemp = [IO.Path]::GetFullPath([IO.Path]::GetTempPath())
    $taskResolved = [IO.Path]::GetFullPath($taskRoot)
    if ($taskResolved.StartsWith($taskTemp, [StringComparison]::OrdinalIgnoreCase) -and
        [IO.Path]::GetFileName($taskResolved) -match '^tc-declarative-package-[a-f0-9]{32}$' -and
        (Test-Path -LiteralPath $taskResolved)) {
        Remove-Item -LiteralPath $taskResolved -Recurse -Force
    }
}
