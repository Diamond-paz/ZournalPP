param(
    [Parameter(ValueFromRemainingArguments = $true)]
    [string[]]$Files
)

$ErrorActionPreference = 'Stop'
$RepoRoot = Split-Path -Parent $MyInvocation.MyCommand.Path
$DistBin = Join-Path $RepoRoot 'build\dist\bin'
$BuildRoot = Join-Path $RepoRoot 'build'
$ProfileRoot = Join-Path $RepoRoot 'portable-profile'

$ConfigDir = Join-Path $ProfileRoot 'config'
$DataDir = Join-Path $ProfileRoot 'data'
$CacheDir = Join-Path $ProfileRoot 'cache'
New-Item -ItemType Directory -Force -Path $ConfigDir, $DataDir, $CacheDir | Out-Null

# Isolate Zournal settings completely from stock Xournal++
$env:XDG_CONFIG_HOME = $ConfigDir
$env:XDG_DATA_HOME = $DataDir
$env:XDG_CACHE_HOME = $CacheDir
$env:LOCALAPPDATA = $ProfileRoot
$env:APPDATA = $ConfigDir

$Exe = Join-Path $DistBin 'Zournal++.exe'
if (-not (Test-Path $Exe)) {
    $Exe = Join-Path $DistBin 'zournal.exe'
}
if (-not (Test-Path $Exe)) {
    $Exe = Join-Path $BuildRoot 'xournalpp.exe'
    $env:PATH = "C:\msys64\ucrt64\bin;$env:PATH"
}

Write-Host "Launching Zournal++: $Exe"
if ($Files -and $Files.Count -gt 0) {
    Start-Process -FilePath $Exe -ArgumentList $Files
} else {
    Start-Process -FilePath $Exe
}
