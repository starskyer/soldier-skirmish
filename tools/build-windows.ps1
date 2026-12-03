param(
    [ValidateSet('Debug', 'Release')][string]$Configuration = 'Debug',
    [string]$Msys2Root = $env:MSYS2_ROOT,
    [switch]$Run,
    [switch]$Package
)
$ErrorActionPreference = 'Stop'
if ($Package -and $Configuration -ne 'Release') { throw 'Packaging requires -Configuration Release.' }
$projectRoot = Split-Path $PSScriptRoot -Parent
if (!$Msys2Root) {
    $workspaceTools = Join-Path $projectRoot '..\..\.portable\msys64'
    $Msys2Root = @($workspaceTools, 'C:\msys64') |
        Where-Object { Test-Path -LiteralPath (Join-Path $_ 'ucrt64\bin\g++.exe') } |
        Select-Object -First 1
}
if (!$Msys2Root) { throw 'MSYS2 UCRT64 not found. See docs/RELEASING.md, or pass -Msys2Root.' }
$Msys2Root = (Resolve-Path -LiteralPath $Msys2Root).Path
$oldPath = $env:Path
try {
    $env:Path = "${Msys2Root}\ucrt64\bin;${Msys2Root}\usr\bin;$oldPath"
    foreach ($command in 'g++.exe', 'cmake.exe', 'ninja.exe', 'gdb.exe') {
        if (!(Test-Path -LiteralPath (Join-Path $Msys2Root "ucrt64\bin\$command"))) {
            throw "Missing UCRT64 tool: $command. Install the packages listed in docs/RELEASING.md."
        }
    }
    $preset = 'windows-' + $Configuration.ToLowerInvariant()
    Push-Location -LiteralPath $projectRoot
    try {
        & cmake --preset $preset "-DCMAKE_CXX_COMPILER=$Msys2Root/ucrt64/bin/g++.exe"
        if ($LASTEXITCODE) { throw 'CMake configure failed.' }
        & cmake --build --preset $preset --parallel
        if ($LASTEXITCODE) { throw 'Build failed.' }
        & ctest --preset $preset
        if ($LASTEXITCODE) { throw 'Tests failed.' }
        if ($Package) {
            & (Join-Path $Msys2Root 'ucrt64\bin\python.exe') tools/package_windows.py --build-dir "build/$preset" --output-dir dist/current
            if ($LASTEXITCODE) { throw 'Packaging failed.' }
        }
        if ($Run) { & (Join-Path $projectRoot "build\$preset\soldier-skirmish.exe") }
    } finally { Pop-Location }
} finally { $env:Path = $oldPath }
