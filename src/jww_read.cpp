// jww-tools: reader for Jw_cad drawings
// Written from "Jw_cadのデータ形式" (the format description published with Jw_cad)
// and the MFC CArchive serialization rules.
// SPDX-License-Identifier: MIT
#include "jww.hpp"
#include "jww_io.hpp"

#include <cstring>
#include <fstream>
#include <stdexcept>
#include <algorithm>
#include <cmath>

namespace jww {

namespace {

struct Eof : std::runtime_error { Eof() : std::runtime_error("unexpected end of file") {} };

// A string as it was found in the file, to decide afterwards which ones the writer cannot reproduce.
struct SeenString { size_t pos, end; std::string utf8; };

class Archive {
public:
    Archive(const uint8_t* d, size_t n) : d_(d), n_(n) {}
    size_t pos() const { return pos_; }
    void seek(size_t p) { pos_ = p; }
    size_t size() const { return n_; }
    void need(size_t k) { if (k > n_ - pos_) throw Eof(); }
    uint8_t u8() { need(1); return d_[pos_++]; }
    uint16_t u16() { need(2); uint16_t v = uint16_t(d_[pos_] | (d_[pos_ + 1] << 8)); pos_ += 2; return v; }
    uint32_t u32() { need(4); uint32_t v; std::memcpy(&v, d_ + pos_, 4); pos_ += 4; return v; }  // little-endian hosts
    double f64() { need(8); double v; std::memcpy(&v, d_ + pos_, 8); pos_ += 8; return v; }
    void skip(size_t k) { need(k); pos_ += k; }
    const uint8_t* ptr() const { return d_ + pos_; }
    const uint8_t* data() const { return d_; }

    // MFC CString (CArchive operator>>): BYTE length, 0xFF -> WORD, 0xFFFF -> DWORD.
    // Unicode strings are announced by 0xFF 0xFFFE and then a length in UTF-16 units.
    std::string cstring() {
        size_t start = pos_;
        bool wide = false;
        uint32_t len = u8();
        if (len == 0xFF) {
            len = u16();
            if (len == 0xFFFE) {
                wide = true;
                len = u8();
                if (len == 0xFF) {
                    len = u16();
                    if (len == 0xFFFF) len = u32();
                }
            } else if (len == 0xFFFF) {
                len = u32();
            }
        }
        std::string r;
        if (wide) {
            unicode_seen = true;
            need(size_t(len) * 2);
            std::u16string w(len, u'\0');
            for (uint32_t i = 0; i < len; i++) w[i] = char16_t(d_[pos_ + 2 * i] | (d_[pos_ + 2 * i + 1] << 8));
            pos_ += size_t(len) * 2;
            r = utf16_to_utf8(w);
        } else {
            need(len);
            std::string s(reinterpret_cast<const char*>(d_ + pos_), len);
            pos_ += len;
            r = sjis_to_utf8(s);
        }
        strings.push_back({start, pos_, r});
        return r;
    }
    uint32_t count() {  // CArchive::ReadCount
        uint32_t c = u16();
        if (c == 0xFFFF) c = u32();
        return c;
    }
    bool unicode_seen = false;
    std::vector<SeenString> strings;
    uint32_t version_ = 0;

    // The field interface of jww_io.hpp
    uint32_t version() const { return version_; }
    void u8(uint8_t& v) { v = u8(); }
    void u16(uint16_t& v) { v = u16(); }
    void u32(uint32_t& v) { v = u32(); }
    void i32(int32_t& v) { v = int32_t(u32()); }
    void f64(double& v) { v = f64(); }
    void str(std::string& v) { v = cstring(); }
    void flag(bool& v) { uint32_t x = u32(); v = x != 0; if (x > 1) odd_flags++; }
    size_t odd_flags = 0;  // BOOLs other than 0/1 (cannot be written back as they were)

private:
    const uint8_t* d_;
    size_t n_;
    size_t pos_ = 0;
};

// The archive's class/object map (CArchive::m_pLoadArray). Index 0 is the null object.
struct ObjectMap {
    std::vector<std::string> items{""};  // class name for class entries, "" for objects
    std::vector<bool> is_class{false};
    uint32_t add(const std::string& cls, bool klass) { items.push_back(cls); is_class.push_back(klass); return uint32_t(items.size() - 1); }
};

class Reader {
public:
    Reader(Archive& ar, Drawing& dw) : ar_(ar), dw_(dw) {}

