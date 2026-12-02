# Rendu direct de la fenetre via PrintWindow (independant du desktop visible)
param([string]$Out = "C:\Users\laure\.lmstudio\scratchpads\3mb\aqp_pw.png")

$p = Get-Process audio_quality_pro -ErrorAction SilentlyContinue | Select-Object -First 1
if (-not $p -or $p.MainWindowHandle -eq [IntPtr]::Zero) { Write-Output "NO_PROCESS"; exit 1 }
$h = $p.MainWindowHandle

$code = @'
using System;
using System.Drawing;
using System.Drawing.Imaging;
using System.Runtime.InteropServices;
public static class PW {
  [StructLayout(LayoutKind.Sequential)] public struct RECT { public int L, T, R, B; }
  [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h, out RECT r);
  [DllImport("user32.dll")] public static extern bool PrintWindow(IntPtr h, IntPtr hdc, uint flags);
  public static string Shoot(IntPtr h, string path) {
    RECT r; if (!GetWindowRect(h, out r)) return "GetWindowRect FAILED";
    int w = r.R - r.L, ht = r.B - r.T;
    Bitmap bmp = new Bitmap(w, ht);
    using (Graphics g = Graphics.FromImage(bmp)) {
      IntPtr hdc = g.GetHdc();
      bool ok = PrintWindow(h, hdc, 2); // PW_RENDERFULLCONTENT
      g.ReleaseHdc(hdc);
      if (!ok) return "PrintWindow FAILED";
    }
    bmp.Save(path, ImageFormat.Png);
    bmp.Dispose();
    return "OK " + w + "x" + ht;
  }
}
'@
Add-Type -ReferencedAssemblies System.Drawing -TypeDefinition $code
Write-Output ([PW]::Shoot($h, $Out))
