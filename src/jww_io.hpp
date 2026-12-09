// jww-tools: the layout of a .jww file, shared by the reader and the writer.
// Each function below describes one part of the file once; it is instantiated with a reading
// archive (fields are filled in) and with a writing archive (fields are written out), so both
// directions follow the same order by construction. Order and conditions are those of
// "Jw_cadのデータ形式" (Jw_cad's published format description).
// SPDX-License-Identifier: MIT
#pragma once
#include "jww.hpp"

#include <type_traits>

namespace jww {
namespace io {

// Pens and line types are kept in maps; the writer must not insert into them.
inline PenDef& pen_at(Drawing& d, int n) { return d.pens[n]; }
inline const PenDef& pen_at(const Drawing& d, int n) {
    static const PenDef none;
    auto it = d.pens.find(n);
    return it == d.pens.end() ? none : it->second;
}
inline LineTypeDef& lt_at(Drawing& d, int n) { return d.ltypes[n]; }
inline const LineTypeDef& lt_at(const Drawing& d, int n) {
    static const LineTypeDef none;
    auto it = d.ltypes.find(n);
    return it == d.ltypes.end() ? none : it->second;
}

// The header: everything between the version number and the figure list.
template <class A, class D>
void header(A& ar, D& dw) {
    const uint32_t v = dw.version;
    auto& h = dw.hd;
    ar.str(dw.memo);
    ar.u32(dw.paper);
    ar.u32(dw.write_glayer);
    for (int g = 0; g < 16; g++) {
        auto& G = dw.groups[g];
        ar.u32(G.state);
        ar.u32(G.write_layer);
        ar.f64(G.scale);
        ar.u32(G.protect);
        for (int l = 0; l < 16; l++) {
            ar.u32(G.layers[l].state);
            ar.u32(G.layers[l].protect);
        }
    }
    for (auto& x : h.dummy1) ar.u32(x);
    for (auto& x : h.sunpou) ar.u32(x);
    ar.u32(h.dummy2);
    ar.i32(dw.max_draw_width);
    ar.f64(h.prt_origin_x); ar.f64(h.prt_origin_y);
    ar.f64(h.prt_scale);
    ar.u32(h.prt_set);
    ar.u32(h.memori_mode);
    ar.f64(h.memori_min_dot);
    ar.f64(h.memori_x); ar.f64(h.memori_y);
    ar.f64(h.memori_ref_x); ar.f64(h.memori_ref_y);
    for (int g = 0; g < 16; g++)
        for (int l = 0; l < 16; l++) ar.str(dw.groups[g].layers[l].name);
    for (int g = 0; g < 16; g++) ar.str(dw.groups[g].name);
    ar.f64(h.kage_level); ar.f64(h.kage_lat); ar.u32(h.kage_9_15); ar.f64(h.kabe_kage_level);
    if (v >= 300) { ar.f64(h.tenku_level); ar.f64(h.tenku_r2); }
    ar.u32(h.mm_3d);
    ar.f64(h.view_scale); ar.f64(h.view_x); ar.f64(h.view_y);
    ar.f64(h.range_scale); ar.f64(h.range_x); ar.f64(h.range_y);
    if (v >= 300) {
        for (int n = 1; n <= 8; n++) { ar.f64(h.jump_scale[n]); ar.f64(h.jump_x[n]); ar.f64(h.jump_y[n]); ar.u32(h.jump_glayer[n]); }
        ar.f64(h.moji_dm[0]); ar.f64(h.moji_dm[1]); ar.f64(h.moji_dm[2]);
        ar.u32(h.moji_lndm1);
        ar.f64(h.moji_dm[3]); ar.f64(h.moji_dm[4]); ar.f64(h.moji_dm[5]);
        ar.u32(h.moji_bg);
    } else {
        for (int n = 1; n <= 4; n++) { ar.f64(h.jump_scale[n]); ar.f64(h.jump_x[n]); ar.f64(h.jump_y[n]); }
    }
    for (auto& x : h.fukusen) ar.f64(x);
    ar.f64(h.ryougawa_tome);
    for (int n = 0; n <= 9; n++) { auto& p = pen_at(dw, n); ar.u32(p.color); ar.u32(p.width); }
    for (int n = 0; n <= 9; n++) { auto& p = pen_at(dw, n); ar.u32(p.prt_color); ar.u32(p.prt_width); ar.f64(p.prt_point_r); }
    for (int n = 2; n <= 9; n++) { auto& t = lt_at(dw, n); ar.u32(t.pattern); ar.u32(t.unit_dot); ar.u32(t.pitch); ar.u32(t.prt_pitch); }
    for (int n = 11; n <= 15; n++) { auto& t = lt_at(dw, n); ar.u32(t.pattern); ar.u32(t.unit_dot); ar.u32(t.pitch); ar.u32(t.prt_rand_wide); ar.u32(t.prt_pitch); }
    for (int n = 16; n <= 19; n++) { auto& t = lt_at(dw, n); ar.u32(t.pattern); ar.u32(t.unit_dot); ar.u32(t.pitch); ar.u32(t.prt_pitch); }
    ar.u32(h.draw_gamen_ten); ar.u32(h.draw_prt_ten); ar.u32(h.bitmap_first); ar.u32(h.gyaku_draw); ar.u32(h.gyaku_search);
    ar.u32(h.color_print); ar.u32(h.lay_jun_print); ar.u32(h.col_jun_print); ar.u32(h.prt_renzoku); ar.u32(h.prt_kyoutsuu_gray);
    ar.u32(dw.prt_disp_only);
    if (v >= 223) {
        ar.u32(h.draw_time); ar.u32(h.eye_init);
        for (auto& x : h.eye_h) ar.u32(x);
        ar.f64(h.eye_z1); ar.f64(h.eye_y1); ar.f64(h.eye_z2); ar.f64(h.eye_y2); ar.f64(h.eye_v3);
    }
    if (v >= 225) { ar.f64(h.sen_nagasa); ar.f64(h.box_x); ar.f64(h.box_y); ar.f64(h.en_hankei); }
    if (v >= 230) { ar.u32(h.solid_ninni); ar.u32(dw.solid_color_default); }
    if (v >= 420) {
        for (int n = 0; n <= 256; n++) { auto& p = pen_at(dw, 100 + n); ar.u32(p.color); ar.u32(p.width); }
        for (int n = 0; n <= 256; n++) {
            auto& p = pen_at(dw, 100 + n);
            ar.str(p.name);
            ar.u32(p.prt_color); ar.u32(p.prt_width); ar.f64(p.prt_point_r);
        }
        for (int n = 0; n <= 32; n++) { auto& t = lt_at(dw, 30 + n); ar.u32(t.pattern); ar.u32(t.unit_dot); ar.u32(t.pitch); ar.u32(t.prt_pitch); }
        for (int n = 0; n <= 32; n++) {
            auto& t = lt_at(dw, 30 + n);
            ar.str(t.name);
            ar.u32(t.segments);
            for (auto& x : t.seg) ar.f64(x);
        }
    }
    for (int i = 1; i <= 10; i++) { ar.f64(dw.moji_x[i]); ar.f64(dw.moji_y[i]); ar.f64(dw.moji_d[i]); ar.u32(dw.moji_col[i]); }
    ar.f64(h.moji_size_x); ar.f64(h.moji_size_y); ar.f64(h.moji_kankaku);
    ar.u32(h.moji_color); ar.u32(h.moji_shu);
    ar.f64(h.moji_seiri_gyoukan); ar.f64(h.moji_seiri_suu);
    ar.u32(h.moji_zure_on);
    for (auto& x : h.moji_zure_x) ar.f64(x);
    for (auto& x : h.moji_zure_y) ar.f64(x);
}

// CData::Serialize
template <class A, class B>
void base(A& ar, B& b) {
    ar.u32(b.group);
    ar.u8(b.pen_style);
    ar.u16(b.pen_color);
    if (ar.version() >= 351) ar.u16(b.pen_width);
    ar.u16(b.layer);
    ar.u16(b.glayer);
    ar.u16(b.flag);
}
template <class A, class E> void pt(A& ar, E& p) { ar.f64(p.x); ar.f64(p.y); }

template <class A, class E> void line(A& ar, E& e) {
    base(ar, e.b);
    pt(ar, e.p[0]); pt(ar, e.p[1]);
}
template <class A, class E> void arc(A& ar, E& e) {
    base(ar, e.b);
    pt(ar, e.p[0]);
    ar.f64(e.r); ar.f64(e.start); ar.f64(e.sweep); ar.f64(e.tilt); ar.f64(e.flat);
    ar.flag(e.full);
}
template <class A, class E> void point(A& ar, E& e) {
    base(ar, e.b);
    pt(ar, e.p[0]);
    ar.flag(e.temporary);
    if (e.b.pen_style == 100) { ar.u32(e.code); ar.f64(e.angle); ar.f64(e.scale); }
}
template <class A, class E> void text(A& ar, E& e) {
    base(ar, e.b);
    pt(ar, e.p[0]); pt(ar, e.p[1]);
    ar.u32(e.text_type);
    ar.f64(e.size_x); ar.f64(e.size_y); ar.f64(e.spacing); ar.f64(e.angle);
    ar.str(e.font);
    ar.str(e.str);
}
template <class A, class E> void solid(A& ar, E& e) {
    base(ar, e.b);
    for (auto& p : e.p) pt(ar, p);
    if (e.b.pen_color == 10) ar.u32(e.color);
}
template <class A, class E> void block(A& ar, E& e) {
    base(ar, e.b);
    pt(ar, e.p[0]);
    ar.f64(e.sx); ar.f64(e.sy); ar.f64(e.angle);
    ar.u32(e.number);
}
// CDataSunpou: the parts are serialised in place (no class tags).
template <class A, class E> void dim(A& ar, E& e) {
    base(ar, e.b);
    line(ar, e.sub[0]);
    text(ar, e.sub[1]);
    if (ar.version() >= 420) {
        ar.u16(e.sxf_mode);
        line(ar, e.sub[2]);
        line(ar, e.sub[3]);
        for (int i = 4; i < 8; i++) point(ar, e.sub[i]);
    }
}

inline const char* class_name(Kind k) {
    switch (k) {
        case Kind::Line: return "CDataSen";
        case Kind::Arc: return "CDataEnko";
        case Kind::Point: return "CDataTen";
        case Kind::Text: return "CDataMoji";
        case Kind::Solid: return "CDataSolid";
        case Kind::Block: return "CDataBlock";
        case Kind::Dim: return "CDataSunpou";
    }
    return "";
}

template <class A, class E> void figure(A& ar, E& e) {
    switch (e.kind) {
        case Kind::Line: line(ar, e); break;
        case Kind::Arc: arc(ar, e); break;
        case Kind::Point: point(ar, e); break;
        case Kind::Text: text(ar, e); break;
        case Kind::Solid: solid(ar, e); break;
        case Kind::Block: block(ar, e); break;
        case Kind::Dim: dim(ar, e); break;
    }
}

constexpr const char* kSfigMark = "@@SfigorgFlag@@";

}  // namespace io
}  // namespace jww

namespace jww {
namespace io {
// The bytes of a CString as CArchive writes it: ANSI (CP932) or Unicode (0xFF 0xFFFE prefix, UTF-16LE).
std::vector<uint8_t> encode_cstring(const std::string& utf8, bool wide);
}  // namespace io
}  // namespace jww
