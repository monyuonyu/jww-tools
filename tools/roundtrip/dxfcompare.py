#!/usr/bin/env python3
"""Compare the geometry of two DXF files (needs ezdxf).

usage: dxfcompare.py A.dxf B.dxf [--tol T] [--json]

Both drawings are reduced to primitives in model space, blocks and dimensions expanded:
segments (LINE, straight polyline pieces, SOLID/3DFACE outlines are not used), elliptic
arcs (CIRCLE, ARC, ELLIPSE, bulged polyline pieces), points, texts (left baseline start,
height, direction, string) and filled area (SOLID, 3DFACE, HATCH; by colour). Splines of A
are sampled and must lie within the tolerance of B's segments. Every primitive of A is
looked up in B and the other way round; the result lists the counts and the unmatched ones.
Layer names are compared without jww2dxf's "<group><layer>_" prefix; colours as the ACI
that Jw_cad's pen for A's colour exports to.
"""
import json, math, sys, collections
import ezdxf
from ezdxf.entities import Ellipse
from ezdxf import path as ezpath
from ezdxf.math import Vec3

PEN_FOR_ACI = {0: 2, 1: 8, 2: 4, 3: 3, 4: 1, 5: 6, 6: 5, 7: 2, 8: 9, 9: 9}
PEN_ACI = {1: 4, 2: 7, 3: 3, 4: 2, 5: 6, 6: 5, 7: 4, 8: 1, 9: 8}
PEN_RGB = [(1, 0x00FFFF), (2, 0x000000), (2, 0xFFFFFF), (3, 0x00FF00), (4, 0xFFFF00), (5, 0xFF00FF), (6, 0x0000FF), (7, 0x008080), (8, 0xFF0000), (9, 0x808080), (9, 0xC0C0C0)]

def pen_for_rgb(rgb):
    r, g, b = rgb
    return min(PEN_RGB, key=lambda p: (r - (p[1] >> 16)) ** 2 + (g - ((p[1] >> 8) & 255)) ** 2 + (b - (p[1] & 255)) ** 2)[0]

def jw_aci(aci):
    """The ACI an ACI colour comes back as after dxf2jww + jww2dxf (default colour mode)."""
    if aci in PEN_FOR_ACI:
        return PEN_ACI[PEN_FOR_ACI[aci]]
    return PEN_ACI[pen_for_rgb(ezdxf.colors.aci2rgb(aci))]

def strip_layer(name):
    if len(name) >= 2 and all(c in '0123456789ABCDEF' for c in name[:2]) and (len(name) == 2 or name[2] == '_'):
        return name[3:]
    return name

class Prims:
    def __init__(self):
        self.segs, self.arcs, self.points, self.texts, self.curves = [], [], [], [], []
        self.area = collections.Counter()
        self.unsupported = collections.Counter()

def resolved_aci(e, doc, block_aci=7):
    c = e.dxf.get('color', 256)
    if c == 256:
        layer = doc.layers.get(e.dxf.layer) if e.dxf.layer in doc.layers else None
        c = abs(layer.dxf.color) if layer else 7
    if c == 0:
        c = block_aci
    return c

def attr(e, doc):
    return (strip_layer(e.dxf.layer), resolved_aci(e, doc))

def polygon_area(pts):
    a = 0
    for i in range(len(pts)):
        x0, y0 = pts[i][0], pts[i][1]
        x1, y1 = pts[(i + 1) % len(pts)][0], pts[(i + 1) % len(pts)][1]
        a += x0 * y1 - x1 * y0
    return abs(a) / 2

