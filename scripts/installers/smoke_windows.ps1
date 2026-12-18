# Installs the built Windows setup on a clean machine and checks that it really works:
# fresh install, page load with JavaScript, built-in pages, and the upgrade from the public release.
param([Parameter(Mandatory)][string]$NewSetup, [Parameter(Mandatory)][string]$Version)
$ErrorActionPreference = "Stop"
$out = (New-Item -ItemType Directory -Force smoke-out).FullName
$web = (New-Item -ItemType Directory -Force "$env:RUNNER_TEMP\smoke-web").FullName
$NewSetup = (Resolve-Path $NewSetup).Path
$data = Join-Path $env:LOCALAPPDATA "horeyeus-base"
$dir = Join-Path $env:LOCALAPPDATA "Programs\Prowseir"
$url = "http://127.0.0.1:8765/page.html"
$script:failed = 0

Set-Content "$web\page.html" '<!doctype html><meta charset="utf-8"><title>HOREYEUS-SMOKE</title><h1>Prowseir smoke page</h1><p id="r" style="font-size:40px">JavaScript did not run</p><script>document.getElementById("r").textContent="JavaScript ran: "+(6*7);fetch("/js-ok?v="+(6*7))</script>'
$server = Start-Process python -ArgumentList "-u", "-m", "http.server", "8765", "--bind", "127.0.0.1" -WorkingDirectory $web `
  -RedirectStandardError "$out\server.log" -RedirectStandardOutput "$out\server.out" -PassThru -NoNewWindow

Add-Type -AssemblyName System.Windows.Forms, System.Drawing
function Shot($name) {
  $b = [System.Windows.Forms.Screen]::PrimaryScreen.Bounds
  $bmp = New-Object System.Drawing.Bitmap $b.Width, $b.Height
  $g = [System.Drawing.Graphics]::FromImage($bmp)
  $g.CopyFromScreen($b.Location, [System.Drawing.Point]::Empty, $b.Size)
  $bmp.Save("$out\$name.png"); $g.Dispose(); $bmp.Dispose()
}
function Check($name, $ok) {
  if ($ok) { Write-Host "PASS  $name" } else { Write-Host "FAIL  $name"; $script:failed++ }
}
function Hits { @(Select-String -Path "$out\server.log" -Pattern "GET /js-ok" -ErrorAction SilentlyContinue).Count }
function Alive { [bool](Get-Process horeyeus-base -ErrorAction SilentlyContinue) }
function StopAll {
  Get-Process horeyeus-base, horeyeus-launcher -ErrorAction SilentlyContinue | Stop-Process -Force
  Start-Sleep 3
}
function Install($setup) {
  $p = Start-Process $setup -ArgumentList "/VERYSILENT", "/SUPPRESSMSGBOXES", "/NORESTART", "/CURRENTUSER", "/RESKINS=classic" -Wait -PassThru
  Check "installer $(Split-Path $setup -Leaf) exit 0 (got $($p.ExitCode))" ($p.ExitCode -eq 0)
}
function LaunchAndCheck($exe, $label, $wait) {
  $before = Hits
  Start-Process "$dir\$exe" -ArgumentList $url
  for ($i = 0; $i -lt 90 -and (Hits) -le $before; $i += 5) { Start-Sleep 5 }
  Start-Sleep $wait
  Check "${label}: page loaded and JavaScript ran" ((Hits) -gt $before)
  Check "${label}: browser still running" (Alive)
  Shot $label
  StopAll
}

try {
  # Fresh install of the new build
  Install $NewSetup
  $ver = & "$dir\horeyeus-launcher.exe" --version
  Check "version is $Version (got $ver)" ($ver -match [regex]::Escape($Version))
  $freshHash = (Get-FileHash "$dir\horeyeus-base.exe").Hash
  LaunchAndCheck "horeyeus-base.exe" "01-page" 10
  LaunchAndCheck "horeyeus-launcher.exe" "02-launcher" 10
  foreach ($page in "home", "settings", "extensions") {
    Start-Process "$dir\horeyeus-base.exe" -ArgumentList "horeyeus://$page/"
    Start-Sleep 20
    Check "built-in ${page}: browser still running" (Alive)
    Shot "03-$page"
    StopAll
  }
  Start-Process "$dir\horeyeus-base.exe" -ArgumentList "https://example.com/"
  Start-Sleep 25
  Check "https site: browser still running" (Alive)
  Shot "03-https"
  StopAll

  # Upgrade: the public release updating itself to this build, the way a user's shortcut starts it
  Start-Process "$dir\unins000.exe" -ArgumentList "/VERYSILENT", "/SUPPRESSMSGBOXES", "/NORESTART" -Wait
  Start-Sleep 5
  Remove-Item -Recurse -Force $data -ErrorAction SilentlyContinue
  curl.exe -fsSL --retry 3 -o "$env:RUNNER_TEMP\old-setup.exe" "https://horeyeus.com/api/download?edition=base&os=windows"
  Install "$env:RUNNER_TEMP\old-setup.exe"
  # Releases before 2.3.0 install to "Programs\HOR EYE US"; the update keeps that folder (same AppId).
  $legacyDir = Join-Path $env:LOCALAPPDATA "Programs\HOR EYE US"
  if (-not (Test-Path "$dir\horeyeus-launcher.exe") -and (Test-Path "$legacyDir\horeyeus-launcher.exe")) { $dir = $legacyDir }
  $old = & "$dir\horeyeus-launcher.exe" --version
  Write-Host "public release installed: $old"
  Copy-Item $NewSetup "$web\Horeyeus-Base-Setup-x64.exe"
  $sha = (Get-FileHash $NewSetup -Algorithm SHA256).Hash.ToLower()
  @{ version = $Version; downloads = @{ windows = @{ version = $Version; file = "Horeyeus-Base-Setup-x64.exe"; sha256 = $sha
        url = "http://127.0.0.1:8765/Horeyeus-Base-Setup-x64.exe" } } } | ConvertTo-Json -Depth 5 | Set-Content "$web\releases.json"
  $p = Start-Process "$dir\horeyeus-launcher.exe" -ArgumentList "--manifest-url", "http://127.0.0.1:8765/releases.json", $url `
    -RedirectStandardOutput "$out\upgrade.log" -RedirectStandardError "$out\upgrade.err" -PassThru
  $ended = $p.WaitForExit(240000)
  Check "upgrade: old launcher finished" $ended
  Start-Sleep 30
  Shot "04-upgrade"
  Get-Content "$out\upgrade.log", "$out\upgrade.err" -ErrorAction SilentlyContinue
  Check "upgrade: browser file replaced by the new build" ((Get-FileHash "$dir\horeyeus-base.exe").Hash -eq $freshHash)
  Check "upgrade: browser is open afterwards" (Alive)
  Check "upgrade: version is $Version" ((& "$dir\horeyeus-launcher.exe" --version) -match [regex]::Escape($Version))
  StopAll
}
finally {
  StopAll
  Stop-Process -Id $server.Id -Force -ErrorAction SilentlyContinue
}
if ($script:failed) { Write-Host "$script:failed check(s) failed"; exit 1 }
Write-Host "all checks passed"
