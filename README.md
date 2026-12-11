**English** | [日本語](README.ja.md) | [简体中文](README.zh-CN.md)

# jww-tools

`jww2dxf` converts [Jw_cad](https://www.jwcad.net/) drawings (`.jww`, and registered
symbols `.jws`) to DXF, so that free CAD programs such as FreeCAD, LibreCAD or QCAD can
open them. Jw_cad is a popular Japanese freeware 2D CAD; many drawings exchanged by
Japanese companies are `.jww` files that other programs cannot read.
`dxf2jww` goes the other way: DXF to `.jww`.

It is a small C++17 program without dependencies (one static executable for Windows and
Linux). The reader is written from the format description that Jw_cad's author publishes
(`Jw_cadのデータ形式`) and the MFC `CArchive` serialization rules, and was checked figure
by figure against Jw_cad's own DXF export.

It is bundled with [freecad-ja-unified](https://github.com/monyuonyu/freecad-ja-unified),
which opens `.jww` files directly.

## Download

**Latest version: [Releases, Latest](https://github.com/monyuonyu/jww-tools/releases/latest)** (earlier versions on [Releases](https://github.com/monyuonyu/jww-tools/releases)). Windows and Linux executables are there
page (one file each; the Windows build is not signed, SmartScreen may warn).

## Usage

```
jww2dxf drawing.jww                 # writes drawing.dxf (DXF R2000, Shift_JIS text)
jww2dxf drawing.jww out.dxf --utf8  # DXF R2007 with UTF-8 text
jww2dxf --json drawing.jww          # dump everything that was read, as JSON
jww2dxf --rewrite drawing.jww copy.jww   # read and write back (byte for byte the same)
dxf2jww drawing.dxf                 # writes drawing.jww (see "DXF to Jw_cad" below)
```

| Option | |
|---|---|
| `--r12` / `--r2000` / `--utf8` | DXF R12 (AC1009) / R2000 (AC1015, default) / R2007 (AC1021, UTF-8) |
| `--explode` | expand blocks instead of writing `INSERT`s |
| `--explode-dims` | dimension figures as their line and text (as Jw_cad's own export) instead of `DIMENSION` |
| `--hatch` | write solids (ソリッド) as `HATCH` instead of `SOLID` pieces |
| `--group-scale` | scale each layer group by its own scale (default: like Jw_cad, all groups at the scale of the current group) |
| `--center` | keep Jw_cad's origin (centre of the sheet); default: like Jw_cad, the lower-left corner of the sheet is (0,0) |
| `--paper` | paper millimetres (no scale) |
| `--text-factor F` | DXF text height = Jw_cad character height × F (default 1; Jw_cad's own export uses 0.83) |
| `--no-temp` | do not write temporary points (仮点) |
| `--no-images` | do not write `IMAGE` entities |
| `--check` (or `--warn-overlaps`) | report duplicate and overlapping figures on stderr (see below) |
| `--strict` | with `--check`: exit status 4 if duplicates or overlaps were found |
| `--tol MM` | tolerance for `--check` and `--merge-collinear`, in DXF millimetres (default: 1e-6 of the drawing's extent, at least 0.0001) |
| `--merge-collinear` | write collinear lines that overlap or touch as one line (see below) |
| `--json-full` | `--json` plus every header value, class schemas and the other details kept for writing back |
| `--rewrite IN OUT` | write the drawing back as `.jww`/`.jws` (no DXF); every drawing we have is written back byte for byte the same |
| `-q` | no warnings |

Exit status: 0 = converted, 1 = cannot read, 3 = the figure list could not be read to the end (the DXF has what was read),
4 = `--strict` and duplicates or overlaps were found (the DXF is written all the same).

### Duplicate and overlapping lines

Outlines in Jw_cad drawings are often split into pieces or drawn twice, which gets in the way when the
converted drawing is edited. `--check` lists them on stderr; the DXF is not changed:

```
$ jww2dxf --check plan.jww
jww2dxf: plan.jww: check: 10948 lines, 23 circles/arcs; tolerance 0.0142547 mm (coordinates as in the DXF)
jww2dxf: plan.jww: duplicate lines: 83 groups (47 on one layer, 36 across layers)
    #13 #34 [01_平面図_柱・壁][06_平面図_ハッチ] (2330, 2009.848481)-(2430, 2009.848481)
    ...
jww2dxf: plan.jww: overlapping collinear lines: 250 pairs (36 on one layer, 214 across layers)
    #35 #67 [06_平面図_ハッチ][01_平面図_柱・壁] overlap (3240, 2009.848481)-(4250, 2009.848481)
    ...
jww2dxf: plan.jww: collinear lines touching end to end (info: could be one line): 176 pairs (64 on one layer, 112 across layers)
jww2dxf: 平面図.jww: check total: duplicate-lines 83, overlapping-lines 250, duplicate-circles 0, duplicate-arcs 0, touching-lines 176
```

- **duplicate lines**: the same end points (within the tolerance), in either direction
- **overlapping collinear lines**: on one line and sharing a stretch longer than the tolerance (also one inside the other)
- **duplicate circles/ellipses** and **duplicate arcs**: same centre, radius, shape and (for arcs) the same end points
- **check total**: the last line gives the count of every kind, always with the same keys (`grep "check total"` to compare many drawings side by side)
- **touching** (information only): on one line and meeting end to end, so they could be one line.
  Consecutive pieces of a Jw_cad curve (曲線) are not reported.

Each kind is counted on one layer and across layers, and the first 10 are shown with their figure numbers
(`#n`, the index in `--json`'s `entities`), DXF layer names and DXF coordinates. `--json` always has a
`check` object (tolerance, extent) and an `issues` array with all of them
(`type`, `severity`, `same_layer`, `entities`, `layers`, `lines` / `overlap` / `at` or `center` / `r`).
Only top-level lines and circles/arcs are examined (not the insides of blocks or dimensions).
The tolerance is absolute, in the DXF's millimetres; the default is one millionth of the drawing's size, at least 0.0001 mm.

`--merge-collinear` writes each run of collinear lines that overlap or touch as one line, when they are on the
same layer with the same line type, colour and width (and not pieces of a curve). The merged line takes the place
of the first of them, with the outermost end points; the others are left out. A run that bends by more than the
tolerance is left as drawn. It is off by default: without it the DXF is the same, byte for byte, as with 0.1.0.

## DXF to Jw_cad (dxf2jww)

```
dxf2jww plan.dxf                    # writes plan.jww: A3, the smallest usual scale that fits
dxf2jww plan.dxf -o plan.jww --scale 1/50 --paper A2
dxf2jww part.dxf part.jws --scale 1 # a symbol (図形登録) file
```

ASCII DXF R12 and R2000–R2018 (AC1009–AC1032; binary DXF is not read). Text is UTF-8 from R2007
(AC1021) on, otherwise in `$DWGCODEPAGE` (Shift_JIS, or Windows-1252); `\U+XXXX` escapes are
decoded. The result is a version 700 drawing (Jw_cad 10) with Jw_cad 10's defaults; Jw_cad 10's
own setting texts (`Printer_Orientation = 0`, … at (0, −1000)) are appended, as Jw_cad does.

| Option | |
|---|---|
| `-o FILE` | output (default: the input with `.jww`; a `.jws` name writes a symbol) |
| `--scale N` (or `1/N`) | layer group scale 1/N (default: the smallest usual scale — 1, 2, 2.5, 5, 10, 20, 25, 30, 40, 50, 60, 100, … — that puts the drawing on the sheet) |
| `--paper SIZE` | A0–A4, 2A–5A (default A3) |
| `--center` | the DXF origin is the centre of the sheet (inverse of `jww2dxf --center`); default: the lower-left corner (inverse of `jww2dxf`) |
| `--fit` | move the drawing to the centre of the sheet |
| `--explode` | expand blocks instead of making Jw_cad blocks |
| `--explode-dims` | linear dimensions as lines and text instead of Jw_cad dimension figures |
| `--text-factor F` | Jw_cad character height = DXF text height ÷ F (default 1; 0.83 undoes Jw_cad's own DXF export) |
| `--spline-tol MM` | splines and curved hatch edges: largest chord error on paper (default 0.01 mm) |
| `--sxf-colors` | colours other than ACI 1–9 become SXF colours (exact RGB) instead of the nearest pen 1–9 |
| `--layers MODE` | `auto` (default), `order` (DXF layers in order of first use), `jw` (`jww2dxf`'s `0A_…` names back to their group and layer) |
| `--encoding E` | `utf8`, `cp932` or `cp1252` instead of what the DXF says |
| `--unit MM` | millimetres per drawing unit (default from `$INSUNITS`, else 1) |
| `--no-settings` | do not append the setting texts |
| `-q` | no summary on stderr |

| DXF | Jw_cad |
|---|---|
| `LINE`, `LEADER` | lines |
| `CIRCLE`, `ARC`, `ELLIPSE` (circles in a tilted plane become ellipses) | circle / arc (tilted and flattened ones too) |
| `POINT` | point |
| `LWPOLYLINE`, `POLYLINE` | lines; bulges become arcs (widths are not kept) |
| `SPLINE` (control or fit points) | lines within `--spline-tol` |
| `TEXT`, `MTEXT` (one Jw_cad text per line; formatting codes removed), visible `ATTRIB`s | text at the place the alignment gives: height, width factor, angle, italic; `%%c` `%%d` `%%p` become φ ° ± |
| `SOLID`, `TRACE`, `3DFACE`, `HATCH` with a solid fill (holes, arcs and ellipse edges) | solids (circles and rings as Jw_cad's circle solids); RGB as true colour |
| `INSERT` (nested, scaled, rotated, mirrored, arrays) | blocks; shear or `--explode`: expanded figures |
| `DIMENSION` | linear (rotated, aligned): a dimension figure (寸法図形: its line and text), the block's extension lines and arrows as figures; others: the figures of its block |
| layers | the 16 × 16 layers in order of first use (group 0 layer 0, 1, …, then group 1, …), named after the DXF layer; off/frozen layers hidden; `jww2dxf`'s `0A_…` names go back to their group and layer; more than 256 layers: the rest share group F layer F (said on stderr) |
| colours (ACI, by layer, by block) | pens: ACI 1 red→8, 2 yellow→4, 3 green→3, 4 cyan→1, 5 blue→6, 6 magenta→5, 7 / 0→2, 8 / 9 grey→9, the rest the nearest pen colour (or SXF colours) |
| line types | Jw_cad's line types by name (`jww2dxf`'s names), else by dash pattern (dotted, dashed, chain, double chain) |
| line weights | per-figure widths in 1/100 mm (Jw_cad's 「線幅を1/100mm単位とする」) |

`IMAGE` becomes Jw_cad's image link (`^@BM` text) to the same file. Skipped and counted in the
summary: everything else (`XLINE`, `RAY`, `MLINE`, `WIPEOUT`, `TOLERANCE`, 3D solids, …),
hatches with a pattern (their boundary is not drawn), invisible attributes and paper space.

## What is converted

| Jw_cad | DXF |
|---|---|
| line (線) | `LINE` |
| circle / arc (円・円弧), including tilted and flattened ones | `CIRCLE`, `ARC`, `ELLIPSE` |
| point (点), temporary point (仮点) | `POINT` |
| text (文字): font, size, angle, italic, vertical text style, `^` | `TEXT` (Shift_JIS or UTF-8; characters missing in CP932 as `\U+XXXX`) |
| text padded with `・` (均等割付) | `TEXT` with "Fit" alignment, as Jw_cad does |
| dimension (寸法図形) | `DIMENSION` (rotated) drawn by an anonymous `*D` block of its line and text; the text is the measurement |
| solid (ソリッド): quadrilaterals, arc/sector/segment/ring solids, any colour | `SOLID` pieces, or `HATCH` with `--hatch`; RGB colours as true colour |
| block (ブロック), nested, scaled, rotated, mirrored | `BLOCK` + `INSERT` (mirrored blocks with text are expanded, because Jw_cad keeps text readable) |
| image (`^@BM…`), linked or embedded (Ver.7) | `IMAGE`; embedded images are extracted to `<output>_images/` |
| layer groups × layers (16 × 16), their names and hidden state | layers named `<group><layer>_<group name>_<layer name>`, e.g. `0A_1F_通り芯` |
| line types 1–9, random and double-length line types | `LTYPE`s with Jw_cad's patterns |
| pen colours 1–9 and SXF colours, line widths | ACI colours (1 cyan→4, 2 black→7, 3 green→3, 4 yellow→2, 5 magenta→6, 6 blue→5, 7→4, 8 red→1, 9 grey→9, as Jw_cad writes it), true colours, line weights |

File versions: all data versions found in the wild — 220, 230, 300, 351, 420, 600 and 700
(Jw_cad for Windows 2.x up to the current 10.x, which still writes 700), with ANSI (Shift_JIS)
or Unicode strings. Older layouts that are not described (e.g. version 65) are read on a
best-effort basis. DOS Jw_cad `.jwc` files are not supported.

## How it was checked

Jw_cad 10.03.7 exports DXF through `JWW2DXFConv.dll`. That DLL was driven directly
(`ExecDxfExport(hwnd, jww, dxf)`) on Windows to produce reference DXFs, and every figure of our
output was matched against them (type, layer group/layer, coordinates within 1e-6 of the drawing
size, text strings and angles, filled areas) with the scripts in `tools/oracle/`.

307 drawings — public sample drawings, old Jw_cad distributions and the ezjww test drawings,
versions 220 (13), 230 (14), 300 (1), 351 (23), 420 (25), 600 (19) and 700 (212):

| | Jw_cad | jww2dxf | matched |
|---|---:|---:|---:|
| LINE | 152,625 | 152,625 | 100 % |
| ARC / CIRCLE / ELLIPSE | 10,001 | 10,001 | 100 % |
| POINT | 2,313 | 2,313 | 100 % |
| TEXT | 22,116 | 22,116 | 100 % |
| solid (area) | 1,085 | 1,085 | 100 % |
| image | 16 | 16 | 100 % |

Block-preserving output was also checked by expanding its `INSERT`s with ezdxf (20 drawings
with blocks, all equal), and every output passes `ezdxf`'s audit in all DXF versions. The
Windows and Linux executables write identical files.

Deliberate differences from Jw_cad's export: colours use the usual ACI numbers (Jw_cad writes
0 for black), text height is the Jw_cad character height (Jw_cad multiplies by 0.83, use
`--text-factor 0.83` to get the same), text width is kept as a width factor, layer names also
contain the layer group name, and images become `IMAGE` entities instead of `^@BM` text.

### Writing .jww and dxf2jww

- **Writing back.** 1,167 drawings (479 `.jww`, 688 `.jws`; versions 65, 220, 230, 300, 351, 420,
  600, 700) read and written with `--rewrite`: all 1,167 byte for byte the same (`tests/rewrite.cmake`
  does the same for `tests/data`).
- **New drawings** use defaults taken from 80 drawings Jw_cad 10.02 saved (the most common value of
  every header field; `tools/defaults/gen_defaults.py`). A new drawing with the setting texts,
  compared with an empty drawing Jw_cad 10 saved: only the layer names ("0", "Defpoints"), the editing time and the
  unit and pitch of one SXF line type differ.
- **dxf2jww, synthetic DXFs** (`tools/roundtrip/synth.py`: every entity type, blocks nested, scaled,
  rotated and mirrored, BYBLOCK/BYLAYER, Japanese text, R12/R2000/R2018) converted and read back with
  `jww2dxf`, then compared with the input by `tools/roundtrip/dxfcompare.py` (ezdxf): every line,
  arc, point and text found at its place with its layer and colour; spline samples within the
  tolerance; filled areas equal (within 0.03 % where arcs become polygons). `%%c` is written as φ
  (ezdxf shows Ø).
- **dxf2jww, the corpus** (`tools/roundtrip/corpus.py`): each of the 1,167 drawings → `jww2dxf` →
  `dxf2jww` (same scale and paper) → compared with the original figure by figure. Of 272,817
  figures, 99.82 % come back at the same place (1e-4 mm on paper) with the same kind, and 95.6 %
  (with `--sxf-colors`; 94.7 % without) also with the same layer group, layer, pen and line type.
  What does not come back is what `jww2dxf`'s DXF does not carry: the base point of texts (10,695
  texts), pen 7 (ACI 4 is also pen 1; 568), SXF line types (89), the extra parts of dimensions,
  `・`-padded texts (written as "Fit" text), mirrored blocks with text (expanded) and arc solids
  (become quadrilaterals). No drawing failed.

## Building

```
cmake -S . -B build && cmake --build build && (cd build && ctest)
```

Options: `-DJWW_STATIC=ON` links both programs statically. Windows builds use MinGW-w64 (see
`.github/workflows/build.yml`).

## License

MIT (see `LICENSE`). The test drawings in `tests/data` come from
[ezjww](https://github.com/monozukuri-ai/ezjww) (MIT). No Jw_cad code is used; Jw_cad is
© Jiro Shimizu & Yoshifumi Tanaka.
