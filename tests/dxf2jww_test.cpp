// Tests of dxf2jww: small hand-written DXFs converted and checked figure by figure.
// SPDX-License-Identifier: MIT
#include "dxf2jww.hpp"
#include "jww.hpp"

#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

using namespace jww;

static const double kPi = 3.14159265358979323846;
static int failures = 0;
#define EXPECT(cond)                                                              \
    do {                                                                          \
        if (!(cond)) { std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #cond); failures++; } \
    } while (0)

static bool near(double a, double b, double tol = 1e-9) { return std::fabs(a - b) <= tol; }

// An ASCII DXF from group code / value pairs.
struct Dxf {
    std::string s;
    Dxf& g(int code, const std::string& v) { s += std::to_string(code) + "\n" + v + "\n"; return *this; }
    Dxf& g(int code, double v) { char b[64]; std::snprintf(b, sizeof b, "%.12g", v); return g(code, std::string(b)); }
    Dxf& g(int code, int v) { return g(code, std::to_string(v)); }
    std::vector<uint8_t> bytes() const { std::string t = s + "0\nEOF\n"; return {t.begin(), t.end()}; }
};

static Dxf header(const char* ver, int insunits) {
    Dxf d;
    d.g(0, "SECTION").g(2, "HEADER").g(9, "$ACADVER").g(1, ver).g(9, "$INSUNITS").g(70, insunits);
    if (std::string(ver) < "AC1021") d.g(9, "$DWGCODEPAGE").g(3, "ANSI_932");
    d.g(0, "ENDSEC");
    d.g(0, "SECTION").g(2, "TABLES").g(0, "TABLE").g(2, "LAYER").g(70, 2);
    d.g(0, "LAYER").g(2, "A").g(70, 0).g(62, 3).g(6, "CONTINUOUS");
    d.g(0, "LAYER").g(2, "B").g(70, 0).g(62, -1).g(6, "DASHED");  // off
    d.g(0, "ENDTAB").g(0, "ENDSEC");
    return d;
}

static Drawing convert(const Dxf& d, Dxf2JwwOptions opt, Dxf2JwwReport& rep) {
    dxf::Document doc = dxf::read(d.bytes());
    Drawing dw = dxf_to_jww(doc, opt, rep);
    // what is written must read back as it was
    Drawing back = read_buffer(write_buffer(dw));
    EXPECT(back.ents.size() == dw.ents.size());
    EXPECT(back.blocks.size() == dw.blocks.size());
    EXPECT(back.warnings.empty());
    return back;
}

static size_t count(const Drawing& d, Kind k) {
    size_t n = 0;
    for (auto& e : d.ents) n += e.kind == k;
    return n;
}

static void figures() {
    Dxf d = header("AC1015", 4);  // R2000, millimetres
    d.g(0, "SECTION").g(2, "ENTITIES");
    d.g(0, "LINE").g(8, "A").g(10, 0.0).g(20, 0.0).g(11, 1000.0).g(21, 0.0);           // BYLAYER green
    d.g(0, "LINE").g(8, "B").g(62, 1).g(10, 0.0).g(20, 100.0).g(11, 1000.0).g(21, 100.0);  // red, dashed layer
    d.g(0, "CIRCLE").g(8, "A").g(10, 500.0).g(20, 500.0).g(40, 200.0);
    d.g(0, "ARC").g(8, "A").g(10, 0.0).g(20, 0.0).g(40, 100.0).g(50, 0.0).g(51, 90.0);
    // a closed polyline with one bulge (a half circle) and three straight edges
    d.g(0, "LWPOLYLINE").g(8, "A").g(90, 4).g(70, 1)
        .g(10, 0.0).g(20, 0.0).g(42, 1.0).g(10, 200.0).g(20, 0.0).g(10, 200.0).g(20, 200.0).g(10, 0.0).g(20, 200.0);
    d.g(0, "TEXT").g(8, "A").g(10, 100.0).g(20, 100.0).g(40, 500.0).g(1, "\x93\xfa\x96\x7b\x8c\xea %%c50");  // 日本語 (CP932)
    d.g(0, "SOLID").g(8, "A").g(62, 1).g(10, 0.0).g(20, 0.0).g(11, 100.0).g(21, 0.0).g(12, 0.0).g(22, 100.0).g(13, 100.0).g(23, 100.0);
    d.g(0, "POINT").g(8, "A").g(10, 5.0).g(20, 5.0);
    d.g(0, "ENDSEC");

    Dxf2JwwOptions opt;
    opt.scale = 100;
    Dxf2JwwReport rep;
    Drawing dw = convert(d, opt, rep);
    EXPECT(near(rep.scale, 100));
    EXPECT(dw.version == 700 && dw.paper == 3);
    // layers in order of first use, group 0 at 1/100
    EXPECT(dw.groups[0].scale == 100);
    EXPECT(dw.groups[0].layers[0].name == "A" && dw.groups[0].layers[1].name == "B");
    EXPECT(dw.groups[0].layers[1].state == 0);  // a layer that is off in the DXF is hidden
    EXPECT(count(dw, Kind::Line) == 5);         // 2 lines + 3 polyline edges
    EXPECT(count(dw, Kind::Arc) == 3);          // circle, arc, the bulge
    EXPECT(count(dw, Kind::Solid) == 1 && count(dw, Kind::Point) == 1);

    // jww2dxf: DXF = (jw + origin) * N, origin = (420 / 2, 420 / 2 / sqrt 2) on A3
    const double ox = 210, oy = 210 / std::sqrt(2.0);
    const Entity& l0 = dw.ents[0];
    EXPECT(l0.kind == Kind::Line && l0.b.layer == 0 && l0.b.pen_color == 3 && l0.b.pen_style == 1);
    EXPECT(near(l0.p[0].x, -ox) && near(l0.p[0].y, -oy) && near(l0.p[1].x, 10 - ox) && near(l0.p[1].y, -oy));
    const Entity& l1 = dw.ents[1];
    EXPECT(l1.b.layer == 1 && l1.b.pen_color == pen_for_aci(1) && l1.b.pen_style == 3);  // DASHED (no pattern in the file) -> 点線2
    EXPECT(pen_for_aci(1) == 8 && pen_for_aci(7) == 2 && pen_for_aci(5) == 6);

    bool circle = false, bulge = false;
    for (auto& e : dw.ents) {
        if (e.kind != Kind::Arc) continue;
        if (e.full && near(e.r, 2) && near(e.p[0].x, 5 - ox) && near(e.p[0].y, 5 - oy)) circle = true;
        if (!e.full && near(e.r, 1) && near(e.p[0].x, 1 - ox) && near(e.p[0].y, -oy) && near(std::fabs(e.sweep), kPi, 1e-9)) bulge = true;
    }
    EXPECT(circle);
    EXPECT(bulge);

    bool text = false;
    for (auto& e : dw.ents)
        if (e.kind == Kind::Text && e.str == "日本語 φ50") {
            text = true;
            EXPECT(near(e.size_y, 5) && e.text_type == 0);
        }
    EXPECT(text);
    for (auto& e : dw.ents)
        if (e.kind == Kind::Point) EXPECT(!e.temporary && near(e.p[0].x, 0.05 - ox));
}

static void blocks() {
    Dxf d = header("AC1032", 4);  // R2018 (UTF-8)
    d.g(0, "SECTION").g(2, "BLOCKS");
    d.g(0, "BLOCK").g(8, "0").g(2, "部品").g(70, 0).g(10, 10.0).g(20, 0.0);
    d.g(0, "LINE").g(8, "0").g(62, 0).g(10, 10.0).g(20, 0.0).g(11, 110.0).g(21, 0.0);  // BYBLOCK
    d.g(0, "LINE").g(8, "0").g(10, 10.0).g(20, 0.0).g(11, 10.0).g(21, 100.0);          // layer 0 BYLAYER
    d.g(0, "ENDBLK");
    d.g(0, "ENDSEC");
    d.g(0, "SECTION").g(2, "ENTITIES");
    d.g(0, "INSERT").g(8, "A").g(62, 1).g(2, "部品").g(10, 1000.0).g(20, 1000.0).g(41, 2.0).g(42, 2.0).g(50, 90.0);
    d.g(0, "INSERT").g(8, "A").g(2, "部品").g(10, 2000.0).g(20, 1000.0);
    d.g(0, "ENDSEC");

    Dxf2JwwOptions opt;
    opt.scale = 100;
    Dxf2JwwReport rep;
    Drawing dw = convert(d, opt, rep);
    EXPECT(dw.blocks.size() == 1 && dw.blocks[0].name == "部品");
    EXPECT(count(dw, Kind::Block) == 2);
    for (auto& e : dw.ents)
        if (e.kind == Kind::Block && near(e.angle, kPi / 2)) EXPECT(near(e.sx, 2) && near(e.sy, 2));

    opt.explode = true;
    Dxf2JwwReport rep2;
    Drawing ex = convert(d, opt, rep2);
    EXPECT(ex.blocks.empty() && count(ex, Kind::Block) == 0);
    EXPECT(count(ex, Kind::Line) == 4);
    // the first insert is red: its BYBLOCK line is red; the layer-0 line takes layer A's colour (green)
    int red = 0, green = 0;
    for (auto& e : ex.ents) {
        if (e.kind != Kind::Line) continue;
        EXPECT(e.b.layer == 0);
        red += e.b.pen_color == 8;
        green += e.b.pen_color == 3;
    }
    EXPECT(red == 1 && green == 3);
}

static void symbol() {
    Dxf d = header("AC1009", 4);
    d.g(0, "SECTION").g(2, "ENTITIES");
    d.g(0, "LINE").g(8, "A").g(10, -5.0).g(20, -5.0).g(11, 5.0).g(21, 5.0);
    d.g(0, "ENDSEC");
    Dxf2JwwOptions opt;
    opt.format = "jws";
    opt.scale = 1;
    Dxf2JwwReport rep;
    Drawing dw = convert(d, opt, rep);
    EXPECT(dw.format == "jws" && dw.ents.size() == 1);
}

// Linear dimensions become Jw_cad dimension figures (line + text + points); the extension lines
// and arrows of the dimension block stay ordinary figures.
static void dimensions() {
    Dxf d = header("AC1015", 4);
    d.g(0, "SECTION").g(2, "BLOCKS");
    // *D1: vertical (rotated 90) from (0,0)-(0,40), dimension line at x = -10
    d.g(0, "BLOCK").g(8, "0").g(2, "*D1").g(70, 1).g(10, 0.0).g(20, 0.0);
    d.g(0, "LINE").g(8, "A").g(10, 0.0).g(20, 0.0).g(11, -10.0).g(21, 0.0);
    d.g(0, "LINE").g(8, "A").g(10, 0.0).g(20, 40.0).g(11, -10.0).g(21, 40.0);
    d.g(0, "LINE").g(8, "A").g(10, -10.0).g(20, 0.0).g(11, -10.0).g(21, 40.0);
    d.g(0, "TEXT").g(8, "A").g(10, -11.0).g(20, 20.0).g(40, 2.5).g(1, "40").g(50, 90.0);
    d.g(0, "SOLID").g(8, "A").g(10, -10.0).g(20, 0.0).g(11, -10.5).g(21, 2.0).g(12, -9.5).g(22, 2.0).g(13, -9.5).g(23, 2.0);
    d.g(0, "ENDBLK");
    // *D2: aligned from (100,0) to (130,30), dimension line offset by 5 square to it
    double o = 5 / std::sqrt(2.0);
    d.g(0, "BLOCK").g(8, "0").g(2, "*D2").g(70, 1).g(10, 0.0).g(20, 0.0);
    d.g(0, "LINE").g(8, "A").g(10, 100 - o).g(20, o).g(11, 130 - o).g(21, 30 + o);
    d.g(0, "TEXT").g(8, "A").g(10, 115 - o).g(20, 15 + o).g(40, 2.5).g(1, "42.43").g(50, 45.0);
    d.g(0, "ENDBLK");
    d.g(0, "ENDSEC");
    d.g(0, "SECTION").g(2, "ENTITIES");
    d.g(0, "DIMENSION").g(8, "A").g(2, "*D1").g(10, -10.0).g(20, 40.0).g(11, -11.0).g(21, 20.0).g(70, 32)
        .g(13, 0.0).g(23, 0.0).g(14, 0.0).g(24, 40.0).g(50, 90.0);
    d.g(0, "DIMENSION").g(8, "A").g(2, "*D2").g(10, 130 - o).g(20, 30 + o).g(11, 115 - o).g(21, 15 + o).g(70, 33)
        .g(13, 100.0).g(23, 0.0).g(14, 130.0).g(24, 30.0);
    d.g(0, "ENDSEC");

    Dxf2JwwOptions opt;
    opt.scale = 1;
    opt.setting_texts = false;
    Dxf2JwwReport rep;
    Drawing dw = convert(d, opt, rep);
    EXPECT(count(dw, Kind::Dim) == 2);
    EXPECT(count(dw, Kind::Text) == 0);
    EXPECT(count(dw, Kind::Line) == 2);   // the extension lines of *D1
    EXPECT(count(dw, Kind::Solid) == 1);  // its arrow
    for (auto& e : dw.ents) {
        if (e.kind != Kind::Dim) continue;
        EXPECT(e.sub.size() == 8 && e.sxf_mode == 0);
        EXPECT((e.b.flag & 0x2000) && (e.sub[0].b.flag & 0x2000) && (e.sub[1].b.flag & 0x4000));
        const Entity& ln = e.sub[0];
        double dx = ln.p[1].x - ln.p[0].x, dy = ln.p[1].y - ln.p[0].y;
        if (e.sub[1].str == "40") {
            EXPECT(near(dx, 0, 1e-9) && near(std::fabs(dy), 40, 1e-9));
            // the base points are the measured points, square to the line ends
            EXPECT(near(e.sub[6].p[0].y, ln.p[0].y, 1e-9) && near(e.sub[6].p[0].x - ln.p[0].x, 10, 1e-9));
        } else {
            EXPECT(e.sub[1].str == "42.43");
            EXPECT(near(dx, 30, 1e-9) && near(dy, 30, 1e-9));
        }
        // the aux lines are empty (SXF mode 0: Jw_cad does not draw them)
        EXPECT(e.sub[2].p[0].x == e.sub[2].p[1].x && e.sub[2].p[0].y == e.sub[2].p[1].y);
    }

    opt.dims = false;
    Dxf2JwwReport rep2;
    Drawing ex = convert(d, opt, rep2);
    EXPECT(count(ex, Kind::Dim) == 0 && count(ex, Kind::Text) == 2 && count(ex, Kind::Line) == 4);
}

// A rotated dimension mirrored (extrusion -Z): 50 is the angle in its OCS, so 30 degrees there is
// 150 degrees in WCS (audit 2026-12-11: the line was put at 30 degrees, elsewhere)
static void mirrored_dimension() {
    Dxf d = header("AC1015", 4);
    double c30 = std::cos(kPi / 6), s30 = std::sin(kPi / 6);
    d.g(0, "SECTION").g(2, "BLOCKS");
    d.g(0, "BLOCK").g(8, "0").g(2, "*D1").g(70, 1).g(10, 0.0).g(20, 0.0);
    d.g(0, "TEXT").g(8, "A").g(10, 0.0).g(20, 0.0).g(40, 2.5).g(1, "x").g(50, 150.0);
    d.g(0, "ENDBLK");
    d.g(0, "ENDSEC");
    d.g(0, "SECTION").g(2, "ENTITIES");
    // measured points (0,0) and (-80,10); the line through (0,20) at 150 degrees
    d.g(0, "DIMENSION").g(8, "A").g(2, "*D1").g(10, 0.0).g(20, 20.0).g(11, 0.0).g(21, 20.0).g(70, 32)
        .g(13, 0.0).g(23, 0.0).g(14, -80.0).g(24, 10.0).g(50, 30.0).g(210, 0.0).g(220, 0.0).g(230, -1.0);
    d.g(0, "ENDSEC");
    Dxf2JwwOptions opt;
    opt.scale = 1;
    opt.setting_texts = false;
    Dxf2JwwReport rep;
    Drawing dw = convert(d, opt, rep);
    EXPECT(count(dw, Kind::Dim) == 1);
    for (auto& e : dw.ents) {
        if (e.kind != Kind::Dim) continue;
        const Entity& ln = e.sub[0];
        double dx = ln.p[1].x - ln.p[0].x, dy = ln.p[1].y - ln.p[0].y;
        // along (-cos30, sin30): the cross product with it is 0
        EXPECT(near(dx * s30 + dy * c30, 0, 1e-9));
        // its length: the measured points projected on that direction
        EXPECT(near(std::hypot(dx, dy), 80 * c30 + 10 * s30, 1e-9));
    }
}

int main() {
    figures();
    blocks();
    symbol();
    dimensions();
    mirrored_dimension();
    if (failures) std::fprintf(stderr, "%d failure(s)\n", failures);
    else std::puts("dxf2jww tests passed");
    return failures ? 1 : 0;
}
