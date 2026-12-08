param(
    [Parameter(Mandatory = $true)]
    [string]$TvIp,

    [string]$IpkPath = "",
    [string]$User = "root",
    [int]$Port = 22,
    [switch]$TailLog
)

$ErrorActionPreference = "Stop"

if (-not $IpkPath) {
    $found = Get-ChildItem -Path (Join-Path $PSScriptRoot "..\dist") -Filter "*.ipk" -ErrorAction SilentlyContinue | Select-Object -First 1
    if (-not $found) {
        throw "No .ipk found in dist/. Pass -IpkPath <path-to-ipk> or download the build artifact from GitHub Actions."
    }
    $IpkPath = $found.FullName
}

if (-not (Test-Path $IpkPath)) {
    throw "IPK file not found: $IpkPath"
}

$AppId = "org.webosbrew.mpv"
$RemoteTmp = "/tmp/$(Split-Path $IpkPath -Leaf)"

Write-Host "==> Uploading $IpkPath to ${User}@${TvIp}:${RemoteTmp}"
scp -P $Port "$IpkPath" "${User}@${TvIp}:${RemoteTmp}"

Write-Host "==> Installing $AppId via luna-send"
$installCmd = "luna-send -n 1 luna://com.webos.appInstallService/dev/install '{\"id\":\"$AppId\",\"ipkUrl\":\"$RemoteTmp\",\"subscribe\":false}' && rm -f '$RemoteTmp'"
ssh -p $Port "${User}@${TvIp}" $installCmd

Write-Host "==> Launching $AppId"
ssh -p $Port "${User}@${TvIp}" "luna-send -n 1 luna://com.webos.applicationManager/launch '{\"id\":\"$AppId\"}'"

if ($TailLog) {
    Write-Host "==> Tailing /tmp/mpv-webos.log (Ctrl+C to stop)"
    ssh -p $Port "${User}@${TvIp}" "sleep 1; tail -f /tmp/mpv-webos.log"
}
