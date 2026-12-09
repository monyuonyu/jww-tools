// jww-tools: writer for Jw_cad drawings (.jww / .jws)
// The layout is the one the reader uses (jww_io.hpp); the object framing follows the MFC
// CArchive rules (CArchive::WriteObject / WriteClass / WriteCount, AfxWriteStringLength).
// SPDX-License-Identifier: MIT
#include "jww.hpp"
#include "jww_io.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <functional>
#include <map>
#include <stdexcept>

namespace jww {

namespace {

constexpr double kPi = 3.14159265358979323846;

class Out {
public:
    Out(const Drawing& dw) : dw_(dw), ver_(dw.version), wide_(dw.unicode_strings) {}
    std::vector<uint8_t> b;

    // The field interface of jww_io.hpp
    uint32_t version() const { return ver_; }
    void u8(const uint8_t& v) { b.push_back(v); }
    void u16(const uint16_t& v) { b.push_back(uint8_t(v)); b.push_back(uint8_t(v >> 8)); }
    void u32(const uint32_t& v) { for (int k = 0; k < 4; k++) b.push_back(uint8_t(v >> (8 * k))); }
    void i32(const int32_t& v) { u32(uint32_t(v)); }
    void f64(const double& v) { uint8_t t[8]; std::memcpy(t, &v, 8); b.insert(b.end(), t, t + 8); }  // little-endian hosts
    void flag(const bool& v) { u32(v ? 1u : 0u); }
    void str(const std::string& s) {
        size_t idx = nstr_++;
        const auto& raws = dw_.raw_strings;
        while (raw_ < raws.size() && raws[raw_].index < idx) raw_++;
        if (raw_ < raws.size() && raws[raw_].index == idx && raws[raw_].utf8 == s) {
            bytes(raws[raw_].bytes);
            return;
        }
        bytes(io::encode_cstring(s, wide_));
    }
    void bytes(const std::vector<uint8_t>& v) { b.insert(b.end(), v.begin(), v.end()); }
    void bytes(const uint8_t* p, size_t n) { b.insert(b.end(), p, p + n); }

    // CArchive::WriteCount
    void count(size_t n) {
        if (n > 0xFFFFFFFFu) throw std::runtime_error("too many objects in a list");
        if (n < 0xFFFF) u16(uint16_t(n));
        else { u16(0xFFFF); u32(uint32_t(n)); }
    }
    // CArchive::WriteObject for a new object of class cls: the class is declared the first time
    // (wNewClassTag, schema, name) and referred to by its map index afterwards; the class and
    // every object take one map index each.
    void object(const char* cls) {
        auto it = classes_.find(cls);
        if (it == classes_.end()) {
            u16(0xFFFF);
            u16(schema(cls));
            size_t n = std::strlen(cls);
            u16(uint16_t(n));
            bytes(reinterpret_cast<const uint8_t*>(cls), n);
            classes_[cls] = map_count_++;
        } else {
            uint32_t idx = it->second;
            if (idx < 0x7FFF) u16(uint16_t(0x8000 | idx));
            else { u16(0x7FFF); u32(0x80000000u | idx); }
        }
        map_count_++;
        if (map_count_ >= 0x3FFFFFFE) throw std::runtime_error("too many objects for an archive");
    }

private:
    const Drawing& dw_;
    uint32_t ver_;
    bool wide_;
    size_t nstr_ = 0, raw_ = 0;
    std::map<std::string, uint32_t> classes_;
    uint32_t map_count_ = 1;  // 0 is the null object

