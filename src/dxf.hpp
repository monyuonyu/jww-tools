// jww-tools: a small reader for ASCII DXF files (R12 and R2000-R2018), for dxf2jww.
// SPDX-License-Identifier: MIT
#pragma once
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace jww {
namespace dxf {

struct Pair { int code; std::string v; };

// One entity (or table record): its group codes in file order. VERTEX / ATTRIB records that
// follow a POLYLINE / INSERT are kept in `sub`.
struct Record {
    std::string type;
    std::vector<Pair> g;
    std::vector<Record> sub;
    size_t line = 0;  // line number in the file (for messages)

    const std::string* find(int code) const;
    bool has(int code) const { return find(code) != nullptr; }
    std::string str(int code, const std::string& def = "") const;  // raw (not decoded)
    double num(int code, double def = 0) const;
    long integer(int code, long def = 0) const;
};

struct Layer {
    std::string name;      // UTF-8
    int color = 7;         // ACI; negative = off
    bool has_rgb = false;
    uint32_t rgb = 0;      // 0xRRGGBB
    std::string ltype;
    int lineweight = -3;   // 1/100 mm; -3 default
    int flags = 0;         // 1 frozen, 4 locked
};
struct Ltype {
    std::string name;
    std::vector<double> pattern;  // dash (>0), gap (<0), dot (0)
};
struct Style {
    std::string name, font, bigfont, family;  // family: the ACAD xdata font name (TrueType family)
    int flags = 0;                            // 4: vertical
    double width = 1;
};
struct Block {
    std::string name;
    double bx = 0, by = 0;
    int flags = 0;          // 1 anonymous, 4 xref, 32 xref overlay
    std::vector<Record> ents;
};

struct Document {
    std::string acadver;                     // e.g. "AC1015"
    std::string codepage;                    // $DWGCODEPAGE
    int insunits = 0;
    enum Encoding { Utf8, Cp932, Cp1252 } encoding = Cp932;
    std::map<std::string, Record> header;    // $VARIABLE -> its groups
    std::vector<Layer> layers;
    std::map<std::string, Ltype> ltypes;     // by upper-case name
    std::map<std::string, Style> styles;     // by upper-case name
    std::map<std::string, Block> blocks;     // by upper-case name
    std::vector<Record> entities;
    std::map<std::string, std::string> imagedefs;  // handle -> file name (UTF-8)
    std::vector<std::string> warnings;

    // Text of a group value in UTF-8 (file encoding, \U+XXXX and \M+nXXXX escapes).
    std::string text(const std::string& raw) const;
    const Layer* layer(const std::string& name_utf8) const;
};

// Throws std::runtime_error when the file is not an ASCII DXF.
// force_encoding: "" (from the file), "utf8", "cp932" or "cp1252".
Document read(const std::vector<uint8_t>& data, const std::string& force_encoding = "");

std::string upper(std::string s);

}  // namespace dxf
}  // namespace jww
