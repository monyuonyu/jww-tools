# Feed drawings WRITTEN BY jww-tools (jww2dxf --rewrite, dxf2jww) to Jw_cad's own exporter.
# If JWW2DXFConv.dll reads our .jww and exports it, Jw_cad's reader accepts the file; the DXF it
# writes is compared on Linux with jww2dxf's output for the same file (see README.md).
#
# usage (32-bit PowerShell copied into C:\jwwork\jw10, see README.md):
#   jwwback.ps1 C:\jwwork\back C:\jwwork\backref
# Writes backref\<name>.dxf for every .jww under the source folder and a TSV line per file:
#   ret <TAB> milliseconds <TAB> dxf bytes <TAB> relative path
# A file counts as exported when a non-empty DXF appears. The DLL's return value is logged as is:
# its meaning was not recorded in earlier runs, so put a few original Jw_cad drawings in the source
# folder as controls and read their ret first.
param([string]$srcdir, [string]$dstdir)
$sig = @'
using System; using System.Runtime.InteropServices;
public static class J {
  [DllImport("kernel32.dll", CharSet=CharSet.Unicode)] public static extern bool SetDllDirectory(string p);
  [DllImport("C:\\jwwork\\jw10\\JWW2DXFConv.dll", CallingConvention=CallingConvention.Cdecl, CharSet=CharSet.Unicode)]
  public static extern int ExecDxfExport(IntPtr hwnd, string src, string dst);
}
'@
if ([IntPtr]::Size -ne 4) { Write-Error "run a 32-bit PowerShell (JWW2DXFConv.dll is 32-bit)"; exit 2 }
Add-Type -TypeDefinition $sig
Set-Location C:\jwwork\jw10
[J]::SetDllDirectory("C:\jwwork\jw10") | Out-Null
$srcdir = (Resolve-Path $srcdir).Path
New-Item -ItemType Directory -Force $dstdir | Out-Null
$log = Join-Path $dstdir "jwwback.tsv"
"ret`tms`tbytes`tfile" | Out-File -Encoding utf8 $log
$ok = 0; $bad = 0
Get-ChildItem $srcdir -Recurse -Include *.jww | % {
  $rel = $_.FullName.Substring($srcdir.Length).TrimStart('\')
  $out = Join-Path $dstdir ($rel -replace '\.jww$', '.dxf')
  New-Item -ItemType Directory -Force (Split-Path $out) | Out-Null
  if (Test-Path $out) { Remove-Item $out }
  $sw = [Diagnostics.Stopwatch]::StartNew()
  try { $r = [J]::ExecDxfExport([IntPtr]::Zero, $_.FullName, $out) } catch { $r = "exception: $($_.Exception.Message)" }
  $n = 0; if (Test-Path $out) { $n = (Get-Item $out).Length }
  if ($n -gt 0) { $ok++ } else { $bad++ }
  $line = "{0}`t{1}`t{2}`t{3}" -f $r, $sw.ElapsedMilliseconds, $n, $rel
  $line
  $line | Out-File -Append -Encoding utf8 $log
}
"exported $ok, failed $bad"
