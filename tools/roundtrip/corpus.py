#!/usr/bin/env python3
"""dxf2jww against a corpus: x.jww -> jww2dxf -> dxf2jww -> y.jww; x and y compared figure by figure.

usage: corpus.py BIN_DIR LIST OUT.json [WORKDIR]
  BIN_DIR  folder with jww2dxf and dxf2jww; LIST  one drawing path per line (.jww / .jws)
  D2J_ARGS environment variable: more dxf2jww options (e.g. --sxf-colors)

Figures are keyed by kind and position (1e-4 paper mm; dimensions expanded to their parts,
temporary points and Jw_cad's setting texts left out) and then compared by attributes
(layer group, layer, pen colour, line type). Prints the totals and the attribute differences."""
import collections, json, os, subprocess, sys, tempfile

bindir, lst, outp = sys.argv[1:4]
work = sys.argv[4] if len(sys.argv) > 4 else tempfile.mkdtemp(prefix='dxf2jww-')
os.makedirs(work, exist_ok=True)
J2D, D2J = os.path.join(bindir, 'jww2dxf'), os.path.join(bindir, 'dxf2jww')
PAPER = {0: 'A0', 1: 'A1', 2: 'A2', 3: 'A3', 4: 'A4', 8: '2A', 9: '3A', 10: '4A', 11: '5A'}
R = 1e-4  # paper mm
SETTINGS = {'Printer_Orientation', 'Printer_PaperSize', 'Printer_D2dBMP', 'Printer_BmpZENTAI', 'View_Direct2d', 'Draw_BmpTOUKA'}


def q(v):
    return round(v / R)


def prims(d, with_temp=True):
    """top-level primitives (dims expanded), as {key: attrs-list}"""
    out = collections.defaultdict(list)

    def add(e):
        t = e['type']
        att = (e['glayer'], e['layer'], e['pen_color'], e['pen_style'])
        if t == 'dim':
            for s in e.get('parts', e.get('sub', [])):
                add(s)
            return
        if t == 'line':
            a, b = (q(e['p1'][0]), q(e['p1'][1])), (q(e['p2'][0]), q(e['p2'][1]))
            k = ('line',) + tuple(sorted([a, b]))
        elif t == 'arc':
            k = ('arc', q(e['center'][0]), q(e['center'][1]), q(e['r']))
        elif t == 'point':
            if e.get('temporary') and not with_temp:
                return
            k = ('point', q(e['p'][0]), q(e['p'][1]), bool(e.get('temporary')))
        elif t == 'text':
            if e['string'].split(' = ')[0] in SETTINGS:
                return
            k = ('text', q(e['start'][0]), q(e['start'][1]), e['string'])
        elif t == 'solid':
            k = ('solid',)  # compared by count only (arc solids become quads)
        elif t == 'block':
            k = ('block', q(e['base'][0]), q(e['base'][1]))
        else:
            k = (t,)
        out[k].append(att)

    for e in d['entities']:
        add(e)
    return out


def kinds(d):
    c = collections.Counter()
    for e in d['entities']:
        c[e['type']] += 1
    return c


def run(cmd):
    r = subprocess.run(cmd, capture_output=True, timeout=300)
    return r.returncode, r.stderr.decode('utf-8', 'replace')


tot = collections.Counter()
attr_diff = collections.Counter()
files = []
for path in [os.fsdecode(l) for l in open(lst, 'rb').read().splitlines() if l.strip()]:
    name = os.path.basename(path)
    ext = name[-4:].lower()
    name = '%05d%s' % (len(files), ext)
    xj, xd = os.path.join(work, name + '.json'), os.path.join(work, name + '.dxf')
    yo = os.path.join(work, 'back_' + name)
    yj = yo + '.json'
    rec = {'file': path.encode('utf-8', 'surrogateescape').decode('utf-8', 'replace')}
    rc, err = run([J2D, '-q', '--json', path, xj])
    if rc != 0:
        rec['skip'] = 'json %d' % rc
        files.append(rec); tot['skip'] += 1; continue
    x = json.load(open(xj))
    rc, err = run([J2D, '-q', path, xd])
    if rc not in (0, 2):
        rec['skip'] = 'dxf %d' % rc
        files.append(rec); tot['skip'] += 1; continue
    g = x['groups'][x['write_glayer']] if isinstance(x['groups'], list) else None
    scale = g['scale'] if g else 1
    cmd = [D2J, '-q', '--no-settings'] + os.environ.get('D2J_ARGS', '').split() + ['--scale', repr(scale), xd, yo]
    if ext == '.jww':
        cmd[1:1] = ['--paper', PAPER.get(x['paper'], 'A3')] if x['paper'] in PAPER else []
    rc, err = run(cmd)
    if rc != 0:
        rec['fail'] = 'dxf2jww %d %s' % (rc, err[:200])
        files.append(rec); tot['fail'] += 1; continue
    rc, err = run([J2D, '-q', '--json', yo, yj])
    if rc != 0:
        rec['fail'] = 'readback %d' % rc
        files.append(rec); tot['fail'] += 1; continue
    y = json.load(open(yj))
    if y.get('warnings'):
        rec['warnings'] = y['warnings'][:3]
        tot['warn_files'] += 1
    rec['kinds'] = [dict(kinds(x)), dict(kinds(y))]
    rec['blocks'] = [len(x['blocks']), len(y['blocks'])]
    px, py = prims(x, False), prims(y)
    n = m = am = 0
    miss = collections.Counter()
    for k, atts in px.items():
        n += len(atts)
        ya = list(py.get(k, []))
        for a in atts:
            if a in ya:
                ya.remove(a); m += 1
            elif ya:
                d = []
                b = ya.pop(0)
                for i, nm in enumerate(('glayer', 'layer', 'pen', 'style')):
                    if a[i] != b[i]:
                        d.append('%s %s->%s' % (nm, a[i], b[i]) if nm in ('pen', 'style') else nm)
                attr_diff[k[0] + ' ' + '/'.join(d)] += 1
                am += 1
            else:
                miss[k[0]] += 1
    extra = collections.Counter()
    used = collections.Counter()
    for k, atts in py.items():
        extra[k[0]] += max(0, len(atts) - len(px.get(k, [])))
    rec['prims'] = n
    rec['same'] = m
    rec['attr_diff'] = am
    rec['missing'] = dict(miss)
    rec['extra'] = dict(extra)
    tot['files'] += 1
    tot['prims'] += n
    tot['same'] += m
    tot['attr_diff'] += am
    tot['missing'] += sum(miss.values())
    tot['extra'] += sum(extra.values())
    if not miss and not am and not sum(extra.values()):
        tot['identical_files'] += 1
    for k, v in miss.items():
        tot['missing_' + k] += v
    for k, v in extra.items():
        tot['extra_' + k] += v
    files.append(rec)
    for f in (xj, xd, yo, yj):
        try:
            os.remove(f)
        except OSError:
            pass

json.dump({'total': dict(tot), 'attr_diff': dict(attr_diff.most_common(30)), 'files': files}, open(outp, 'w'), ensure_ascii=False, indent=0)
print(json.dumps(dict(tot), ensure_ascii=False))
print(json.dumps(dict(attr_diff.most_common(15)), ensure_ascii=False))
