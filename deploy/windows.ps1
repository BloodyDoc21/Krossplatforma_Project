param(
    [Parameter(Mandatory = $true)][string]$BuildDirectory,
    [Parameter(Mandatory = $true)][string]$OutputDirectory,
    [Parameter(Mandatory = $true)][string]$QtPrefix
)

$ErrorActionPreference = 'Stop'
$build = (Resolve-Path -LiteralPath $BuildDirectory).Path
$qt = (Resolve-Path -LiteralPath $QtPrefix).Path
$output = [System.IO.Path]::GetFullPath($OutputDirectory)
if (Test-Path -LiteralPath $output) { throw "Output directory already exists: $output" }
$tool = Join-Path $qt 'bin/windeployqt.exe'
if (!(Test-Path -LiteralPath $tool -PathType Leaf)) { throw "windeployqt.exe not found in $qt" }
$stage = Join-Path (Split-Path $output -Parent) ('.expense-' + [guid]::NewGuid().ToString('N'))
$oldPath = $env:PATH
try {
    New-Item -ItemType Directory -Force -Path $stage | Out-Null
    $env:PATH = (Join-Path $qt 'bin') + ';' + $oldPath
    cmake --install $build --prefix $stage --config Release
    if ($LASTEXITCODE -ne 0) { throw "cmake --install failed ($LASTEXITCODE)" }

    $bin = Join-Path $stage 'bin'
    $plugins = Join-Path $bin 'plugins'
    $exe = Join-Path $bin 'ExpenseTracker.exe'
    if (!(Test-Path -LiteralPath $exe -PathType Leaf)) { throw 'ExpenseTracker.exe missing' }
    & $tool --release --no-translations --compiler-runtime --dir $bin --plugindir $plugins $exe
    if ($LASTEXITCODE -ne 0) { throw "windeployqt failed ($LASTEXITCODE)" }

    # QSQLITE is loaded dynamically; require it even if dependency scanning did not copy it.
    $sqlite = Join-Path $plugins 'sqldrivers/qsqlite.dll'
    if (!(Test-Path -LiteralPath $sqlite -PathType Leaf)) {
        $origin = Join-Path $qt 'plugins/sqldrivers/qsqlite.dll'
        if (!(Test-Path -LiteralPath $origin -PathType Leaf)) { throw 'Release QSQLITE plugin missing' }
        New-Item -ItemType Directory -Force -Path (Split-Path $sqlite -Parent) | Out-Null
        Copy-Item -LiteralPath $origin -Destination $sqlite
    }
    if (!(Test-Path -LiteralPath (Join-Path $plugins 'platforms/qwindows.dll') -PathType Leaf)) {
        throw 'QWindows platform plugin missing'
    }
    @('[Paths]', 'Prefix=.', 'Plugins=plugins') | Set-Content -Encoding Ascii -LiteralPath (Join-Path $bin 'qt.conf')
    Move-Item -LiteralPath $stage -Destination $output
    Write-Output "Portable Windows directory: $output"
} finally {
    $env:PATH = $oldPath
    if (Test-Path -LiteralPath $stage) { Remove-Item -LiteralPath $stage -Recurse -Force }
}
