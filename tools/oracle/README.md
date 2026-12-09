# Checking jww2dxf against Jw_cad

1. `stage.py DIR...` copies every `.jww` under DIR to `stage/<sha256[:16]>.jww` (and `index.json`).
2. On Windows with Jw_cad 10 installed, copy `stage/` to `C:\jwwork\corpus` and run
   `convall.ps1 C:\jwwork\corpus C:\jwwork\ref` with a **32-bit** PowerShell whose executable sits in the
   Jw_cad folder (copy `C:\Windows\SysWOW64\WindowsPowerShell\v1.0\powershell.exe` there: the DLL reads
   `DXF_HDR_TJW.txt` next to the host program). It calls `JWW2DXFConv.dll`'s
   `ExecDxfExport(hwnd, jww, dxf)` — the exporter Jw_cad itself uses for 「DXF形式で保存」.
3. Copy the DXFs back to `ref/`, then `JWW2DXF=build/jww2dxf python3 runall.py` (needs `ezdxf` only for
   `insertcheck.py` and `render.py`). `ATTRS=1` also prints colour/line type/layer pairings.

Never commit the drawings themselves.

## Checking the files jww-tools writes (jwwback.ps1)

`jww2dxf --rewrite` and `dxf2jww` write .jww files; the real test of a written file is whether Jw_cad
reads it. Without the GUI, the same 32-bit PowerShell set-up as above runs Jw_cad's reader through
`JWW2DXFConv.dll`:

1. On Linux, make the files (keep the originals next to them as controls; never commit any of them):
   ```
   mkdir back
   for f in stage/*.jww; do jww2dxf -q --rewrite "$f" "back/rw_$(basename "$f")"; done
   for f in ours/*.dxf; do dxf2jww -q "$f" "back/d2j_$(basename "${f%.dxf}").jww"; done
   cp stage/<a few>.jww back/     # controls: originals Jw_cad saved
   ```
   A new drawing (`new_drawing()` in the library) and `tests/data/*.jww` rewritten are worth adding.
2. Copy `back/` to `C:\jwwork\back`, then in the 32-bit PowerShell in `C:\jwwork\jw10`:
   `.\jwwback.ps1 C:\jwwork\back C:\jwwork\backref` — it prints and logs (`backref\jwwback.tsv`) the
   DLL's return value, the time and the DXF size per file; a file counts as exported when a non-empty
   DXF appears. Read the controls' return value first (what "success" returns was never recorded).
3. Copy `backref/` back and compare:
   - `rw_X.dxf` (Jw_cad's export of our rewrite) must be byte-identical to `ref/X.dxf` (its export of
     the original), apart from anything time-dependent;
   - `d2j_X.dxf` against `jww2dxf back/d2j_X.jww` with `tools/roundtrip/dxfcompare.py` (Jw_cad's own
     DXF export scales text by 0.83 and writes black as ACI 0; see the jww2dxf notes).
4. Opening a few of the files in Jw_cad itself (and saving them again) is the final check: the DLL
   shares Jw_cad's reader but not its screen or its 「上書き保存」.
