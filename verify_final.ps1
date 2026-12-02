# Final verification: layout + badges with real values (ASCII only!)
param([string]$OutDir = "C:\Users\laure\.lmstudio\scratchpads\3mb")

Get-Process audio_quality_pro -ErrorAction SilentlyContinue | Stop-Process -Force
Start-Sleep -Milliseconds 500

$exe = "C:\Users\laure\.lmstudio\apps\bionic\projects\d49037d8-47f4-5808-9028-c707de117f8f\workspace\audio_quality_pro\build_debug\Debug\audio_quality_pro.exe"
$p = Start-Process -FilePath $exe -PassThru
Write-Output ("started pid=" + $p.Id)

$ok = $false
for ($i = 0; $i -lt 50; $i++) {
    Start-Sleep -Milliseconds 500
    if ($p.HasExited) { Write-Output ("EXITED code=" + $p.ExitCode); exit 1 }
    $p.Refresh()
    if ($p.MainWindowHandle -ne [IntPtr]::Zero) { $ok = $true; break }
}
if (-not $ok) { Write-Output "NO_WINDOW"; exit 1 }
$h = $p.MainWindowHandle
Start-Sleep -Milliseconds 800

$code = @'
using System;
using System.Drawing;
using System.Drawing.Imaging;
using System.Runtime.InteropServices;
using System.Text;
public static class UI3 {
  [StructLayout(LayoutKind.Sequential)] public struct RECT { public int L, T, R, B; }
  [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h, out RECT r);
  [DllImport("user32.dll")] public static extern bool PrintWindow(IntPtr h, IntPtr hdc, uint flags);
  [DllImport("user32.dll")] public static extern bool SetWindowPos(IntPtr h, IntPtr after, int x, int y, int cx, int cy, uint flags);
  [DllImport("user32.dll")] public static extern bool EnumChildWindows(IntPtr parent, EnumProc cb, IntPtr data);
  public delegate bool EnumProc(IntPtr h, IntPtr data);
  [DllImport("user32.dll")] public static extern int GetDlgCtrlID(IntPtr h);
  [DllImport("user32.dll", CharSet = CharSet.Unicode)] public static extern bool SetWindowTextW(IntPtr h, [MarshalAs(UnmanagedType.LPWStr)] string s);
  [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr h);
  [DllImport("user32.dll")] public static extern bool SetCursorPos(int x, int y);
  [DllImport("user32.dll")] public static extern void mouse_event(uint flags, uint dx, uint dy, uint data, uint extra);
  [DllImport("user32.dll")] public static extern IntPtr SetFocus(IntPtr h);
  [DllImport("user32.dll", CharSet = CharSet.Unicode)] public static extern int GetWindowTextW(IntPtr h, StringBuilder s, int n);

  public static string Shoot(IntPtr h, string path) {
    RECT r; if (!GetWindowRect(h, out r)) return "GetWindowRect FAILED";
    int w = r.R - r.L, ht = r.B - r.T;
    Bitmap bmp = new Bitmap(w, ht);
    using (Graphics g = Graphics.FromImage(bmp)) {
      IntPtr hdc = g.GetHdc();
      bool ok = PrintWindow(h, hdc, 2);
      g.ReleaseHdc(hdc);
      if (!ok) return "PrintWindow FAILED";
    }
    bmp.Save(path, ImageFormat.Png);
    bmp.Dispose();
    return "OK " + w + "x" + ht;
  }

  public static IntPtr FindChild(IntPtr parent, int id) {
    IntPtr found = IntPtr.Zero;
    EnumChildWindows(parent, (h, d) => {
      if (GetDlgCtrlID(h) == id) { found = h; return false; }
      return true;
    }, IntPtr.Zero);
    return found;
  }

  public static string GetText(IntPtr h) {
    StringBuilder sb = new StringBuilder(1024);
    GetWindowTextW(h, sb, 1024);
    return sb.ToString();
  }
}
'@
Add-Type -ReferencedAssemblies System.Drawing -TypeDefinition $code

# Resize to user window size
[void][UI3]::SetWindowPos($h, [IntPtr]::Zero, 0, 0, 1456, 810, 0x40)
Start-Sleep -Milliseconds 600

$edit = [UI3]::FindChild($h, 1001)
$btn  = [UI3]::FindChild($h, 1003)
$lbl  = [UI3]::FindChild($h, 1009)
Write-Output ("edit=" + $edit + " btn=" + $btn + " lbl=" + $lbl)

$path = "C:\Users\laure\Music\IN\01 Summertime.mp3"
$ret = [UI3]::SetWindowTextW($edit, $path)
Start-Sleep -Milliseconds 300
$back = [UI3]::GetText($edit)
Write-Output ("settext_ret=" + $ret + " readback=[" + $back + "]")

if ($back -match "Summertime") {
    # Real simulated mouse click on the Analyser button (user-like input)
    [void][UI3]::SetForegroundWindow($h)
    Start-Sleep -Milliseconds 400
    $r = New-Object UI3+RECT
    [void][UI3]::GetWindowRect($btn, [ref]$r)
    $cx = [int](($r.L + $r.R) / 2)
    $cy = [int](($r.T + $r.B) / 2)
    Write-Output ("click_at=" + $cx + "," + $cy)
    [void][UI3]::SetCursorPos($cx, $cy)
    Start-Sleep -Milliseconds 200
    [void][UI3]::mouse_event(0x0002, 0, 0, 0, 0)
    Start-Sleep -Milliseconds 80
    [void][UI3]::mouse_event(0x0004, 0, 0, 0, 0)
    Write-Output "CLICK_DONE"
    $done = $false
    for ($i = 0; $i -lt 600; $i++) {
        Start-Sleep -Milliseconds 400
        if ($p.HasExited) { Write-Output "APP_EXITED"; exit 1 }
        if ([UI3]::GetText($lbl) -match "termin") { $done = $true; break }
    }
    Write-Output ("done=" + $done + " label=[" + ([UI3]::GetText($lbl)) + "]")
    if ($done) {
        Start-Sleep -Milliseconds 500
        Write-Output ("FINAL: " + [UI3]::Shoot($h, "$OutDir\FINAL_badges.png"))
    }
} else {
    Write-Output "PATH_NOT_SET, state capture:"
    Write-Output ("STATE: " + [UI3]::Shoot($h, "$OutDir\STATE_badges.png"))
}

# Cleanup: close test instance
Stop-Process -Name audio_quality_pro -Force -ErrorAction SilentlyContinue
Write-Output "CLEANED"
