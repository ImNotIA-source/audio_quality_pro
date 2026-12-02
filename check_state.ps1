# Etat de l'analyse + capture si terminee
param([string]$Out = "C:\Users\laure\.lmstudio\scratchpads\3mb\v2_s3_results.png")

$p = Get-Process audio_quality_pro -ErrorAction SilentlyContinue | Select-Object -First 1
if (-not $p) { Write-Output "NO_PROCESS"; exit 1 }
Write-Output ("pid=" + $p.Id + " exited=" + $p.HasExited)

$code = @'
using System;
using System.Drawing;
using System.Drawing.Imaging;
using System.Runtime.InteropServices;
using System.Text;
public static class UI2 {
  [StructLayout(LayoutKind.Sequential)] public struct RECT { public int L, T, R, B; }
  [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h, out RECT r);
  [DllImport("user32.dll")] public static extern bool PrintWindow(IntPtr h, IntPtr hdc, uint flags);
  [DllImport("user32.dll")] public static extern bool EnumChildWindows(IntPtr parent, EnumProc cb, IntPtr data);
  public delegate bool EnumProc(IntPtr h, IntPtr data);
  [DllImport("user32.dll")] public static extern int GetDlgCtrlID(IntPtr h);
  [DllImport("user32.dll")] public static extern int GetWindowTextW(IntPtr h, StringBuilder s, int n);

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

$h = $p.MainWindowHandle
$lbl = [UI2]::FindChild($h, 1009)
$t = [UI2]::GetText($lbl)
Write-Output ("label=[" + $t + "]")
if ($t -match "termin") {
    Write-Output ([UI2]::Shoot($h, $Out))
}