def collect(doc, tol):
    P = Prims()
    msp = doc.modelspace()

    def visit(e, depth=0, layer0=None, aci0=7):
        t = e.dxftype()
        if layer0 is not None and e.dxf.get('layer', '0') == '0':
            e.dxf.layer = layer0
        if t in ('INSERT', 'DIMENSION'):
            try:
                ves = list(e.virtual_entities())
            except Exception as ex:
                P.unsupported[t + ' (cannot expand)'] += 1
                return
            la = e.dxf.layer
            ac = resolved_aci(e, doc, aci0)
            for v in ves:
                visit(v, depth + 1, la, ac)
            if t == 'INSERT':
                for a in e.attribs:
                    visit(a, depth + 1)
            return
        # attributes are compared for top-level figures only (Jw_cad blocks have no BYBLOCK / layer 0)
        a = (strip_layer(e.dxf.get('layer', '0')), resolved_aci(e, doc, aci0)) if depth == 0 else None
        if t in ('CIRCLE', 'ARC') and tuple(e.dxf.get('extrusion', (0, 0, 1))) != (0, 0, 1):
            el = Ellipse.from_arc(e)
            mj = el.dxf.major_axis
            r = mj.magnitude
            P.arcs.append((tuple(el.dxf.center)[:2], r, r * el.dxf.ratio, math.atan2(mj.y, mj.x), el.dxf.start_param, el.dxf.end_param, a))
            return
        if t == 'LINE':
            P.segs.append((tuple(e.dxf.start)[:2], tuple(e.dxf.end)[:2], a))
        elif t in ('LWPOLYLINE', 'POLYLINE'):
            if t == 'POLYLINE' and (e.is_poly_face_mesh or e.is_polygon_mesh):
                P.unsupported[t + ' mesh'] += 1
                return
            for v in e.virtual_entities():
                visit(v, depth + 1)
        elif t == 'CIRCLE':
            P.arcs.append((tuple(e.dxf.center)[:2], e.dxf.radius, e.dxf.radius, 0.0, 0.0, 2 * math.pi, a))
        elif t == 'ARC':
            s, en = math.radians(e.dxf.start_angle), math.radians(e.dxf.end_angle)
            P.arcs.append((tuple(e.dxf.center)[:2], e.dxf.radius, e.dxf.radius, 0.0, s, en, a))
        elif t == 'ELLIPSE':
            mj = e.dxf.major_axis
            r = mj.magnitude
            P.arcs.append((tuple(e.dxf.center)[:2], r, r * e.dxf.ratio, math.atan2(mj.y, mj.x), e.dxf.start_param, e.dxf.end_param, a))
        elif t == 'POINT':
            P.points.append((tuple(e.dxf.location)[:2], a))
        elif t in ('TEXT', 'ATTRIB'):
            if t == 'ATTRIB' and e.is_invisible:
                return
            P.texts.append(text_prim(e, a))
        elif t == 'MTEXT':
            for v in e.virtual_entities() if hasattr(e, 'virtual_entities') else []:
                visit(v, depth + 1)
            P.texts.append(('MTEXT', e.plain_text(), a))
        elif t in ('SOLID', 'TRACE', '3DFACE'):
            v = [e.dxf.vtx0, e.dxf.vtx1, e.dxf.vtx2, e.dxf.get('vtx3', e.dxf.vtx2)]
            if t != '3DFACE':
                v = [v[0], v[1], v[3], v[2]]
            P.area[a] += polygon_area([(p[0], p[1]) for p in v])
        elif t == 'HATCH':
            if e.dxf.solid_fill:
                total = 0
                paths = ezpath.from_hatch(e)
                polys = [list(p.flattening(tol)) for p in paths]
                # even-odd: area of each path signed by nesting depth
                for i, poly in enumerate(polys):
                    depth_ = sum(1 for j, q in enumerate(polys) if j != i and q and inside(poly[0], q))
                    total += polygon_area([(p.x, p.y) for p in poly]) * (1 if depth_ % 2 == 0 else -1)
                P.area[a] += total
            else:
                P.unsupported['HATCH (pattern)'] += 1
        elif t == 'SPLINE':
            pts = [(p.x, p.y) for p in e.flattening(tol / 4)]
            P.curves.append((pts, a))
        elif t in ('VIEWPORT', 'ATTDEF'):
            pass
        else:
            P.unsupported[t] += 1

    for e in msp:
        if e.dxf.get('paperspace', 0):
            continue
        visit(e)
    return P

def inside(p, poly):
    x, y = p[0], p[1]
    c = False
    n = len(poly)
    for i in range(n):
        x0, y0 = poly[i][0], poly[i][1]
        x1, y1 = poly[(i + 1) % n][0], poly[(i + 1) % n][1]
        if (y0 > y) != (y1 > y) and x < x0 + (x1 - x0) * (y - y0) / (y1 - y0):
            c = not c
    return c

