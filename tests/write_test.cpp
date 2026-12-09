// Tests of the JWW writer: new drawings, every figure kind, symbols, strings.
// SPDX-License-Identifier: MIT
#include "jww.hpp"
#include "output.hpp"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>

using namespace jww;

static int failures = 0;
#define EXPECT(cond)                                                              \
    do {                                                                          \
        if (!(cond)) { std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #cond); failures++; } \
    } while (0)

static Entity fig(Kind k, uint16_t glayer = 0, uint16_t layer = 0) {
    Entity e;
    e.kind = k;
    e.b.glayer = glayer;
    e.b.layer = layer;
    e.b.pen_color = 2;
    return e;
}

static void same_entity(const Entity& a, const Entity& b) {
    EXPECT(a.kind == b.kind);
    EXPECT(a.b.group == b.b.group && a.b.pen_style == b.b.pen_style && a.b.pen_color == b.b.pen_color);
    EXPECT(a.b.pen_width == b.b.pen_width && a.b.layer == b.b.layer && a.b.glayer == b.b.glayer && a.b.flag == b.b.flag);
    for (int i = 0; i < 4; i++) EXPECT(a.p[i].x == b.p[i].x && a.p[i].y == b.p[i].y);
    switch (a.kind) {
        case Kind::Arc: EXPECT(a.r == b.r && a.start == b.start && a.sweep == b.sweep && a.tilt == b.tilt && a.flat == b.flat && a.full == b.full); break;
        case Kind::Text: EXPECT(a.str == b.str && a.font == b.font && a.size_x == b.size_x && a.size_y == b.size_y && a.angle == b.angle && a.text_type == b.text_type); break;
        case Kind::Solid: EXPECT(a.color == b.color); break;
        case Kind::Block: EXPECT(a.number == b.number && a.sx == b.sx && a.sy == b.sy && a.angle == b.angle); break;
        case Kind::Point: EXPECT(a.temporary == b.temporary && a.code == b.code); break;
        case Kind::Dim:
            EXPECT(a.sub.size() == b.sub.size());
            for (size_t i = 0; i < a.sub.size() && i < b.sub.size(); i++) same_entity(a.sub[i], b.sub[i]);
            break;
        default: break;
    }
}

static Drawing sample(const std::string& format) {
    Drawing d = new_drawing(format);
    Entity l = fig(Kind::Line, 1, 2);
    l.p[0] = {-10, 5}; l.p[1] = {20.125, -7.5};
    d.ents.push_back(l);
    Entity a = fig(Kind::Arc);
    a.p[0] = {3, 4}; a.r = 5; a.start = 0.5; a.sweep = 1.25; a.tilt = 0.1; a.flat = 0.5;
    d.ents.push_back(a);
    Entity c = fig(Kind::Arc);
    c.p[0] = {0, 0}; c.r = 2; c.sweep = 2 * 3.14159265358979323846; c.full = true;
    d.ents.push_back(c);
    Entity p = fig(Kind::Point);
    p.p[0] = {1, 1};
    d.ents.push_back(p);
    Entity m = fig(Kind::Point);  // a marker point (pen style 100 carries code, angle, scale)
    m.b.pen_style = 100; m.p[0] = {2, 2}; m.code = 3; m.angle = 0.5; m.scale = 2;
    d.ents.push_back(m);
    Entity t = fig(Kind::Text, 15, 15);
    t.p[0] = {0, 0}; t.p[1] = {30, 0}; t.text_type = 3; t.size_x = 3; t.size_y = 3; t.spacing = 0.5; t.angle = 30;
    t.font = "ＭＳ ゴシック"; t.str = "日本語テキスト ①Ⅲ㈱ 𠮷 ABC";  // CP932 extras and a character outside the BMP
    d.ents.push_back(t);
    Entity s = fig(Kind::Solid);
    s.p[0] = {0, 0}; s.p[1] = {10, 0}; s.p[2] = {10, 10}; s.p[3] = {0, 10};
    d.ents.push_back(s);
    Entity s2 = s;
    s2.b.pen_color = 10; s2.color = 0x336699;
    d.ents.push_back(s2);
    Entity dm = fig(Kind::Dim);
    dm.sub.resize(8);
    dm.sub[0] = fig(Kind::Line); dm.sub[0].p[1] = {100, 0};
    dm.sub[1] = fig(Kind::Text); dm.sub[1].str = "100"; dm.sub[1].font = "ＭＳ ゴシック";
    dm.sub[2] = fig(Kind::Line); dm.sub[3] = fig(Kind::Line);
    for (int i = 4; i < 8; i++) dm.sub[i] = fig(Kind::Point);
    d.ents.push_back(dm);
    BlockDef bd;
    bd.name = "部品";
    bd.ents.push_back(l);
    uint32_t num = add_block(d, bd);
    EXPECT(num == 1);
    Entity ins = fig(Kind::Block);
    ins.p[0] = {50, 50}; ins.sx = 2; ins.sy = 2; ins.angle = 0.25; ins.number = num;
    d.ents.push_back(ins);
    if (format == "jws") update_jws_extent(d);
    return d;
}

int main() {
    // A new drawing reads back as a complete version-700 drawing with Unicode strings.
    {
        Drawing d = new_drawing();
        std::vector<uint8_t> bytes = write_buffer(d);
        EXPECT(bytes.size() > 8 && std::memcmp(bytes.data(), "JwwData.", 8) == 0);
        Drawing r = read_buffer(bytes);
        EXPECT(r.version == 700 && r.header_complete && !r.list_found_by_scan && r.unicode_strings);
        EXPECT(r.warnings.empty());
        EXPECT(r.paper == 3 && r.write_glayer == 0);
        for (auto& g : r.groups) EXPECT(g.scale == 1 && g.name.empty());
        EXPECT(r.groups[0].state == 3 && r.groups[1].state == 2);
        EXPECT(r.pens.at(101).name == "black");
        EXPECT(r.ents.empty() && r.blocks.empty() && r.images.empty() && r.image_count);
        EXPECT(write_buffer(r) == bytes);
    }
    // Every figure kind survives writing and reading, in a drawing and in a symbol.
    for (const char* format : {"jww", "jws"}) {
        Drawing d = sample(format);
        std::vector<uint8_t> bytes = write_buffer(d);
        Drawing r = read_buffer(bytes);
        EXPECT(r.format == format);
        EXPECT(r.warnings.empty());
        EXPECT(r.raw_strings.empty());  // all strings are written the way the reader expects
        EXPECT(r.ents.size() == d.ents.size());
        for (size_t i = 0; i < r.ents.size() && i < d.ents.size(); i++) same_entity(r.ents[i], d.ents[i]);
        EXPECT(r.blocks.size() == 1 && r.blocks[0].name == "部品" && r.blocks[0].number == 1 && r.blocks[0].ents.size() == 1);
        EXPECT(write_buffer(r) == bytes);
        if (std::string(format) == "jws") {
            EXPECT(r.jws_extent[0] <= -10 && r.jws_extent[2] >= 50);
        }
    }
    // ANSI drawings (older versions) keep CP932 strings; characters CP932 lacks become '?'.
    {
        Drawing d = sample("jww");
        d.version = 600;
        d.unicode_strings = false;
        d.image_count = false;
        Drawing r = read_buffer(write_buffer(d));
        EXPECT(r.version == 600 && !r.unicode_strings);
        EXPECT(r.ents[5].str == "日本語テキスト ①Ⅲ㈱ ? ABC");
        EXPECT(r.ents[5].font == "ＭＳ ゴシック");
    }
    // Old versions: no pen width before 3.51, no dimension extras before 4.20.
    {
        Drawing d = sample("jww");
        d.version = 300;
        d.unicode_strings = false;
        d.image_count = false;
        for (auto& e : d.ents) e.b.pen_width = 0;
        d.ents[5].str = "日本語 ①Ⅲ㈱ ABC";  // all in CP932
        for (auto& e : d.ents) if (e.kind == Kind::Dim) e.sub.resize(2);
        for (auto& b : d.blocks) for (auto& e : b.ents) e.b.pen_width = 0;
        Drawing r = read_buffer(write_buffer(d));
        EXPECT(r.version == 300 && r.header_complete && r.warnings.empty());
        EXPECT(r.ents.size() == d.ents.size());
        for (size_t i = 0; i < r.ents.size() && i < d.ents.size(); i++) same_entity(r.ents[i], d.ents[i]);
    }
    // A dimension without its parts cannot be written.
    {
        Drawing d = new_drawing();
        d.ents.push_back(fig(Kind::Dim));
        bool threw = false;
        try { write_buffer(d); } catch (const std::exception&) { threw = true; }
        EXPECT(threw);
    }
    // More than 0x7FFE objects: class references switch to the long form.
    {
        Drawing d = new_drawing();
        Entity l = fig(Kind::Line);
        for (int i = 0; i < 40000; i++) { l.p[1].x = i; d.ents.push_back(l); }
        Entity a = fig(Kind::Arc);
        a.r = 1;
        d.ents.push_back(a);  // CDataEnko is declared with map index > 0x7FFF ...
        d.ents.push_back(a);  // ... and referred to with the long tag (0x7FFF + DWORD)
        d.ents.push_back(l);
        std::vector<uint8_t> bytes = write_buffer(d);
        Drawing r = read_buffer(bytes);
        EXPECT(r.ents.size() == d.ents.size() && r.warnings.empty());
        EXPECT(r.ents[40000].kind == Kind::Arc && r.ents[40001].kind == Kind::Arc && r.ents.back().kind == Kind::Line);
        EXPECT(write_buffer(r) == bytes);
    }
    if (failures) { std::fprintf(stderr, "%d failure(s)\n", failures); return 1; }
    std::puts("write tests passed");
    return 0;
}
