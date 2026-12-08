param(
    [Parameter(Mandatory)][string]$Compiler,
    [Parameter(Mandatory)][string]$OutputDirectory
)
$ErrorActionPreference = 'Stop'
$taskSource = Join-Path (Split-Path $PSScriptRoot) 'vendor/libyaml'
foreach ($taskName in 'api', 'reader', 'scanner', 'parser') {
    $taskObject = Join-Path $OutputDirectory "libyaml-$taskName.o"
    & "$Compiler/gcc.exe" -O2 -DYAML_DECLARE_STATIC -DHAVE_CONFIG_H=1 `
        -I $taskSource -c "$taskSource/$taskName.c" -o $taskObject
    if ($LASTEXITCODE) { throw "LibYAML compilation failed: $taskName" }
    $taskObject
}
