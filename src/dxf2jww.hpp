// jww-tools: DXF -> Jw_cad conversion (dxf2jww)
// SPDX-License-Identifier: MIT
#pragma once
#include "dxf.hpp"
#include "jww.hpp"

#include <map>
#include <string>
#include <vector>

namespace jww {

struct Dxf2JwwOptions {
    std::string format = "jww";  // "jww" or "jws" (symbol)
    double scale = 0;            // layer group scale 1/N (0: the smallest usual scale that puts the drawing on the sheet)
    uint32_t paper = 3;          // 図面サイズ code (0..4 = A0..A4, 8..11 = 2A..5A)
    bool center = false;         // the DXF origin is the centre of the sheet (inverse of jww2dxf --center)
    bool fit = false;            // move the drawing to the centre of the sheet (not the inverse of jww2dxf)
    bool explode = false;        // expand INSERTs instead of making Jw_cad blocks
    double text_factor = 1;      // Jw_cad character height = DXF text height / factor (jww2dxf --text-factor)
    double spline_tol = 0.01;    // splines (and elliptic hatch edges): chord error in paper millimetres
    enum Colors { Pens, Sxf } colors = Pens;  // ACI 10..255 / true colours: nearest pen 1..9, or SXF extended colours
    enum Layers { Auto, Order, JwNames } layers = Auto;
    std::string encoding;        // "" = from the DXF ($ACADVER, $DWGCODEPAGE); "utf8", "cp932", "cp1252"
    double unit = 0;             // millimetres per drawing unit (0: from $INSUNITS, mm when unset)
    bool setting_texts = true;   // append Jw_cad 10's six setting texts
    bool dims = true;            // linear DIMENSIONs as Jw_cad dimension figures (false: lines and text)
};

struct Dxf2JwwReport {
    double scale = 1;                        // the layer group scale used (1/N)
    double unit = 1;                         // millimetres per DXF unit
    size_t figures = 0;                      // top-level figures written
    size_t blocks = 0;                       // block definitions written
    size_t layers = 0;                       // DXF layers mapped
    std::map<std::string, size_t> converted; // DXF entity type -> count
    std::map<std::string, size_t> skipped;   // DXF entity type (and reason) -> count
    std::vector<std::string> notes;          // things to tell the user
};

Drawing dxf_to_jww(const dxf::Document& doc, const Dxf2JwwOptions& opt, Dxf2JwwReport& rep);

// Jw_cad pen colour (1..9) nearest to an ACI colour / an RGB colour (0xRRGGBB).
int pen_for_aci(int aci);
int pen_for_rgb(uint32_t rgb);
// Jw_cad line type (1..9, 11..19) for a DXF line type name and pattern.
int jw_line_style(const std::string& name, const std::vector<double>& pattern);

}  // namespace jww
