// SPDX-License-Identifier: MIT
#include "jww.hpp"
#include "output.hpp"

#include <cstdio>
#include <cmath>

namespace jww {

namespace {
void js(std::FILE* f, const std::string& s) {
    std::fputc('"', f);
    for (unsigned char c : s) {
        switch (c) {
            case '"': std::fputs("\\\"", f); break;
            case '\\': std::fputs("\\\\", f); break;
            case '\n': std::fputs("\\n", f); break;
            case '\r': std::fputs("\\r", f); break;
            case '\t': std::fputs("\\t", f); break;
            default:
                if (c < 0x20) std::fprintf(f, "\\u%04x", c);
                else std::fputc(c, f);
        }
    }
    std::fputc('"', f);
}
void num(std::FILE* f, double v) {
    if (!std::isfinite(v)) { std::fputs("null", f); return; }
    std::fprintf(f, "%.17g", v);
}
const char* kind_name(Kind k) {
    switch (k) {
        case Kind::Line: return "line";
        case Kind::Arc: return "arc";
        case Kind::Point: return "point";
        case Kind::Text: return "text";
        case Kind::Solid: return "solid";
        case Kind::Block: return "block";
        case Kind::Dim: return "dim";
    }
    return "?";
}
void ent(std::FILE* f, const Entity& e) {
    std::fprintf(f, "{\"type\":\"%s\",\"group\":%u,\"pen_style\":%u,\"pen_color\":%u,\"pen_width\":%u,\"layer\":%u,\"glayer\":%u,\"flag\":%u",
                 kind_name(e.kind), e.b.group, e.b.pen_style, e.b.pen_color, e.b.pen_width, e.b.layer, e.b.glayer, e.b.flag);
    auto pt = [&](const char* k, const Pt& p) { std::fprintf(f, ",\"%s\":[", k); num(f, p.x); std::fputc(',', f); num(f, p.y); std::fputc(']', f); };
    auto d = [&](const char* k, double v) { std::fprintf(f, ",\"%s\":", k); num(f, v); };
    switch (e.kind) {
        case Kind::Line: pt("p1", e.p[0]); pt("p2", e.p[1]); break;
        case Kind::Arc: pt("center", e.p[0]); d("r", e.r); d("start", e.start); d("sweep", e.sweep); d("tilt", e.tilt); d("flat", e.flat); std::fprintf(f, ",\"full\":%s", e.full ? "true" : "false"); break;
        case Kind::Point: pt("p", e.p[0]); std::fprintf(f, ",\"temporary\":%s", e.temporary ? "true" : "false"); if (e.b.pen_style == 100) { std::fprintf(f, ",\"code\":%u", e.code); d("angle", e.angle); d("scale", e.scale); } break;
        case Kind::Text: pt("start", e.p[0]); pt("end", e.p[1]); std::fprintf(f, ",\"text_type\":%u", e.text_type); d("size_x", e.size_x); d("size_y", e.size_y); d("spacing", e.spacing); d("angle", e.angle); std::fputs(",\"font\":", f); js(f, e.font); std::fputs(",\"string\":", f); js(f, e.str); break;
        case Kind::Solid: pt("p1", e.p[0]); pt("p4", e.p[1]); pt("p2", e.p[2]); pt("p3", e.p[3]); if (e.b.pen_color == 10) std::fprintf(f, ",\"rgb\":%u", e.color); break;
        case Kind::Block: pt("base", e.p[0]); d("sx", e.sx); d("sy", e.sy); d("angle", e.angle); std::fprintf(f, ",\"number\":%u", e.number); break;
        case Kind::Dim:
            std::fprintf(f, ",\"sxf_mode\":%u,\"parts\":[", e.sxf_mode);
            for (size_t i = 0; i < e.sub.size(); i++) { if (i) std::fputc(',', f); ent(f, e.sub[i]); }
            std::fputc(']', f);
            break;
    }
    std::fputc('}', f);
}
// Every header value, keyed by its C++ member path ("hd.sunpou[0]", "pens[101].name", ...).
class Flat {
public:
    explicit Flat(std::FILE* f) : f_(f) {}
    void key(const std::string& k) { std::fputs(first_ ? "\n" : ",\n", f_); first_ = false; js(f_, k); std::fputc(':', f_); }
    void v(const std::string& k, uint32_t x) { key(k); std::fprintf(f_, "%u", x); }
    void v(const std::string& k, int32_t x) { key(k); std::fprintf(f_, "%d", x); }
    void v(const std::string& k, double x) { key(k); num(f_, x); }
    void v(const std::string& k, const std::string& x) { key(k); js(f_, x); }
    template <class T, size_t N> void a(const std::string& k, const T (&x)[N], size_t from = 0) {
        for (size_t i = from; i < N; i++) v(k + "[" + std::to_string(i) + "]", x[i]);
    }
private:
    std::FILE* f_;
    bool first_ = true;
};

void header_json(std::FILE* f, const Drawing& dw) {
    Flat o(f);
#define V(x) o.v(#x, dw.x)
#define A(x, from) o.a(#x, dw.x, from)
    if (dw.format == "jws") {  // a symbol has no header, only these
        for (int g = 0; g < 16; g++) o.v("groups[" + std::to_string(g) + "].scale", dw.groups[g].scale);
        V(jws_origin.x); V(jws_origin.y); A(jws_extent, 0);
        return;
    }
    V(paper); V(write_glayer);
    for (int g = 0; g < 16; g++) {
        std::string G = "groups[" + std::to_string(g) + "]";
        const LayerGroup& L = dw.groups[g];
        o.v(G + ".state", L.state); o.v(G + ".write_layer", L.write_layer); o.v(G + ".scale", L.scale);
        o.v(G + ".protect", L.protect); o.v(G + ".name", L.name);
        for (int l = 0; l < 16; l++) {
            std::string Y = G + ".layers[" + std::to_string(l) + "]";
            o.v(Y + ".state", L.layers[l].state); o.v(Y + ".protect", L.layers[l].protect); o.v(Y + ".name", L.layers[l].name);
        }
    }
    A(hd.dummy1, 0); A(hd.sunpou, 0); V(hd.dummy2); V(max_draw_width);
    V(hd.prt_origin_x); V(hd.prt_origin_y); V(hd.prt_scale); V(hd.prt_set); V(hd.memori_mode); V(hd.memori_min_dot);
    V(hd.memori_x); V(hd.memori_y); V(hd.memori_ref_x); V(hd.memori_ref_y);
    V(hd.kage_level); V(hd.kage_lat); V(hd.kage_9_15); V(hd.kabe_kage_level); V(hd.tenku_level); V(hd.tenku_r2); V(hd.mm_3d);
    V(hd.view_scale); V(hd.view_x); V(hd.view_y); V(hd.range_scale); V(hd.range_x); V(hd.range_y);
    A(hd.jump_scale, 1); A(hd.jump_x, 1); A(hd.jump_y, 1); A(hd.jump_glayer, 1);
    A(hd.moji_dm, 0); V(hd.moji_lndm1); V(hd.moji_bg); A(hd.fukusen, 0); V(hd.ryougawa_tome);
    V(hd.draw_gamen_ten); V(hd.draw_prt_ten); V(hd.bitmap_first); V(hd.gyaku_draw); V(hd.gyaku_search);
    V(hd.color_print); V(hd.lay_jun_print); V(hd.col_jun_print); V(hd.prt_renzoku); V(hd.prt_kyoutsuu_gray); V(prt_disp_only);
    V(hd.draw_time); V(hd.eye_init); A(hd.eye_h, 0); V(hd.eye_z1); V(hd.eye_y1); V(hd.eye_z2); V(hd.eye_y2); V(hd.eye_v3);
    V(hd.sen_nagasa); V(hd.box_x); V(hd.box_y); V(hd.en_hankei); V(hd.solid_ninni); V(solid_color_default);
    for (auto& [n, p] : dw.pens) {
        std::string P = "pens[" + std::to_string(n) + "]";
        o.v(P + ".color", p.color); o.v(P + ".width", p.width); o.v(P + ".prt_color", p.prt_color);
        o.v(P + ".prt_width", p.prt_width); o.v(P + ".prt_point_r", p.prt_point_r);
        if (n >= 100) o.v(P + ".name", p.name);
    }
    for (auto& [n, t] : dw.ltypes) {
        std::string T = "ltypes[" + std::to_string(n) + "]";
        o.v(T + ".pattern", t.pattern); o.v(T + ".unit_dot", t.unit_dot); o.v(T + ".pitch", t.pitch); o.v(T + ".prt_pitch", t.prt_pitch);
        if (n >= 11 && n <= 15) o.v(T + ".prt_rand_wide", t.prt_rand_wide);
        if (n >= 30) { o.v(T + ".name", t.name); o.v(T + ".segments", t.segments); o.a(T + ".seg", t.seg); }
    }
    A(moji_x, 1); A(moji_y, 1); A(moji_d, 1); A(moji_col, 1);
    V(hd.moji_size_x); V(hd.moji_size_y); V(hd.moji_kankaku); V(hd.moji_color); V(hd.moji_shu);
    V(hd.moji_seiri_gyoukan); V(hd.moji_seiri_suu); V(hd.moji_zure_on); A(hd.moji_zure_x, 0); A(hd.moji_zure_y, 0);
#undef V
#undef A
}

}  // namespace

void write_json(std::FILE* f, const Drawing& dw, const CheckResult* check, bool full) {
    std::fprintf(f, "{\"format\":\"%s\",\"version\":%u,\"memo\":", dw.format.c_str(), dw.version);
    js(f, dw.memo);
    std::fprintf(f, ",\"paper\":%u,\"write_glayer\":%u,\"header_complete\":%s,\"list_found_by_scan\":%s,\"unicode_strings\":%s,\n\"groups\":[",
                 dw.paper, dw.write_glayer, dw.header_complete ? "true" : "false", dw.list_found_by_scan ? "true" : "false", dw.unicode_strings ? "true" : "false");
    for (int g = 0; g < 16; g++) {
        const auto& G = dw.groups[g];
        std::fprintf(f, "%s\n{\"state\":%u,\"write_layer\":%u,\"protect\":%u,\"scale\":", g ? "," : "", G.state, G.write_layer, G.protect);
        num(f, G.scale);
        std::fputs(",\"name\":", f); js(f, G.name);
        std::fputs(",\"layers\":[", f);
        for (int l = 0; l < 16; l++) {
            std::fprintf(f, "%s{\"state\":%u,\"protect\":%u,\"name\":", l ? "," : "", G.layers[l].state, G.layers[l].protect);
            js(f, G.layers[l].name);
            std::fputc('}', f);
        }
        std::fputs("]}", f);
    }
    std::fputs("],\n\"pens\":{", f);
    bool first = true;
    for (auto& [n, p] : dw.pens) {
        std::fprintf(f, "%s\"%d\":{\"color\":%u,\"width\":%u,\"prt_color\":%u,\"prt_width\":%u,\"prt_point_r\":", first ? "" : ",", n, p.color, p.width, p.prt_color, p.prt_width);
        num(f, p.prt_point_r);
        if (!p.name.empty()) { std::fputs(",\"name\":", f); js(f, p.name); }
        std::fputc('}', f);
        first = false;
    }
    std::fputs("},\n\"entities\":[", f);
    for (size_t i = 0; i < dw.ents.size(); i++) { std::fputs(i ? ",\n" : "\n", f); ent(f, dw.ents[i]); }
    std::fputs("],\n\"blocks\":[", f);
    for (size_t i = 0; i < dw.blocks.size(); i++) {
        const auto& b = dw.blocks[i];
        std::fprintf(f, "%s{\"number\":%u,\"referenced\":%s,\"time\":%u,\"sfig_flag\":%d,\"layer\":%u,\"glayer\":%u,\"name\":", i ? ",\n" : "\n", b.number, b.referenced ? "true" : "false", b.time, b.sfig_flag, b.b.layer, b.b.glayer);
        js(f, b.name);
        std::fputs(",\"entities\":[", f);
        for (size_t j = 0; j < b.ents.size(); j++) { std::fputs(j ? ",\n" : "\n", f); ent(f, b.ents[j]); }
        std::fputs("]}", f);
    }
    std::fputs("],\n\"images\":[", f);
    for (size_t i = 0; i < dw.images.size(); i++) {
        std::fprintf(f, "%s{\"name\":", i ? "," : "");
        js(f, dw.images[i].name);
        std::fprintf(f, ",\"size\":%zu}", dw.images[i].data.size());
    }
    std::fputs("],\n\"warnings\":[", f);
    for (size_t i = 0; i < dw.warnings.size(); i++) { if (i) std::fputc(',', f); js(f, dw.warnings[i]); }
    std::fputc(']', f);
    if (check) {
        auto pt = [&](const Pt& p) { std::fputc('[', f); num(f, p.x); std::fputc(',', f); num(f, p.y); std::fputc(']', f); };
        std::fputs(",\n\"check\":{\"tol\":", f); num(f, check->tol);
        std::fputs(",\"extent\":", f); num(f, check->extent);
        std::fprintf(f, ",\"lines\":%zu,\"arcs\":%zu,\"coordinates\":\"dxf\"},\n\"issues\":[", check->lines, check->arcs);
        for (size_t i = 0; i < check->issues.size(); i++) {
            const Issue& is = check->issues[i];
            std::fprintf(f, "%s{\"type\":\"%s\",\"severity\":\"%s\",\"same_layer\":%s,\"entities\":[", i ? ",\n" : "\n", issue_name(is.type),
                         issue_is_info(is.type) ? "info" : "warning", is.same_layer ? "true" : "false");
            for (size_t k = 0; k < is.ents.size(); k++) std::fprintf(f, "%s%zu", k ? "," : "", is.ents[k]);
            std::fputs("],\"layers\":[", f);
            for (size_t k = 0; k < is.ents.size(); k++) {
                if (k) std::fputc(',', f);
                const Base& b = dw.ents[is.ents[k]].b;
                js(f, dxf_layer_name(dw, (b.glayer & 15) * 16 + (b.layer & 15)));
            }
            std::fputc(']', f);
            switch (is.type) {
                case Issue::DuplicateLine: case Issue::OverlapLines: case Issue::TouchingLines:
                    std::fputs(",\"lines\":[", f);
                    for (size_t k = 0; k + 1 < is.ends.size(); k += 2) {
                        std::fputs(k ? ",[" : "[", f); pt(is.ends[k]); std::fputc(',', f); pt(is.ends[k + 1]); std::fputc(']', f);
                    }
                    std::fputc(']', f);
                    if (is.type == Issue::OverlapLines) { std::fputs(",\"overlap\":[", f); pt(is.a); std::fputc(',', f); pt(is.b); std::fputc(']', f); }
                    if (is.type == Issue::TouchingLines) { std::fputs(",\"at\":", f); pt(is.a); }
                    break;
                case Issue::DuplicateCircle: case Issue::DuplicateArc:
                    std::fputs(",\"center\":", f); pt(is.a);
                    std::fputs(",\"r\":", f); num(f, is.r);
                    break;
            }
            std::fputc('}', f);
        }
        std::fputc(']', f);
    }
    if (full) {
        std::fputs(",\n\"header\":{", f);
        header_json(f, dw);
        std::fputs("},\n\"classes\":[", f);
        for (size_t i = 0; i < dw.classes.size(); i++) {
            std::fputs(i ? "," : "", f);
            std::fputc('[', f); js(f, dw.classes[i].first); std::fprintf(f, ",%u]", dw.classes[i].second);
        }
        std::fprintf(f, "],\n\"raw_strings\":%zu,\"raw_header\":%zu,\"image_count\":%s,\"trailing\":%zu,\"unwritable\":[",
                     dw.raw_strings.size(), dw.raw_header.size(), dw.image_count ? "true" : "false", dw.trailing.size());
        for (size_t i = 0; i < dw.unwritable.size(); i++) { if (i) std::fputc(',', f); js(f, dw.unwritable[i]); }
        std::fputs("],\n\"block_suffixes\":[", f);
        for (size_t i = 0; i < dw.blocks.size(); i++) { if (i) std::fputc(',', f); js(f, dw.blocks[i].sfig_suffix); }
        std::fputs("],\n\"image_data\":[", f);
        for (size_t i = 0; i < dw.images.size(); i++) {  // FNV-1a of the bytes, to compare
            uint64_t hsh = 1469598103934665603ULL;
            for (uint8_t c : dw.images[i].data) { hsh ^= c; hsh *= 1099511628211ULL; }
            std::fprintf(f, "%s\"%016llx\"", i ? "," : "", (unsigned long long)hsh);
        }
        std::fputc(']', f);
    }
    std::fputs("}\n", f);
}

}  // namespace jww
