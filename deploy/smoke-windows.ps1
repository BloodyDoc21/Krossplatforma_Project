[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)][string]$DistributionDirectory,
    [string]$EvidenceDirectory,
    [ValidateRange(5, 120)][int]$TimeoutSeconds = 25,
    [switch]$SkipGui
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version 2.0

if ([Environment]::OSVersion.Platform -ne [PlatformID]::Win32NT) {
    throw 'Run this smoke test on Windows, not from WSL/Linux.'
}
# Registry entries can exist on genuine Windows. Check for Wine's actual ntdll export.
if (!('ExpenseSmoke.WindowsEnvironment' -as [type])) {
    Add-Type -TypeDefinition @"
using System;
using System.Runtime.InteropServices;
namespace ExpenseSmoke {
    public static class WindowsEnvironment {
        [DllImport("kernel32.dll", CharSet = CharSet.Unicode)]
        private static extern IntPtr GetModuleHandle(string name);
        [DllImport("kernel32.dll", CharSet = CharSet.Ansi, ExactSpelling = true)]
        private static extern IntPtr GetProcAddress(IntPtr module, string name);
        public static bool IsWine() {
            IntPtr module = GetModuleHandle("ntdll.dll");
            return module != IntPtr.Zero && GetProcAddress(module, "wine_get_version") != IntPtr.Zero;
        }
    }
}
"@
}
if ([ExpenseSmoke.WindowsEnvironment]::IsWine()) {
    throw 'Wine does not count as a Windows runtime test.'
}

function Assert-True {
    param([bool]$Condition, [string]$Failure)
    if (!$Condition) { throw $Failure }
}

function Invoke-IsolatedProcess {
    param([string]$Exe, [string[]]$Commands, [bool]$Gui)
    $info = New-Object System.Diagnostics.ProcessStartInfo
    $info.FileName = $Exe
    $info.WorkingDirectory = Split-Path -LiteralPath $Exe
    $info.UseShellExecute = $false
    $info.CreateNoWindow = $true
    $info.RedirectStandardInput = !$Gui
    $info.RedirectStandardOutput = $true
    $info.RedirectStandardError = $true
    $info.StandardOutputEncoding = [System.Text.Encoding]::UTF8
    $info.StandardErrorEncoding = [System.Text.Encoding]::UTF8
    if (!$Gui) { $info.Arguments = '--console' }
    $process = [System.Diagnostics.Process]::Start($info)
    if ($null -eq $process) { throw 'Could not start ExpenseTracker.exe.' }
    try {
        $stdoutTask = $process.StandardOutput.ReadToEndAsync()
        $stderrTask = $process.StandardError.ReadToEndAsync()
        $windowWasShown = $false
        if (!$Gui) {
            foreach ($command in $Commands) { $process.StandardInput.WriteLine($command) }
            $process.StandardInput.Close()
        } else {
            $deadline = [Diagnostics.Stopwatch]::StartNew()
            while (!$process.HasExited -and $deadline.Elapsed.TotalSeconds -lt $TimeoutSeconds) {
                $process.Refresh()
                if ($process.MainWindowHandle -ne [IntPtr]::Zero) {
                    $windowWasShown = $true
                    break
                }
                Start-Sleep -Milliseconds 150
            }
            if ($windowWasShown -and !$process.CloseMainWindow()) {
                throw 'GUI created a window, but it did not accept a normal close request.'
            }
            if (!$windowWasShown -and !$process.HasExited) {
                throw 'GUI process ran, but no visible main window was observed. Use an interactive Windows desktop.'
            }
        }
        if (!$process.WaitForExit($TimeoutSeconds * 1000)) {
            throw ('ExpenseTracker did not exit within {0} seconds.' -f $TimeoutSeconds)
        }
        $stdout = $stdoutTask.GetAwaiter().GetResult()
        $stderr = $stderrTask.GetAwaiter().GetResult()
        if ($process.ExitCode -ne 0) {
            throw ('ExpenseTracker exited {0}. stderr: {1}' -f $process.ExitCode, $stderr.Trim())
        }
        if ($Gui -and !$windowWasShown) {
            throw ('ExpenseTracker quit before showing its main window. stderr: {0}' -f $stderr.Trim())
        }
        [PSCustomObject]@{ Stdout = $stdout; Stderr = $stderr; WindowWasShown = $windowWasShown }
    } finally {
        if (!$process.HasExited) {
            $process.Kill()
            [void]$process.WaitForExit(5000)
        }
        $process.Dispose()
    }
}