    // CArchive::ReadObject. Returns the class name of the object read ("" for null).
    std::string read_object_header() {
        size_t at = ar_.pos();
        uint32_t tag = ar_.u16();
        uint32_t ob;
        std::string cls;
        if (tag == 0x7FFF) {
            ob = ar_.u32();
        } else {
            ob = ((tag & 0x8000u) << 16) | (tag & 0x7FFFu);
        }
        if (tag == 0xFFFF) {
            uint16_t schema = ar_.u16();
            uint16_t len = ar_.u16();
            ar_.need(len);
            cls.assign(reinterpret_cast<const char*>(ar_.ptr()), len);
            ar_.skip(len);
            if (schema != dw_.version && !schema_warned_) {
                schema_warned_ = true;
                dw_.warnings.push_back("class schema " + std::to_string(schema) + " differs from file version " + std::to_string(dw_.version));
            }
            map_.add(cls, true);
            dw_.classes.emplace_back(cls, schema);
        } else if (ob & 0x80000000u) {
            uint32_t idx = ob & 0x7FFFFFFFu;
            if (idx >= map_.items.size() || !map_.is_class[idx]) throw std::runtime_error("bad class index " + std::to_string(idx));
            cls = map_.items[idx];
            if ((tag == 0x7FFF) != (idx >= 0x7FFF)) noncanonical_tags++;
        } else {
            if (ob == 0) { null_at.push_back(at); return ""; }
            // A reference to an object read before. Jw_cad does not share figures, so this is unexpected.
            throw std::runtime_error("unsupported object back-reference " + std::to_string(ob));
        }
        map_.add("", false);
        return cls;
    }

    bool read_entity(Entity& e) {
        std::string cls = read_object_header();
        if (cls.empty()) return false;
        if (cls == "CDataSen") { e.kind = Kind::Line; io::line(ar_, e); }
        else if (cls == "CDataEnko") { e.kind = Kind::Arc; io::arc(ar_, e); }
        else if (cls == "CDataTen") { e.kind = Kind::Point; io::point(ar_, e); }
        else if (cls == "CDataMoji") { e.kind = Kind::Text; io::text(ar_, e); }
        else if (cls == "CDataSolid") { e.kind = Kind::Solid; io::solid(ar_, e); }
        else if (cls == "CDataBlock") { e.kind = Kind::Block; io::block(ar_, e); }
        else if (cls == "CDataSunpou") {
            e.kind = Kind::Dim;
            e.sub.resize(dw_.version >= 420 ? 8 : 2);
            e.sub[0].kind = Kind::Line;
            e.sub[1].kind = Kind::Text;
            for (size_t i = 2; i < e.sub.size(); i++) e.sub[i].kind = i < 4 ? Kind::Line : Kind::Point;
            io::dim(ar_, e);
        }
        else throw std::runtime_error("unknown figure class " + cls);
        return true;
    }

    void entity_list(std::vector<Entity>& out) {
        uint32_t n = ar_.count();
        out.reserve(out.size() + std::min<size_t>(n, (ar_.size() - ar_.pos()) / 16));
        for (uint32_t i = 0; i < n; i++) {
            Entity e;
            if (read_entity(e)) out.push_back(std::move(e));
        }
    }

    void block_list(std::vector<BlockDef>& out) {
        uint32_t n = ar_.count();
        for (uint32_t i = 0; i < n; i++) {
            std::string cls = read_object_header();
            if (cls.empty()) continue;
            if (cls != "CDataList") throw std::runtime_error("unexpected class in block list: " + cls);
            BlockDef bd;
            io::base(ar_, bd.b);
            bd.number = ar_.u32();
            ar_.flag(bd.referenced);
            bd.time = ar_.u32();
            bd.name = ar_.cstring();
            auto k = bd.name.find(io::kSfigMark);
            if (k != std::string::npos) {
                bd.sfig_flag = std::atoi(bd.name.c_str() + k + 15);
                bd.sfig_suffix = bd.name.substr(k);
                bd.name.erase(k);
            }
            entity_list(bd.ents);
            out.push_back(std::move(bd));
        }
    }

