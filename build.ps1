<#
    build.ps1 - Newlyago 并序构建
    并行构建 32 位与 64 位两条内核线，最后统一校验产物。
#>
[CmdletBinding()]
param(
    [ValidateSet("all", "32", "64")]
    [string]$Only = "all",
    [switch]$Clean
)

$ErrorActionPreference = "Continue"
$root = Split-Path -Parent $MyInvocation.MyCommand.Path
$system = Join-Path $root "system"

if ($Clean) {
    foreach ($d in @("build", "src\build", "src64\build")) {
        $p = Join-Path $system $d
        if (Test-Path $p) { Remove-Item $p -Recurse -Force }
    }
    Write-Host "cleaned build directories" -ForegroundColor DarkGray
}

$worker = {
    param([string]$Name, [string]$ScriptPath)
    $sw = [Diagnostics.Stopwatch]::StartNew()
    $out = & python $ScriptPath 2>&1
    $code = $LASTEXITCODE
    $sw.Stop()
    [pscustomobject]@{
        Line    = $Name
        Exit    = $code
        Seconds = [math]::Round($sw.Elapsed.TotalSeconds, 1)
        Output  = ($out | Out-String)
    }
}

$total = [Diagnostics.Stopwatch]::StartNew()
$jobs = @()

if ($Only -eq "all" -or $Only -eq "64") {
    $jobs += Start-Job -Name "x64" -ScriptBlock $worker `
        -ArgumentList "x86-64 (4.x)", (Join-Path $system "src64\build64.py")
}
if ($Only -eq "all" -or $Only -eq "32") {
    $jobs += Start-Job -Name "x86" -ScriptBlock $worker `
        -ArgumentList "x86 (2.2.1)", (Join-Path $system "src\build.py")
}

$results = $jobs | Wait-Job | Receive-Job
$jobs | Remove-Job -Force
$total.Stop()

$fail = 0
foreach ($r in $results) {
    if ($r.Exit -eq 0) {
        Write-Host ("[{0}] ok  {1}s" -f $r.Line, $r.Seconds) -ForegroundColor Green
    } else {
        $fail++
        Write-Host ("[{0}] FAILED (exit {1})" -f $r.Line, $r.Exit) -ForegroundColor Red
        Write-Host $r.Output -ForegroundColor DarkYellow
    }
}

$images = Get-ChildItem -Path $system -Recurse -Filter "newlyago-*.img" -ErrorAction SilentlyContinue
if (-not $images) {
    Write-Host "no image produced" -ForegroundColor Red
    exit 1
}
foreach ($img in $images | Where-Object { $_.Length -le 2097152 }) {
    $fs = [IO.File]::OpenRead($img.FullName)
    $buf = New-Object byte[] 512
    $null = $fs.Read($buf, 0, 512)
    $fs.Close()
    $ok = if ($buf[510] -eq 0x55 -and $buf[511] -eq 0xAA) { "boot signature 55AA OK" } else { "BAD signature" }
    Write-Host ("{0,-34} {1,8} bytes  {2}" -f $img.Name, $img.Length, $ok)
}

Write-Host ("total {0}s" -f [math]::Round($total.Elapsed.TotalSeconds, 1)) -ForegroundColor Cyan
exit $fail
