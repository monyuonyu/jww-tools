// jww-tools: ASCII DXF reader (for dxf2jww)
// SPDX-License-Identifier: MIT
#include "dxf.hpp"
#include "jww.hpp"

#include <cctype>
#include <cstdlib>
#include <cstring>
#include <stdexcept>

namespace jww {
namespace dxf {

std::string upper(std::string s) {
    for (char& c : s)
        if (c >= 'a' && c <= 'z') c = char(c - 32);
    return s;
}

const std::string* Record::find(int code) const {
    for (const Pair& p : g)
        if (p.code == code) return &p.v;
    return nullptr;
}
std::string Record::str(int code, const std::string& def) const {
    const std::string* s = find(code);
    return s ? *s : def;
}
double Record::num(int code, double def) const {
    const std::string* s = find(code);
    if (!s) return def;
    char* end = nullptr;
    double v = std::strtod(s->c_str(), &end);
    return end == s->c_str() ? def : v;
}
long Record::integer(int code, long def) const {
    const std::string* s = find(code);
    if (!s) return def;
    char* end = nullptr;
    long v = std::strtol(s->c_str(), &end, 10);
    if (end == s->c_str()) {  // some writers put "1.0" in integer groups
        double d = std::strtod(s->c_str(), &end);
        return end == s->c_str() ? def : long(d);
    }
    return v;
}

namespace {

void put_utf8(std::string& o, uint32_t c) {
    if (c < 0x80) o += char(c);
    else if (c < 0x800) { o += char(0xC0 | (c >> 6)); o += char(0x80 | (c & 0x3F)); }
    else if (c < 0x10000) { o += char(0xE0 | (c >> 12)); o += char(0x80 | ((c >> 6) & 0x3F)); o += char(0x80 | (c & 0x3F)); }
    else { o += char(0xF0 | (c >> 18)); o += char(0x80 | ((c >> 12) & 0x3F)); o += char(0x80 | ((c >> 6) & 0x3F)); o += char(0x80 | (c & 0x3F)); }
}

std::string cp1252_to_utf8(const std::string& s) {
    static const uint16_t hi[32] = {0x20AC, 0xFFFD, 0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021, 0x02C6, 0x2030, 0x0160, 0x2039, 0x0152, 0xFFFD, 0x017D, 0xFFFD,
                                    0xFFFD, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014, 0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0xFFFD, 0x017E, 0x0178};
    std::string o;
    for (unsigned char c : s) put_utf8(o, c >= 0x80 && c < 0xA0 ? hi[c - 0x80] : c);
    return o;
}

int hexval(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

// "\U+XXXX" (UTF-16 code units, surrogate pairs joined) and "\M+1XXXX" (CP932 bytes) escapes.
std::string unescape(const std::string& s) {
    if (s.find('\\') == std::string::npos) return s;
    std::string o;
    for (size_t i = 0; i < s.size(); i++) {
        if (s[i] == '\\' && i + 6 < s.size() + 0 && (s[i + 1] == 'U' || s[i + 1] == 'u') && s[i + 2] == '+') {
            if (i + 7 <= s.size()) {
                uint32_t v = 0;
                bool ok = true;
                for (int k = 0; k < 4; k++) { int h = hexval(s[i + 3 + k]); if (h < 0) ok = false; else v = v * 16 + uint32_t(h); }
                if (ok) {
                    i += 6;
                    if (v >= 0xD800 && v < 0xDC00 && i + 7 < s.size() && s[i + 1] == '\\' && (s[i + 2] == 'U' || s[i + 2] == 'u') && s[i + 3] == '+') {
                        uint32_t w = 0;
                        bool ok2 = true;
                        for (int k = 0; k < 4; k++) { int h = hexval(s[i + 4 + k]); if (h < 0) ok2 = false; else w = w * 16 + uint32_t(h); }
                        if (ok2 && w >= 0xDC00 && w < 0xE000) { v = 0x10000 + ((v - 0xD800) << 10) + (w - 0xDC00); i += 7; }
                    }
                    put_utf8(o, v);
                    continue;
                }
            }
        }
        if (s[i] == '\\' && i + 8 <= s.size() && (s[i + 1] == 'M' || s[i + 1] == 'm') && s[i + 2] == '+' && s[i + 3] == '1') {
            int h[4];
            bool ok = true;
            for (int k = 0; k < 4; k++) { h[k] = hexval(s[i + 4 + k]); ok &= h[k] >= 0; }
            if (ok) {
                std::string b;
                b += char(h[0] * 16 + h[1]);
                b += char(h[2] * 16 + h[3]);
                o += sjis_to_utf8(b);
                i += 7;
                continue;
            }
        }
        o += s[i];
    }
    return o;
}

class Parser {
public:
    explicit Parser(const std::vector<uint8_t>& d) : d_(d) {}
    // Next group; false at the end of the data.
    bool next(Pair& p) {
        std::string c;
        if (!line(c)) return false;
        size_t a = c.find_first_not_of(" \t");
        if (a == std::string::npos) {
            if (!line(c)) return false;  // tolerate one empty line
            a = c.find_first_not_of(" \t");
            if (a == std::string::npos) throw std::runtime_error("empty group code at line " + std::to_string(lineno_));
        }
        char* end = nullptr;
        long code = std::strtol(c.c_str() + a, &end, 10);
        if (end == c.c_str() + a) throw std::runtime_error("bad group code '" + c.substr(0, 20) + "' at line " + std::to_string(lineno_));
        p.code = int(code);
        if (!line(p.v)) throw std::runtime_error("missing value at end of file");
        return true;
    }
    size_t lineno() const { return lineno_; }

private:
    const std::vector<uint8_t>& d_;
    size_t pos_ = 0, lineno_ = 0;
    bool line(std::string& s) {
        if (pos_ >= d_.size()) return false;
        size_t e = pos_;
        while (e < d_.size() && d_[e] != '\n') e++;
        size_t n = e - pos_;
        if (n && d_[pos_ + n - 1] == '\r') n--;
        s.assign(reinterpret_cast<const char*>(d_.data() + pos_), n);
        pos_ = e < d_.size() ? e + 1 : e;
        lineno_++;
        return true;
    }
};

// Reads the records of a section (up to ENDSEC).
std::vector<Record> records(Parser& ps, Pair& p) {
    std::vector<Record> out;
    // p holds the first group after "2 <section name>"
    while (true) {
        if (p.code == 0) {
            if (p.v == "ENDSEC" || p.v == "EOF") return out;
            Record r;
            r.type = p.v;
            r.line = ps.lineno();
            while (ps.next(p)) {
                if (p.code == 0) break;
                r.g.push_back(p);
            }
            out.push_back(std::move(r));
            if (p.code != 0) return out;  // end of data
        } else if (!ps.next(p)) return out;
    }
}

// Attaches VERTEX / ATTRIB records to their POLYLINE / INSERT.
std::vector<Record> group_entities(std::vector<Record>&& rs, size_t& i, const std::string& stop) {
    std::vector<Record> out;
    for (; i < rs.size(); i++) {
        Record& r = rs[i];
        if (!stop.empty() && r.type == stop) return out;
        if (r.type == "SEQEND") continue;  // stray
        if (r.type == "POLYLINE" || (r.type == "INSERT" && r.integer(66) == 1)) {
            const char* child = r.type == "POLYLINE" ? "VERTEX" : "ATTRIB";
            Record parent = std::move(r);
            while (i + 1 < rs.size() && rs[i + 1].type == child) parent.sub.push_back(std::move(rs[++i]));
            if (i + 1 < rs.size() && rs[i + 1].type == "SEQEND") i++;
            out.push_back(std::move(parent));
            continue;
        }
        out.push_back(std::move(r));
    }
    return out;
}

}  // namespace

std::string Document::text(const std::string& raw) const {
    std::string s;
    switch (encoding) {
        case Utf8: s = raw; break;
        case Cp932: s = sjis_to_utf8(raw); break;
        case Cp1252: s = cp1252_to_utf8(raw); break;
    }
    return unescape(s);
}

const Layer* Document::layer(const std::string& name) const {
    std::string u = upper(name);
    for (const Layer& l : layers)
        if (upper(l.name) == u) return &l;
    return nullptr;
}

Document read(const std::vector<uint8_t>& data, const std::string& force) {
    Document doc;
    static const char kBinary[] = "AutoCAD Binary DXF";
    if (data.size() >= sizeof kBinary - 1 && std::memcmp(data.data(), kBinary, sizeof kBinary - 1) == 0)
        throw std::runtime_error("binary DXF is not supported (save as ASCII DXF)");
    Parser ps(data);
    Pair p;
    std::map<std::string, std::vector<Record>> sections;
    bool any = false;
    while (ps.next(p)) {
        if (p.code == 0 && p.v == "EOF") break;
        if (p.code == 0 && p.v == "SECTION") {
            any = true;
            if (!ps.next(p) || p.code != 2) throw std::runtime_error("SECTION without a name at line " + std::to_string(ps.lineno()));
            std::string name = p.v;
            if (!ps.next(p)) break;
            if (name == "HEADER") {
                // $VARIABLE groups up to ENDSEC
                std::string var;
                while (true) {
                    if (p.code == 0 && p.v == "ENDSEC") break;
                    if (p.code == 9) { var = p.v; doc.header[var].type = var; }
                    else if (!var.empty()) doc.header[var].g.push_back(p);
                    if (!ps.next(p)) break;
                }
                continue;
            }
            auto rs = records(ps, p);
            auto& dst = sections[name];
            for (auto& r : rs) dst.push_back(std::move(r));
        }
    }
    if (!any) throw std::runtime_error("not an ASCII DXF file (no SECTION)");

    // encoding
    auto hv = [&](const char* name, int code) -> std::string {
        auto it = doc.header.find(name);
        return it == doc.header.end() ? "" : it->second.str(code);
    };
    doc.acadver = hv("$ACADVER", 1);
    doc.codepage = upper(hv("$DWGCODEPAGE", 3));
    doc.insunits = std::atoi(hv("$INSUNITS", 70).c_str());
    if (force == "utf8") doc.encoding = Document::Utf8;
    else if (force == "cp932") doc.encoding = Document::Cp932;
    else if (force == "cp1252") doc.encoding = Document::Cp1252;
    else if (!force.empty()) throw std::runtime_error("unknown encoding " + force);
    else if (doc.acadver >= "AC1021") doc.encoding = Document::Utf8;
    else if (doc.codepage.empty() || doc.codepage == "ANSI_932" || doc.codepage == "DOS932") doc.encoding = Document::Cp932;
    else if (doc.codepage == "ANSI_1252" || doc.codepage == "ANSI_1250" || doc.codepage == "ANSI_1257" || doc.codepage == "DOS850" || doc.codepage == "DOS437")
        doc.encoding = Document::Cp1252;
    else {
        doc.encoding = Document::Cp932;
        doc.warnings.push_back("code page " + doc.codepage + " not supported, read as Shift_JIS");
    }

    // TABLES
    for (const Record& r : sections["TABLES"]) {
        if (r.type == "LAYER") {
            Layer l;
            l.name = doc.text(r.str(2));
            l.color = int(r.integer(62, 7));
            if (r.has(420)) { l.has_rgb = true; l.rgb = uint32_t(r.integer(420)) & 0xFFFFFF; }
            l.ltype = doc.text(r.str(6, "CONTINUOUS"));
            l.lineweight = int(r.integer(370, -3));
            l.flags = int(r.integer(70));
            if (!doc.layer(l.name)) doc.layers.push_back(l);
        } else if (r.type == "LTYPE") {
            Ltype t;
            t.name = doc.text(r.str(2));
            for (const Pair& q : r.g)
                if (q.code == 49) t.pattern.push_back(std::strtod(q.v.c_str(), nullptr));
            doc.ltypes[upper(t.name)] = t;
        } else if (r.type == "STYLE") {
            Style s;
            s.name = doc.text(r.str(2));
            s.font = doc.text(r.str(3));
            s.bigfont = doc.text(r.str(4));
            s.flags = int(r.integer(70));
            s.width = r.num(41, 1);
            bool acad = false;
            for (const Pair& q : r.g) {
                if (q.code == 1001) acad = q.v == "ACAD";
                else if (q.code == 1000 && acad && s.family.empty()) s.family = doc.text(q.v);
            }
            doc.styles[upper(s.name)] = s;
        }
    }
    // BLOCKS
    {
        auto& rs = sections["BLOCKS"];
        for (size_t i = 0; i < rs.size(); i++) {
            if (rs[i].type != "BLOCK") continue;
            Block b;
            b.name = doc.text(rs[i].str(2));
            b.bx = rs[i].num(10);
            b.by = rs[i].num(20);
            b.flags = int(rs[i].integer(70));
            i++;
            b.ents = group_entities(std::move(rs), i, "ENDBLK");
            std::string key = upper(b.name);
            if (!doc.blocks.count(key)) doc.blocks[key] = std::move(b);
        }
    }
    // ENTITIES
    {
        size_t i = 0;
        doc.entities = group_entities(std::move(sections["ENTITIES"]), i, "");
    }
    // OBJECTS: image file names
    for (const Record& r : sections["OBJECTS"])
        if (r.type == "IMAGEDEF") doc.imagedefs[upper(r.str(5))] = doc.text(r.str(1));
    return doc;
}

}  // namespace dxf
}  // namespace jww
