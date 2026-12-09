# Changelog

## Unreleased (planned as 0.2.0)

- **Writing .jww / .jws.** The reader keeps everything a drawing holds (every header value, class
  schemas, string encodings, the .jws header), and `jww2dxf --rewrite in.jww out.jww` writes it back.
  All 1,167 drawings of the test corpus (versions 65 to 700, 479 .jww and 688 .jws) are written back
  byte for byte the same.
- New drawings (library: `new_drawing()`) are version 700 files with Jw_cad 10's defaults (A3, 1/1,
  16 × 16 layers, pens, line types and every header value taken from drawings Jw_cad 10 saved;
  `tools/defaults/gen_defaults.py`).
- **`dxf2jww`**: a second executable that converts ASCII DXF (R12, R2000–R2018) to `.jww` (or `.jws`):
  lines, arcs, circles, ellipses, points, polylines (bulges become arcs), splines, `TEXT`/`MTEXT`,
  `SOLID`/`3DFACE`, solid hatches, blocks (`INSERT`, or expanded with `--explode`) and dimensions.
  Layers, colours, line types and line weights are mapped to Jw_cad's; the placement is the inverse
  of `jww2dxf`'s, so `jww2dxf` of the result gives the DXF back.
- `jww2dxf --json-full`: `--json` plus every header value, class schemas and other details needed
  to write a drawing back.
- `tools/oracle/jwwback.ps1`: feed the files jww-tools writes to Jw_cad's own reader (`JWW2DXFConv.dll`).
- Default output (DXF, `--json`) unchanged, byte for byte, on all 1,167 drawings.

## 0.1.2 — 2026-10-20

- `--check` ends with one `check total:` line with the count of every kind (same keys every time), to compare many drawings side by side.
- Default output unchanged.

## 0.1.1 — 2026-10-20

- `--check` / `--warn-overlaps`: report duplicate lines, overlapping collinear lines, duplicate
  circles/ellipses/arcs and (as information) collinear lines touching end to end, per layer and
  across layers; `--strict` exits with 4 when something was found.
- `--json`: `check` and `issues`.
- `--merge-collinear`: write runs of collinear overlapping/touching lines as one line (off by default).
- `--tol MM`: tolerance in DXF millimetres.
- Default output unchanged (byte for byte the same as 0.1.0).

## 0.1.0 — 2026-10-20

First release. See `docs/release-notes/v0.1.0.md`.