    size_t noncanonical_tags = 0;
    std::vector<size_t> null_at;  // offsets of null objects in the lists (dropped)

private:
    Archive& ar_;
    Drawing& dw_;
    ObjectMap map_;
    bool schema_warned_ = false;
};

// Is there a figure list starting at p? (count, then a new-class tag for "CData...")
bool looks_like_list(const uint8_t* d, size_t n, size_t p, uint32_t version) {
    size_t q = p + 2;
    if (p + 2 > n) return false;
    uint32_t c = d[p] | (d[p + 1] << 8);
    if (c == 0xFFFF) { q = p + 6; }
    if (q + 6 > n) return false;
    if (c == 0) return false;
    if (d[q] != 0xFF || d[q + 1] != 0xFF) return false;
    uint16_t len = d[q + 4] | (d[q + 5] << 8);
    if (len < 6 || len > 32 || q + 6 + len > n) return false;
    (void)version;
    return std::memcmp(d + q + 6, "CData", 5) == 0;
}

// After reading: the strings whose bytes the writer would not reproduce from their UTF-8 value
// are kept byte for byte (CP932 codes without a Unicode mapping, duplicates, mixed forms...).
void keep_raw_strings(const Archive& ar, Drawing& dw, size_t first) {
    const bool wide = dw.unicode_strings;
    for (size_t i = first; i < ar.strings.size(); i++) {
        const SeenString& s = ar.strings[i];
        std::vector<uint8_t> canon = io::encode_cstring(s.utf8, wide);
        if (canon.size() == s.end - s.pos && std::memcmp(canon.data(), ar.data() + s.pos, canon.size()) == 0) continue;
        RawString r;
        r.index = i - first;
        r.utf8 = s.utf8;
        r.bytes.assign(ar.data() + s.pos, ar.data() + s.end);
        dw.raw_strings.push_back(std::move(r));
    }
}

// Things the writer cannot reproduce are reported here (not as warnings: they do not affect the conversion).
void note_unwritable(const Archive& ar, const Reader& rd, Drawing& dw) {
    if (ar.odd_flags) dw.unwritable.push_back(std::to_string(ar.odd_flags) + " flag value(s) other than 0/1");
    if (rd.noncanonical_tags) dw.unwritable.push_back(std::to_string(rd.noncanonical_tags) + " class tag(s) in a non-standard form");
    if (!rd.null_at.empty()) dw.unwritable.push_back(std::to_string(rd.null_at.size()) + " null object(s) in a figure list");
}

}  // namespace

Drawing read_buffer(const std::vector<uint8_t>& data) {
    Drawing dw;
    if (data.size() < 12) throw std::runtime_error("file too short");
    if (std::memcmp(data.data(), "JwwData.", 8) == 0) dw.format = "jww";
    else if (std::memcmp(data.data(), "JwsData.", 8) == 0) dw.format = "jws";
    else throw std::runtime_error("not a Jw_cad JWW/JWS file (signature)");
    Archive ar(data.data(), data.size());
    ar.skip(8);
    dw.version = ar.u32();
    size_t list_pos = 0;
    if (dw.format == "jws") {
        // Registered symbol (図形): fixed header, then the same lists as a drawing.
        if (data.size() < 452) throw std::runtime_error("JWS file too short");
        dw.jws_head.assign(data.begin(), data.begin() + 452);
        ar.seek(200);
        dw.version = ar.u32();
        ar.version_ = dw.version;
        dw.jws_origin.x = ar.f64(); dw.jws_origin.y = ar.f64();  // insertion origin
        for (int g = 0; g < 16; g++) dw.groups[g].scale = ar.f64();
        ar.seek(420);
        for (double& x : dw.jws_extent) x = ar.f64();
        dw.paper = kNoPaper;
        dw.header_complete = true;
        list_pos = 452;
        Reader rd(ar, dw);
        ar.seek(list_pos);
        try {
            rd.entity_list(dw.ents);
            rd.block_list(dw.blocks);
            dw.trailing.assign(data.begin() + ar.pos(), data.end());
        } catch (const std::exception& ex) {
            dw.warnings.push_back(std::string("read stopped at offset ") + std::to_string(ar.pos()) + ": " + ex.what());
            dw.unwritable.push_back("the figure list was not read to the end");
        }
        dw.unicode_strings = ar.unicode_seen;
        keep_raw_strings(ar, dw, 0);
        note_unwritable(ar, rd, dw);
        return dw;
    }

    ar.version_ = dw.version;
    try {
        io::header(ar, dw);
        list_pos = ar.pos();
        dw.header_complete = looks_like_list(data.data(), data.size(), list_pos, dw.version);
    } catch (const Eof&) {
        dw.header_complete = false;
    }
    size_t first_string = 0;
    if (!dw.header_complete) {
        // An empty drawing has a zero count followed by the (possibly empty) block list.
        if (list_pos && list_pos + 2 <= data.size() && data[list_pos] == 0 && data[list_pos + 1] == 0) {
            dw.header_complete = true;
        } else {
            // Fall back to searching for the figure list (first "CData..." class declaration).
            size_t found = 0;
            for (size_t i = 100; i + 12 < data.size(); i++) {
                if (looks_like_list(data.data(), data.size(), i, dw.version)) { found = i; break; }
            }
            if (!found) throw std::runtime_error("figure list not found");
            dw.list_found_by_scan = true;
            dw.warnings.push_back("header layout not recognised for version " + std::to_string(dw.version) + "; figure list found by search at offset " + std::to_string(found) + " (expected " + std::to_string(list_pos) + ")");
            list_pos = found;
            // The header is kept as bytes; its strings were not really strings.
            dw.raw_header.assign(data.begin() + 12, data.begin() + found);
            first_string = ar.strings.size();
        }
    }
    ar.seek(list_pos);
    Reader rd(ar, dw);
    try {
        rd.entity_list(dw.ents);
        rd.block_list(dw.blocks);
        if (dw.version >= 700 && ar.pos() + 4 <= ar.size()) {
            uint32_t n = ar.u32();
            dw.image_count = true;
            for (uint32_t i = 0; i < n; i++) {
                Image im;
                im.name = ar.cstring();
                uint32_t sz = ar.u32();
                ar.need(sz);
                im.data.assign(ar.ptr(), ar.ptr() + sz);
                ar.skip(sz);
                dw.images.push_back(std::move(im));
            }
        }
        dw.trailing.assign(data.begin() + ar.pos(), data.end());
    } catch (const std::exception& ex) {
        dw.warnings.push_back(std::string("read stopped at offset ") + std::to_string(ar.pos()) + ": " + ex.what());
        dw.unwritable.push_back("the figure list was not read to the end");
    }
    dw.unicode_strings = ar.unicode_seen;
    keep_raw_strings(ar, dw, first_string);
    note_unwritable(ar, rd, dw);
    return dw;
}

Drawing read_file(const std::string& path) {
    std::FILE* f = u8fopen(path, "rb");
    if (!f) throw std::runtime_error("cannot open " + path);
    std::vector<uint8_t> d;
    uint8_t buf[65536];
    size_t n;
    while ((n = std::fread(buf, 1, sizeof buf, f)) > 0) d.insert(d.end(), buf, buf + n);
    std::fclose(f);
    return read_buffer(d);
}

Pt paper_size(uint32_t code) {
    switch (code) {
        case 0: return {1189, 841};
        case 1: return {841, 594};
        case 2: return {594, 420};
        case 3: return {420, 297};
        case 4: return {297, 210};
        case 8: return {1682, 1189};
        case 9: return {2378, 1682};
        case 10: return {3364, 2378};
        case 11: return {4756, 3364};
        case 12: return {10000, 7071};
        case 13: return {50000, 35355};
        case 14: return {100000, 70711};
        default: return {420, 297};
    }
}

}  // namespace jww
