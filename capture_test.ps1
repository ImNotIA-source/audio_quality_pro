# Capture la fenetre d'audio_quality_pro (debug) dans le scratchpad
param(
    [string]$Exe = "C:\Users\laure\.lmstudio\apps\bionic\projects\d49037d8-47f4-5808-9028-c707de117f8f\workspace\audio_quality_pro\build_debug\Debug\audio_quality_pro.exe",
    [string]$Out = "C:\Users\laure\.lmstudio\scratchpads\3mb\aqp_test.png"
)

$existing = Get-Process audio_quality_pro -ErrorAction SilentlyContinue
if ($existing) {
    Write-Output "ALREADY_RUNNING pid=$($existing.Id)"
    $h = $existing.MainWindowHandle
} else {
    $p = Start-Process -FilePath $Exe -PassThru
    Start-Sleep -Seconds 3
    if ($p.HasExited) { Write-Output "EXITED code=$($p.ExitCode)"; exit 1 }
    $h = $p.MainWindowHandle
    Write-Output "RUNNING pid=$($p.Id)"
}

$code = @'
using System;
using System.Drawing;
using System.Runtime.InteropServices;
public static class Win32Shot {
  [StructLayout(LayoutKind.Sequential)] public struct RECT { public int L, T, R, B; }
  [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h, out RECT r);
  public static void Capture(IntPtr h, string path) {
    RECT r; GetWindowRect(h, out r);
    int w = r.R - r.L, ht = r.B - r.T;
    using (Bitmap bmp = new Bitmap(w, ht)) {
      using (Graphics g = Graphics.FromImage(bmp)) g.CopyFromScreen(r.L, r.T, 0, 0, new Size(w, ht));
      bmp.Save(path);
    }
  }
}
'@
Add-Type -ReferencedAssemblies System.Drawing -TypeDefinition $code
[Win32Shot]::Capture($h, $Out)
Write-Output "CAPTURED $Out"