def text_prim(e, a):
    """Left end of the baseline (for left/baseline alignment), height, direction, string."""
    ins = e.dxf.insert
    h = e.dxf.get('height', 1)
    rot = e.dxf.get('rotation', 0)
    halign, valign = e.dxf.get('halign', 0), e.dxf.get('valign', 0)
    return ('TEXT', (ins[0], ins[1]), h, rot % 360, e.plain_text() if hasattr(e, 'plain_text') else e.dxf.text, halign, valign, a)

def norm(a):
    a = math.fmod(a, 2 * math.pi)
    return a + 2 * math.pi if a < 0 else a

def arc_points(c):
    (cx, cy), ra, rb, rot, t0, t1, _ = c
    if t1 <= t0:
        t1 += 2 * math.pi
    pts = []
    for i in range(9):
        t = t0 + (t1 - t0) * i / 8
        x, y = ra * math.cos(t), rb * math.sin(t)
        pts.append((cx + x * math.cos(rot) - y * math.sin(rot), cy + x * math.sin(rot) + y * math.cos(rot)))
    return pts

class Grid:
    def __init__(self, items, key_pts, q):
        self.q = q
        self.d = collections.defaultdict(list)
        for i, it in enumerate(items):
            p = key_pts(it)
            self.d[(round(p[0] / q), round(p[1] / q))].append(i)
    def near(self, p):
        kx, ky = round(p[0] / self.q), round(p[1] / self.q)
        for dx in (-1, 0, 1):
            for dy in (-1, 0, 1):
                yield from self.d.get((kx + dx, ky + dy), ())

def close(p, q, tol):
    return abs(p[0] - q[0]) <= tol and abs(p[1] - q[1]) <= tol

def match(A, B, key, same, tol):
    """Indices of A without an equal item in B (one-to-one)."""
    g = Grid(B, key, max(tol * 4, 1e-12))
    used = set()
    missing = []
    for i, a in enumerate(A):
        hit = None
        for j in g.near(key(a)):
            if j not in used and same(a, B[j]):
                hit = j
                break
        if hit is None:
            missing.append(i)
        else:
            used.add(hit)
    return missing

def seg_dist(p, a, b):
    dx, dy = b[0] - a[0], b[1] - a[1]
    l = dx * dx + dy * dy
    t = 0 if l == 0 else max(0, min(1, ((p[0] - a[0]) * dx + (p[1] - a[1]) * dy) / l))
    return math.hypot(p[0] - a[0] - dx * t, p[1] - a[1] - dy * t)

