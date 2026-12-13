Add-Type -AssemblyName System.Windows.Forms, System.Drawing
Add-Type @"
using System; using System.Runtime.InteropServices;
public static class U {
  [DllImport("user32.dll")] public static extern bool MoveWindow(IntPtr h,int x,int y,int w,int ht,bool r);
  [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr h);
  [DllImport("user32.dll")] public static extern bool SetCursorPos(int x,int y);
  [DllImport("user32.dll")] public static extern void mouse_event(uint f,uint x,uint y,uint d,UIntPtr e);
}
"@
New-Item -ItemType Directory -Force shots | Out-Null
function Shot($n) {
  $b = [Windows.Forms.Screen]::PrimaryScreen.Bounds
  $bmp = New-Object Drawing.Bitmap $b.Width, $b.Height
  $g = [Drawing.Graphics]::FromImage($bmp); $g.CopyFromScreen(0,0,0,0,$bmp.Size)
  $bmp.Save("$PWD/shots/$n.png"); $g.Dispose(); $bmp.Dispose()
}
function Click($x,$y) { [U]::SetCursorPos($x,$y); Start-Sleep -m 200; [U]::mouse_event(2,0,0,0,[UIntPtr]::Zero); [U]::mouse_event(4,0,0,0,[UIntPtr]::Zero); Start-Sleep -m 500 }
function Keys($k) { [Windows.Forms.SendKeys]::SendWait($k); Start-Sleep -m 500 }
function Launch($exe) {
  $p = Start-Process $exe -WorkingDirectory (Split-Path $exe) -PassThru
  Start-Sleep 20; $p.Refresh()
  [U]::MoveWindow($p.MainWindowHandle,0,0,1024,728,$true) | Out-Null
  [U]::SetForegroundWindow($p.MainWindowHandle) | Out-Null
  Start-Sleep 3; return $p
}
function Go($url,$name) { Click 400 49; Keys $url; Keys "{ENTER}"; Start-Sleep 8; Shot $name }
$old = Launch "$PWD/old/horeyeus-base.exe"; Shot "1-old-first-run"; Stop-Process -Id $old.Id -Force; Start-Sleep 5
$new = Launch "$PWD/package/horeyeus-base.exe"; Shot "2-new-first-run"
Click 147 660; Start-Sleep 6; Shot "2b-save-and-start"
Go "horeyeus://home/" "3-home"
Go "horeyeus://settings/" "4-settings"
Click 878 480; Start-Sleep 6; Shot "4b-popups-toggled"
Go "https://example.com" "5-web"
Click 700 500; Keys "{TAB}"; Keys "{ENTER}"; Start-Sleep 8; Shot "6-link-followed"
Click 22 49; Start-Sleep 6; Shot "7-back"
Keys "^l"; Keys "horeyeus://bookmarks/"; Keys "{ENTER}"; Start-Sleep 6; Shot "8-ctrl-l-bookmarks"
Click 400 49; Keys "junk"; Keys "^a"; Keys "horeyeus://history/"; Keys "{ENTER}"; Start-Sleep 6; Shot "8b-ctrl-a-history"
Click 974 49; Start-Sleep 2; Shot "9-menu"; Keys "{ESC}"
[U]::MoveWindow($new.MainWindowHandle,0,0,300,200,$true) | Out-Null; Start-Sleep 3; Shot "10-min-size"
Stop-Process -Id $new.Id -Force
$env:WEBVIEW2_BROWSER_EXECUTABLE_FOLDER = "C:\no-such-webview2"
$bad = Launch "$PWD/package/horeyeus-base.exe"; Shot "11-engine-missing"; Stop-Process -Id $bad.Id -Force
