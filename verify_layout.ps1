# Verification complete du layout : captures a 2 tailles + vraie analyse
param(
    [string]$Exe = "C:\Users\laure\.lmstudio\apps\bionic\projects\d49037d8-47f4-5808-9028-c707de117f8f\workspace\audio_quality_pro\build_debug\Debug\audio_quality_pro.exe",
    [string]$OutDir = "C:\Users\laure\.lmstudio\scratchpads\3mb"
)

Get-Process audio_quality_pro -ErrorAction SilentlyContinue | Stop-Process -Force
Start-Sleep -Milliseconds 500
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
public static class UI {
  [StructLayout(LayoutKind.Sequential)] public struct RECT { public int L, T, R, B; }
  [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h, out RECT r);
  [DllImport("user32.dll")] public static extern bool PrintWindow(IntPtr h, IntPtr hdc, uint flags);
  [DllImport("user32.dll")] public static extern bool SetWindowPos(IntPtr h, IntPtr after, int x, int y, int cx, int cy, uint flags);
  [DllImport("user32.dll")] public static extern bool EnumChildWindows(IntPtr parent, EnumProc cb, IntPtr data);
  public delegate bool EnumProc(IntPtr h, IntPtr data);
  [DllImport("user32.dll")] public static extern int GetDlgCtrlID(IntPtr h);
  [DllImport("user32.dll", CharSet = CharSet.Unicode)] public static extern bool SetWindowTextW(IntPtr h, [MarshalAs(UnmanagedType.LPWStr)] string s);
  [DllImport("user32.dll")] public static extern IntPtr SendMessageW(IntPtr h, uint msg, IntPtr w, IntPtr l);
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

# Shot 1 : taille initiale (40 % zone de travail)
Write-Output ("shot1: " + [UI]::Shoot($h, "$OutDir\v2_s1_initial.png"))

# Shot 2 : fenetre agrandie (comme la capture utilisateur)
[void][UI]::SetWindowPos($h, [IntPtr]::Zero, 0, 0, 1456, 810, 0x40)
Start-Sleep -Milliseconds 800
Write-Output ("shot2: " + [UI]::Shoot($h, "$OutDir\v2_s2_large.png"))

# Vraie analyse : chemin + clic Analyser + attente
$edit = [UI]::FindChild($h, 1001)
$btn  = [UI]::FindChild($h, 1003)
$lbl  = [UI]::FindChild($h, 1009)
if ($edit -ne [IntPtr]::Zero -and $btn -ne [IntPtr]::Zero) {
    [void][UI]::SetWindowTextW($edit, "C:\Users\laure\Music\IN\La Vie à 2 - (Laton Raver remix).mp3")
    [void][UI]::SendMessageW($btn, 0x00F5, [IntPtr]::Zero, [IntPtr]::Zero)
    Write-Output "ANALYSIS_STARTED"
    $done = $false
    for ($i = 0; $i -lt 600; $i++) {
        Start-Sleep -Milliseconds 300
        if ($lbl -ne [IntPtr]::Zero -and ([UI]::GetText($lbl) -match "termin")) { $done = $true; break }
        if ($p.HasExited) { Write-Output "APP_EXITED_DURING_ANALYSIS"; exit 1 }
    }
    Write-Output ("analysis_done=" + $done + " label=[" + ([UI]::GetText($lbl)) + "]")
    if ($done) {
        Start-Sleep -Milliseconds 300
        Write-Output ("shot3: " + [UI]::Shoot($h, "$OutDir\v2_s3_results.png"))
    }
} else {
    Write-Output ("CHILD_NOT_FOUND edit=" + $edit + " btn=" + $btn)
}
Write-Output "DONE"