$sourceItem = Get-Item -LiteralPath $DistributionDirectory
Assert-True $sourceItem.PSIsContainer 'The distribution path must be a directory.'
$source = $sourceItem.FullName
$required = @(
    'bin\ExpenseTracker.exe', 'bin\qt.conf', 'bin\Qt6Core.dll', 'bin\Qt6Gui.dll',
    'bin\Qt6Widgets.dll', 'bin\Qt6Sql.dll', 'bin\Qt6Network.dll',
    'bin\plugins\platforms\qwindows.dll', 'bin\plugins\sqldrivers\qsqlite.dll'
)
foreach ($file in $required) {
    Assert-True (Test-Path -LiteralPath (Join-Path $source $file) -PathType Leaf) ('Missing distribution file: ' + $file)
}
$evidence = $null
if ($EvidenceDirectory) {
    $evidence = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($EvidenceDirectory)
    Assert-True (!(Test-Path -LiteralPath $evidence)) 'The evidence directory already exists; choose a fresh path.'
}
$tempRoot = (Resolve-Path -LiteralPath ([System.IO.Path]::GetTempPath())).ProviderPath
$scratch = Join-Path $tempRoot ('ExpenseTracker-smoke-' + [Guid]::NewGuid().ToString('N'))
$sourcePrefix = $source.TrimEnd('\') + '\'
Assert-True (!$scratch.StartsWith($sourcePrefix, [StringComparison]::OrdinalIgnoreCase)) 'The distribution cannot contain the temporary smoke-test directory.'
if ($evidence) {
    Assert-True (!$evidence.StartsWith($sourcePrefix, [StringComparison]::OrdinalIgnoreCase)) 'The evidence directory must be outside the distribution.'
}

$cleanVariables = @(
    'PATH', 'QT_PLUGIN_PATH', 'QT_QPA_PLATFORM_PLUGIN_PATH', 'QT_QPA_PLATFORM',
    'QT_QPA_GENERIC_PLUGINS', 'QML_IMPORT_PATH', 'QML2_IMPORT_PATH', 'QT_DEBUG_PLUGINS',
    'QT_LOGGING_RULES', 'QT_MESSAGE_PATTERN', 'EXPENSE_TRACKER_DATA_DIR'
)
$previous = @{}
foreach ($name in $cleanVariables) {
    $previous[$name] = [Environment]::GetEnvironmentVariable($name, 'Process')
}
$scratchCreated = $false
try {
    New-Item -ItemType Directory -Path $scratch | Out-Null
    $scratchCreated = $true
    $relocated = Join-Path $scratch ('relocated package ' + [char]0x0416)
    Copy-Item -LiteralPath $source -Destination $relocated -Recurse
    $exe = Join-Path $relocated 'bin\ExpenseTracker.exe'
    $data = Join-Path $scratch ('synthetic data ' + [char]0x0422)
    foreach ($name in $cleanVariables) { [Environment]::SetEnvironmentVariable($name, $null, 'Process') }
    $env:PATH = (Join-Path $env:SystemRoot 'System32') + ';' + $env:SystemRoot
    $env:EXPENSE_TRACKER_DATA_DIR = $data

    $write = Invoke-IsolatedProcess -Exe $exe -Commands @(
        'add 12.34 Test transport', 'add 5,66 Test lunch', 'add 0 Invalid zero',
        'add 1.001 Invalid precision', 'list', 'total', 'exit'
    ) -Gui $false
    $read = Invoke-IsolatedProcess -Exe $exe -Commands @('list', 'total', 'exit') -Gui $false
    $sep = [regex]::Escape([string][char]0x2014)
    Assert-True ($read.Stdout -match ('(?m)^Test transport ' + $sep + ' 12,34 ')) 'The positive decimal-point expense did not persist.'
    Assert-True ($read.Stdout -match ('(?m)^Test lunch ' + $sep + ' 5,66 ')) 'The positive decimal-comma expense did not persist.'
    Assert-True ($read.Stdout -match ('(?m)^' + ('\u0418\u0442\u043e\u0433\u043e') + ': 18,00 ')) 'The two persisted expenses did not total 18.00.'
    Assert-True ($read.Stdout -notmatch 'Invalid (zero|precision)') 'An invalid expense was persisted.'

    $db = Join-Path $data 'expenses.sqlite'
    Assert-True (Test-Path -LiteralPath $db -PathType Leaf) 'The isolated database did not get created.'
    $dbBytes = [System.IO.File]::ReadAllBytes($db)
    Assert-True (($dbBytes.Length -ge 16) -and ([System.Text.Encoding]::ASCII.GetString($dbBytes, 0, 15) -eq 'SQLite format 3') -and ($dbBytes[15] -eq 0)) 'The isolated file does not have a SQLite header.'

    $log = Join-Path $data 'expense-actions.log'
    Assert-True (Test-Path -LiteralPath $log -PathType Leaf) 'The isolated audit log did not get created.'
    $logText = Get-Content -LiteralPath $log -Raw
    $auditLine = '^\d{4}-\d{2}-\d{2}T\d{2}:\d{2}:\d{2}\.\d{3}Z \[(?:INFO|WARN)\] [a-z_]+ (?:ok|failed)$'
    foreach ($line in ($logText.Trim() -split '\r?\n')) {
        Assert-True ($line -match $auditLine) 'Unexpected payload in the audit log; only timestamp, action and result are allowed.'
    }
    Assert-True ([regex]::Matches($logText, '(?m)\[INFO\] add ok\r?$').Count -eq 2) 'Expected two successful add actions in the audit log.'
    Assert-True ([regex]::Matches($logText, '(?m)\[WARN\] add failed\r?$').Count -eq 2) 'Expected two rejected add actions in the audit log.'

    $guiResult = 'SKIPPED (noninteractive process check)'
    if (!$SkipGui) {
        $gui = Invoke-IsolatedProcess -Exe $exe -Gui $true
        $guiResult = 'PASS (main window appeared and closed normally)'
    }
    $summary = @(
        'ExpenseTracker Windows smoke test',
        ('Timestamp UTC: ' + [DateTime]::UtcNow.ToString('o')),
        ('Platform: ' + [Environment]::OSVersion.VersionString),
        ('Architecture: ' + $env:PROCESSOR_ARCHITECTURE),
        ('ExpenseTracker.exe SHA256: ' + (Get-FileHash -LiteralPath $exe -Algorithm SHA256).Hash),
        'PASS: package opened from a new path containing spaces and non-ASCII characters, with no Qt SDK paths.',
        'PASS: two synthetic expenses survived a restart, total 18.00; zero and excess precision rejected.',
        'PASS: isolated SQLite database and minimal, amount-free audit log.',
        ('GUI: ' + $guiResult),
        'Manual checks, not covered here: tray hide/restore, Windows Explorer, visual screenshot, live HTTPS.'
    )
    if ($evidence) {
        New-Item -ItemType Directory -Path $evidence | Out-Null
        $summary | Set-Content -LiteralPath (Join-Path $evidence 'windows-smoke.txt') -Encoding UTF8
        $write.Stdout | Set-Content -LiteralPath (Join-Path $evidence 'windows-write.txt') -Encoding UTF8
        $read.Stdout | Set-Content -LiteralPath (Join-Path $evidence 'windows-reopen.txt') -Encoding UTF8
        $logText | Set-Content -LiteralPath (Join-Path $evidence 'windows-audit-synthetic.txt') -Encoding UTF8
    }
    $summary
} finally {
    foreach ($name in $cleanVariables) {
        [Environment]::SetEnvironmentVariable($name, $previous[$name], 'Process')
    }
    if ($scratchCreated -and (Test-Path -LiteralPath $scratch -PathType Container)) {
        $item = Get-Item -LiteralPath $scratch -Force
        $sameParent = $item.Parent.FullName.TrimEnd([IO.Path]::DirectorySeparatorChar).Equals(
            $tempRoot.TrimEnd([IO.Path]::DirectorySeparatorChar), [StringComparison]::OrdinalIgnoreCase)
        $isLink = [bool]($item.Attributes -band [IO.FileAttributes]::ReparsePoint)
        if (!$isLink -and $sameParent -and $item.Name -match '^ExpenseTracker-smoke-[0-9a-f]{32}$') {
            Remove-Item -LiteralPath $item.FullName -Recurse -Force
        } else {
            Write-Warning 'Skipped automatic cleanup because the scratch path failed verification.'
        }
    }
}