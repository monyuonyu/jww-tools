#!/usr/bin/env python3
"""Write synthetic DXF files with every entity type dxf2jww converts (needs ezdxf).

usage: synth.py OUTDIR
Writes synth_r12.dxf (AC1009, Shift_JIS), synth_r2000.dxf (AC1015, Shift_JIS) and
synth_r2018.dxf (AC1032, UTF-8). Coordinates are kept on an A3 sheet at 1/10.
"""
import math, os, sys
import ezdxf
from ezdxf.enums import TextEntityAlignment

def build(version):
    doc = ezdxf.new(version, setup=True)
    if version != 'R12':
        doc.header['$INSUNITS'] = 4
    doc.header['$DWGCODEPAGE'] = 'ANSI_932'
    msp = doc.modelspace()
    doc.layers.add('壁', color=1)
    doc.layers.add('Dims', color=3, linetype='DASHED')
    doc.layers.add('hidden', color=5).off()
    doc.layers.add('Thick', color=7, lineweight=50) if version != 'R12' else doc.layers.add('Thick', color=7)
    a = {'layer': '壁'}
    msp.add_line((100, 100), (900, 150), dxfattribs=a)
    msp.add_line((100, 200), (900, 200), dxfattribs={'layer': 'Dims', 'color': 5, 'linetype': 'CENTER'})
    msp.add_line((100, 250), (900, 250), dxfattribs={'layer': 'hidden', 'linetype': 'DOT'})
    msp.add_line((100, 300), (900, 300), dxfattribs={'layer': 'Thick', 'color': 30})
    msp.add_circle((300, 600), 80, dxfattribs=a)
    msp.add_arc((600, 600), 90, 30, 250, dxfattribs=a)
    msp.add_arc((750, 600), 50, 300, 60, dxfattribs={'layer': 'Dims'})  # through 0
    msp.add_point((1000, 1000), dxfattribs=a)
    if version != 'R12':
        msp.add_ellipse((1500, 600), major_axis=(200, 100), ratio=0.4, dxfattribs=a)
        msp.add_ellipse((2000, 600), major_axis=(0, 150), ratio=0.5, start_param=0.5, end_param=4.0, dxfattribs=a)
        msp.add_lwpolyline([(100, 1500, 0, 0, 0.5), (500, 1500, 0, 0, -1), (500, 1900, 0, 0, 0), (100, 1900)], format='xyseb', close=True, dxfattribs=a)
        sp = msp.add_spline([(1000, 1500), (1200, 1800), (1500, 1400), (1800, 1900), (2100, 1500)], dxfattribs=a)
        msp.add_spline(fit_points=[(1000, 2100), (1300, 2300), (1600, 2050), (2000, 2300)], dxfattribs={'layer': 'Dims'})
        m = msp.add_mtext('一行目\\P{\\H2x;二}行目\\Pthird', dxfattribs={'layer': '壁', 'char_height': 25, 'insert': (2600, 2600)})
        m.dxf.attachment_point = 1
        h = msp.add_hatch(color=2, dxfattribs={'layer': '壁'})
        h.paths.add_polyline_path([(2600, 100), (3200, 100), (3200, 500), (2600, 500)], is_closed=True)
        h.paths.add_polyline_path([(2800, 200), (3000, 200), (2900, 400)], is_closed=True)  # a hole
        h2 = msp.add_hatch(color=4)
        ep = h2.paths.add_edge_path()
        ep.add_arc((3600, 300), 150, 0, 360)
        h3 = msp.add_hatch(color=6)
        ep = h3.paths.add_edge_path()
        ep.add_line((3900, 100), (4100, 100))
        ep.add_arc((4100, 250), 150, -90, 90)
        ep.add_line((4100, 400), (3900, 400))
        ep.add_line((3900, 400), (3900, 100))
        h4 = msp.add_hatch(dxfattribs={'true_color': ezdxf.colors.rgb2int((10, 200, 120))})
        h4.paths.add_polyline_path([(2600, 800), (2900, 800), (2750, 1100)], is_closed=True)
        msp.add_3dface([(100, 2400), (400, 2400), (400, 2700), (100, 2700)], dxfattribs=a)
    else:
        msp.add_polyline2d([(100, 1500, 0.5), (500, 1500, -1), (500, 1900, 0), (100, 1900, 0)], format='xyb', close=True, dxfattribs=a)
    msp.add_polyline3d([(2200, 1000, 0), (2400, 1200, 50), (2600, 1000, 100)], dxfattribs=a)
    msp.add_text('日本語テキスト ABC', dxfattribs={'layer': '壁', 'height': 30, 'rotation': 15, 'insert': (100, 2000)})
    t = msp.add_text('中央 center', dxfattribs={'layer': 'Dims', 'height': 20})
    t.set_placement((1500, 2600), align=TextEntityAlignment.MIDDLE_CENTER)
    t = msp.add_text('右寄せ', dxfattribs={'height': 20})
    t.set_placement((2400, 2700), align=TextEntityAlignment.BOTTOM_RIGHT)
    t = msp.add_text('FIT', dxfattribs={'height': 20})
    t.set_placement((100, 2800), (600, 2800), align=TextEntityAlignment.FIT)
    msp.add_text('%%c50 30%%d ±', dxfattribs={'height': 20, 'insert': (1000, 2800)})
    msp.add_solid([(3300, 1500), (3700, 1500), (3300, 1900), (3700, 1900)], dxfattribs={'color': 1})
    msp.add_solid([(3800, 1500), (4100, 1500), (3800, 1900)], dxfattribs={'color': 3})
    # blocks: nested, scaled, rotated, mirrored, on layer 0 with BYBLOCK colour
    blk = doc.blocks.new('部品A', base_point=(10, 10))
    blk.add_line((10, 10), (110, 10))
    blk.add_circle((60, 40), 30, dxfattribs={'color': 0})
    blk.add_line((10, 10), (10, 80), dxfattribs={'layer': 'Dims'})
    outer = doc.blocks.new('OUTER')
    outer.add_blockref('部品A', (0, 0))
    outer.add_lwpolyline([(0, 0), (200, 0), (200, 100)]) if version != 'R12' else outer.add_polyline2d([(0, 0), (200, 0), (200, 100)])
    msp.add_blockref('部品A', (3000, 2000), dxfattribs={'layer': '壁', 'color': 6})
    msp.add_blockref('部品A', (3400, 2000), dxfattribs={'xscale': 2, 'yscale': 1.5, 'rotation': 30})
    msp.add_blockref('部品A', (3800, 2300), dxfattribs={'xscale': -1, 'yscale': 1})
    msp.add_blockref('OUTER', (3000, 2500), dxfattribs={'rotation': 90})
    # dimension (its anonymous block is written by ezdxf)
    dim = msp.add_linear_dim(base=(100, 1100), p1=(100, 1000), p2=(900, 1000), dimstyle='EZDXF', dxfattribs={'layer': 'Dims'})
    dim.render()
    return doc

out = sys.argv[1]
os.makedirs(out, exist_ok=True)
for v, name, enc in (('R12', 'synth_r12.dxf', 'cp932'), ('R2000', 'synth_r2000.dxf', 'cp932'), ('R2018', 'synth_r2018.dxf', 'utf8')):
    doc = build(v)
    if enc == 'cp932':
        doc.encoding = 'cp932'
    doc.saveas(os.path.join(out, name), encoding=enc)
    print(os.path.join(out, name))
