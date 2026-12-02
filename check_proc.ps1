# Relance proprement audio_quality_pro (debug) et capture sa fenetre,
# en attendant que la fenetre soit vraiment creee (max 20 s).
$exe = "C:\Users\laure\.lmstudio\apps\bionic\projects\d49037d8-47f4-5808-9028-c707de117f8f\workspace\audio_quality_pro\build_debug\Debug\audio_quality_pro.exe"

# Tuer toutes les instances existantes
Get-Process audio_quality_pro -ErrorAction SilentlyContinue | Stop-Process -Force
Start-Sleep -Seconds 1

$p = Start-Process -FilePath $exe -PassThru
Write-Output ("started pid=" + $p.Id)

$h = [IntPtr]::Zero
$ok = $false
for ($i = 0; $i -lt 40; $i++) {
    Start-Sleep -Milliseconds 500
    if ($p.HasExited) { Write-Output ("EXITED code=" + $p.ExitCode); exit 1 }
    $p.Refresh()
    if ($p.MainWindowHandle -ne [IntPtr]::Zero -and $p.MainWindowTitle) {
        $h = $p.MainWindowHandle
        $ok = $true
        break
    }
}
if (-not $ok) { Write-Output "NO_WINDOW after 20s"; exit 1 }
Write-Output ("window ready: [" + $p.MainWindowTitle + "]")
Start-Sleep -Milliseconds 500

$code = @'
using System;
using System.Drawing;
using System.Runtime.InteropServices;
public static class Win32Shot3 {
  [StructLayout(LayoutKind.Sequential)] public struct RECT { public int L, T, R, B; }
  [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h, out RECT r);
  public static string Capture(IntPtr h, string path) {
    RECT r; if (!GetWindowRect(h, out r)) return "GetWindowRect FAILED";
    int w = r.R - r.L, ht = r.B - r.T;
    if (w <= 10 || ht <= 10) return "BAD RECT " + w + "x" + ht;
    using (Bitmap bmp = new Bitmap(w, ht)) {
      using (Graphics g = Graphics.FromImage(bmp)) g.CopyFromScreen(r.L, r.T, 0, 0, new Size(w, ht));
      bmp.Save(path);
    }
    return "OK rect=" + r.L + "," + r.T + " size=" + w + "x" + ht;
  }
}
'@
Add-Type -ReferencedAssemblies System.Drawing -TypeDefinition $code
Write-Output ([Win32Shot3]::Capture($h, "C:\Users\laure\.lmstudio\scratchpads\3mb\aqp_test3.png"))