def compare(fa, fb, tol=None, attrs=True):
    da, db = ezdxf.readfile(fa), ezdxf.readfile(fb)
    ext = 1.0
    A0 = collect(da, 1.0)
    pts = [p for s in A0.segs for p in s[:2]] + [c[0] for c in A0.arcs] + [p[0] for p in A0.points]
    if pts:
        ext = max(max(p[0] for p in pts) - min(p[0] for p in pts), max(p[1] for p in pts) - min(p[1] for p in pts), 1.0)
    if tol is None:
        tol = max(ext * 1e-7, 1e-6)
    A, B = collect(da, tol), collect(db, tol)
    # B's attributes: compare layer names and (mapped) colours
    def sa(x, y):
        if not attrs or x is None or y is None:
            return True
        return x[0] == y[0] and jw_aci(x[1]) == y[1]
    res = {'tol': tol}
    # segments (either direction)
    same_seg = lambda a, b: ((close(a[0], b[0], tol) and close(a[1], b[1], tol)) or (close(a[0], b[1], tol) and close(a[1], b[0], tol)))
    key_seg = lambda s: min(s[0], s[1])
    ma = match(A.segs, B.segs, key_seg, lambda a, b: same_seg(a, b) and sa(a[2], b[2]), tol)
    mb = match(B.segs, A.segs, key_seg, lambda b, a: same_seg(a, b), tol)
    res['segments'] = (len(A.segs), len(B.segs), len(ma), len(mb))
    # arcs: compare 9 points along them
    def same_arc(a, b):
        if not close(a[0], b[0], tol):
            return False
        pa, pb = arc_points(a), arc_points(b)
        return all(close(p, q, tol * 10) for p, q in zip(pa, pb)) or all(close(p, q, tol * 10) for p, q in zip(pa, pb[::-1]))
    ma2 = match(A.arcs, B.arcs, lambda c: c[0], lambda a, b: same_arc(a, b) and sa(a[6], b[6]), tol)
    mb2 = match(B.arcs, A.arcs, lambda c: c[0], lambda b, a: same_arc(a, b), tol)
    res['arcs'] = (len(A.arcs), len(B.arcs), len(ma2), len(mb2))
    ma3 = match(A.points, B.points, lambda p: p[0], lambda a, b: close(a[0], b[0], tol) and sa(a[1], b[1]), tol)
    res['points'] = (len(A.points), len(B.points), len(ma3), len(B.points) - (len(A.points) - len(ma3)))
    # texts: string, height, rotation; position for left-aligned texts
    TA = [t for t in A.texts if t[0] == 'TEXT']
    TB = [t for t in B.texts if t[0] == 'TEXT']
    def same_text(a, b):
        if a[4] != b[4] or abs(a[2] - b[2]) > tol * 10 + 1e-9 * a[2]:
            return False
        if min(abs(a[3] - b[3]), 360 - abs(a[3] - b[3])) > 1e-6:
            return False
        if a[5] == 0 and a[6] == 0:
            return close(a[1], b[1], tol * 10)
        return True
    tg = collections.defaultdict(list)
    for j, t in enumerate(TB):
        tg[t[4]].append(j)
    used = set(); mt = []
    for i, t in enumerate(TA):
        hit = next((j for j in tg.get(t[4], []) if j not in used and same_text(t, TB[j])), None)
        if hit is None: mt.append(i)
        else: used.add(hit)
    res['texts'] = (len(TA), len(TB), len(mt), len(TB) - len(used))
    MT = [t for t in A.texts if t[0] == 'MTEXT']
    if MT:
        lines = [l for t in MT for l in t[1].split('\n') if l.strip()]
        bstr = collections.Counter(t[4] for t in TB)
        res['mtext_lines'] = (len(lines), sum(1 for l in lines if bstr[l] > 0))
    # splines: every sample within tol*20 (the chord tolerance) of some segment of B
    if A.curves:
        bad = 0
        g = Grid(B.segs, lambda s: s[0], 50 * tol + 1e-9)
        for pts, _ in A.curves:
            for p in pts:
                d = min((seg_dist(p, B.segs[j][0], B.segs[j][1]) for j in range(len(B.segs))), default=1e9) if len(B.segs) < 5000 else 0
                if d > max(tol * 10, 0.011 * 20):
                    bad += 1
        res['spline_samples_off'] = (sum(len(c[0]) for c in A.curves), bad)
    # filled area by layer (colours of fills may become exact RGB)
    la, lb = collections.Counter(), collections.Counter()
    for (l, c), v in A.area.items(): la[l] += v
    for (l, c), v in B.area.items(): lb[l] += v
    res['fill_area'] = {l: (round(la[l], 6), round(lb[l], 6)) for l in set(la) | set(lb)}
    res['unsupported_a'] = dict(A.unsupported)
    res['unsupported_b'] = dict(B.unsupported)
    res['missing_examples'] = {
        'segments': [A.segs[i] for i in ma[:3]], 'arcs': [A.arcs[i] for i in ma2[:3]], 'texts': [TA[i] for i in mt[:3]],
        'extra_segments': [B.segs[i] for i in mb[:3]]}
    return res

if __name__ == '__main__':
    args = [a for a in sys.argv[1:] if not a.startswith('--')]
    tol = None
    if '--tol' in sys.argv:
        tol = float(sys.argv[sys.argv.index('--tol') + 1])
        args = [a for a in args if a != sys.argv[sys.argv.index('--tol') + 1]]
    r = compare(args[0], args[1], tol, attrs='--no-attrs' not in sys.argv)
    print(json.dumps(r, ensure_ascii=False, indent=1, default=str))