    uint16_t schema(const char* cls) const {
        for (auto& [n, s] : dw_.classes)
            if (n == cls) return s;
        // A class the drawing did not have: the schema of its other classes, else the data version.
        if (!dw_.classes.empty()) return dw_.classes.front().second;
        return uint16_t(dw_.version);
    }
};

void check_figure(const Entity& e, uint32_t version) {
    if (e.kind == Kind::Dim && e.sub.size() < (version >= 420 ? 8u : 2u))
        throw std::runtime_error("dimension without its parts (needs " + std::string(version >= 420 ? "8" : "2") + ")");
}

void figures(Out& o, const std::vector<Entity>& ents) {
    o.count(ents.size());
    for (const Entity& e : ents) {
        check_figure(e, o.version());
        o.object(io::class_name(e.kind));
        io::figure(o, e);
    }
}

void lists(Out& o, const Drawing& dw) {
    figures(o, dw.ents);
    o.count(dw.blocks.size());
    for (const BlockDef& bd : dw.blocks) {
        o.object("CDataList");
        io::base(o, bd.b);
        o.u32(bd.number);
        o.flag(bd.referenced);
        o.u32(bd.time);
        std::string suffix = bd.sfig_suffix;
        if (suffix.empty() && bd.sfig_flag) suffix = std::string(io::kSfigMark) + std::to_string(bd.sfig_flag);
        o.str(bd.name + suffix);
        figures(o, bd.ents);
    }
}

// The fixed part of a .jws: "JwsData." padded with '.' to 200 bytes, the version, the insertion
// origin, the 16 layer group scales, 6 DWORDs 1..6 and 6 doubles 1..6 (the same in all 688
// symbols of the test corpus; meaning unknown) and the extent (min x, min y, max x, max y).
std::vector<uint8_t> jws_head(const Drawing& dw) {
    std::vector<uint8_t> h = dw.jws_head;
    if (h.size() != 452) {
        h.assign(452, 0);
        std::memset(h.data(), '.', 200);
        std::memcpy(h.data(), "JwsData.", 8);
        static const uint32_t tail_u32[6] = {1, 2, 3, 4, 5, 6};
        static const double tail_f64[6] = {1, 2, 3, 4, 5, 6};
        std::memcpy(h.data() + 348, tail_u32, sizeof tail_u32);
        std::memcpy(h.data() + 372, tail_f64, sizeof tail_f64);
    }
    uint32_t v = dw.version;
    std::memcpy(h.data() + 200, &v, 4);
    std::memcpy(h.data() + 204, &dw.jws_origin.x, 8);
    std::memcpy(h.data() + 212, &dw.jws_origin.y, 8);
    for (int g = 0; g < 16; g++) std::memcpy(h.data() + 220 + 8 * g, &dw.groups[g].scale, 8);
    std::memcpy(h.data() + 420, dw.jws_extent, 32);
    return h;
}

}  // namespace

std::vector<uint8_t> write_buffer(const Drawing& dw) {
    for (auto& w : dw.warnings)
        if (w.rfind("read stopped", 0) == 0) throw std::runtime_error("the drawing was not read completely (" + w + ")");
    Out o(dw);
    if (dw.format == "jws") {
        o.bytes(jws_head(dw));
        lists(o, dw);
        o.bytes(dw.trailing);
        return std::move(o.b);
    }
    if (dw.format != "jww") throw std::runtime_error("unknown format '" + dw.format + "'");
    o.bytes(reinterpret_cast<const uint8_t*>("JwwData."), 8);
    o.u32(dw.version);
    if (!dw.raw_header.empty()) o.bytes(dw.raw_header);
    else io::header(o, dw);
    lists(o, dw);
    if (dw.version >= 700 && (dw.image_count || !dw.images.empty())) {
        o.u32(uint32_t(dw.images.size()));
        for (const Image& im : dw.images) {
            o.str(im.name);
            o.u32(uint32_t(im.data.size()));
            o.bytes(im.data);
        }
    }
    o.bytes(dw.trailing);
    return std::move(o.b);
}

Drawing new_drawing(const std::string& format) {
    Drawing d;
    if (format != "jww" && format != "jws") throw std::runtime_error("unknown format '" + format + "'");
    d.format = format;
    d.version = 700;          // Jw_cad 10 still writes data version 700
    d.unicode_strings = true; // ... with Unicode strings (0xFF 0xFFFE prefix), also in symbols
    d.header_complete = true;
    if (format == "jws") {
        d.paper = kNoPaper;
        for (auto& g : d.groups) g.scale = 1;
        return d;
    }
    d.image_count = true;     // Jw_cad 10 always writes the embedded image count
#include "jww_defaults.inc"
    return d;
}

void append_setting_texts(Drawing& dw) {
    // Jw_cad 10 appends these to every drawing it saves (all 83 drawings it saved in the ezjww
    // samples end with them): application settings as text on pen 9 at (0,-1000), on the write layer.
    static const char* settings[] = {"Printer_Orientation = 0", "Printer_PaperSize = 0", "Printer_D2dBMP = 0",
                                     "Printer_BmpZENTAI = 0", "View_Direct2d = 1", "Draw_BmpTOUKA = 1"};
    for (const char* s : settings) {
        Entity t;
        t.kind = Kind::Text;
        t.b.pen_style = 9;
        t.b.pen_color = 9;
        t.b.glayer = uint16_t(dw.write_glayer & 15);
        t.b.layer = uint16_t(dw.groups[dw.write_glayer & 15].write_layer & 15);
        t.p[0] = t.p[1] = {0, -1000};
        t.text_type = 1;
        t.size_x = t.size_y = 3;
        t.spacing = 0.5;
        t.font = "ＭＳ ゴシック";
        t.str = s;
        dw.ents.push_back(t);
    }
}

uint32_t add_block(Drawing& dw, BlockDef bd) {
    uint32_t n = 0;
    for (auto& b : dw.blocks) n = std::max(n, b.number);
    bd.number = n + 1;
    dw.blocks.push_back(std::move(bd));
    return n + 1;
}

void update_jws_extent(Drawing& dw) {
    double e[4] = {dw.jws_origin.x, dw.jws_origin.y, dw.jws_origin.x, dw.jws_origin.y};
    auto add = [&](Pt p) {
        if (!std::isfinite(p.x) || !std::isfinite(p.y)) return;
        e[0] = std::min(e[0], p.x); e[1] = std::min(e[1], p.y);
        e[2] = std::max(e[2], p.x); e[3] = std::max(e[3], p.y);
    };
    std::function<void(const Entity&)> fig = [&](const Entity& f) {
        switch (f.kind) {
            case Kind::Line: add(f.p[0]); add(f.p[1]); break;
            case Kind::Arc: {
                bool full = f.full || std::fabs(f.sweep) >= 2 * kPi - 1e-12;
                int n = 256;
                for (int i = 0; i <= n; i++) {
                    double t = full ? 2 * kPi * i / n : f.start + f.sweep * i / n;
                    double x = f.r * std::cos(t), y = f.r * f.flat * std::sin(t);
                    add({f.p[0].x + x * std::cos(f.tilt) - y * std::sin(f.tilt), f.p[0].y + x * std::sin(f.tilt) + y * std::cos(f.tilt)});
                }
                break;
            }
            case Kind::Point: case Kind::Block: add(f.p[0]); break;
            case Kind::Text: add(f.p[0]); add(f.p[1]); break;
            case Kind::Solid: if (f.b.pen_style < 101) for (auto& p : f.p) add(p); else add(f.p[0]); break;
            case Kind::Dim: for (auto& s : f.sub) if (s.kind == Kind::Line) fig(s); break;
        }
    };
    for (auto& f : dw.ents) fig(f);
    std::copy(e, e + 4, dw.jws_extent);
}

void write_file(const std::string& path, const Drawing& dw) {
    std::vector<uint8_t> d = write_buffer(dw);
    std::FILE* f = u8fopen(path, "wb");
    if (!f) throw std::runtime_error("cannot write " + path);
    bool ok = std::fwrite(d.data(), 1, d.size(), f) == d.size();
    ok &= std::fclose(f) == 0;
    if (!ok) throw std::runtime_error("write error on " + path);
}

}  // namespace jww
