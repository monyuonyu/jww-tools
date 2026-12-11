// dxf2jww: convert DXF drawings to Jw_cad (.jww / .jws)
// SPDX-License-Identifier: MIT
#include "dxf2jww.hpp"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#ifndef JWW_TOOLS_VERSION
#define JWW_TOOLS_VERSION "0.2.0"
#endif

static void usage() {
    std::fputs(
        "dxf2jww " JWW_TOOLS_VERSION " - convert DXF drawings to Jw_cad (.jww)\n"
        "usage: dxf2jww [options] input.dxf [output.jww|output.jws]\n"
        "  -o FILE          output file (default: input with .jww; .jws writes a symbol)\n"
        "  --scale N        layer group scale 1/N (also '1/N'); default: the smallest usual\n"
        "                   scale that puts the drawing on the sheet\n"
        "  --paper SIZE     A0..A4, 2A..5A (default A3)\n"
        "  --center         the DXF origin is the centre of the sheet (inverse of jww2dxf --center);\n"
        "                   default: the lower-left corner (inverse of jww2dxf)\n"
        "  --fit            move the drawing to the centre of the sheet\n"
        "  --explode        expand blocks (INSERT) instead of making Jw_cad blocks\n"
        "  --text-factor F  Jw_cad character height = DXF text height / F (default 1;\n"
        "                   0.83 undoes Jw_cad's own DXF export)\n"
        "  --spline-tol MM  splines and curved hatch edges: chord error on paper (default 0.01)\n"
        "  --explode-dims   linear dimensions as lines and text (default: Jw_cad\n"
        "                   dimension figures)\n"
        "  --sxf-colors     colours other than ACI 1..9 as SXF extended colours (exact RGB)\n"
        "                   instead of the nearest of Jw_cad's pens 1..9\n"
        "  --layers MODE    auto (default) | order (DXF layers in order of first use) |\n"
        "                   jw (names written by jww2dxf, '0A_...', back to group 0 layer A)\n"
        "  --encoding E     utf8 | cp932 | cp1252 (default: from $ACADVER / $DWGCODEPAGE)\n"
        "  --unit MM        millimetres per drawing unit (default: from $INSUNITS, else 1)\n"
        "  --no-settings    do not append Jw_cad's setting texts (Printer_Orientation = 0, ...)\n"
        "  -q               quiet (no summary)\n"
        "  --version\n",
        stderr);
}

#ifdef _WIN32
#include <windows.h>
#include <shellapi.h>
#endif

static bool paper_code(std::string s, uint32_t& code) {
    for (char& c : s) if (c >= 'a' && c <= 'z') c = char(c - 32);
    static const struct { const char* n; uint32_t c; } t[] = {{"A0", 0}, {"A1", 1}, {"A2", 2}, {"A3", 3}, {"A4", 4},
                                                              {"2A", 8}, {"3A", 9}, {"4A", 10}, {"5A", 11}};
    for (auto& p : t)
        if (s == p.n) { code = p.c; return true; }
    return false;
}

int main(int argc, char** argv) {
#ifdef _WIN32
    std::vector<std::string> u8args;
    std::vector<char*> u8argv;
    {
        int wargc = 0;
        LPWSTR* wargv = CommandLineToArgvW(GetCommandLineW(), &wargc);
        if (wargv) {
            for (int i = 0; i < wargc; i++) {
                int n = WideCharToMultiByte(CP_UTF8, 0, wargv[i], -1, nullptr, 0, nullptr, nullptr);
                std::string s(n > 0 ? n - 1 : 0, '\0');
                if (n > 1) WideCharToMultiByte(CP_UTF8, 0, wargv[i], -1, &s[0], n, nullptr, nullptr);
                u8args.push_back(s);
            }
            LocalFree(wargv);
            for (auto& s : u8args) u8argv.push_back(&s[0]);
            argc = int(u8argv.size());
            argv = u8argv.data();
        }
    }
#endif
    std::string in, out;
    bool quiet = false;
    jww::Dxf2JwwOptions opt;
    for (int i = 1; i < argc; i++) {
        const char* a = argv[i];
        auto need = [&](const char* name) -> const char* {
            if (i + 1 >= argc) { std::fprintf(stderr, "dxf2jww: %s needs a value\n", name); std::exit(2); }
            return argv[++i];
        };
        if (!std::strcmp(a, "-o")) out = need(a);
        else if (!std::strcmp(a, "--scale")) {
            std::string v = need(a);
            if (v.rfind("1/", 0) == 0) v = v.substr(2);
            opt.scale = std::atof(v.c_str());
            if (!(opt.scale > 0)) { std::fprintf(stderr, "dxf2jww: --scale needs a positive number\n"); return 2; }
        } else if (!std::strcmp(a, "--paper")) {
            if (!paper_code(need(a), opt.paper)) { std::fprintf(stderr, "dxf2jww: unknown paper size %s\n", argv[i]); return 2; }
        } else if (!std::strcmp(a, "--center")) opt.center = true;
        else if (!std::strcmp(a, "--fit")) opt.fit = true;
        else if (!std::strcmp(a, "--explode")) opt.explode = true;
        else if (!std::strcmp(a, "--text-factor")) {
            opt.text_factor = std::atof(need(a));
            if (!(opt.text_factor > 0)) { std::fprintf(stderr, "dxf2jww: --text-factor needs a positive number\n"); return 2; }
        } else if (!std::strcmp(a, "--spline-tol")) {
            opt.spline_tol = std::atof(need(a));
            if (!(opt.spline_tol > 0)) { std::fprintf(stderr, "dxf2jww: --spline-tol needs a positive number\n"); return 2; }
        } else if (!std::strcmp(a, "--explode-dims")) opt.dims = false;
        else if (!std::strcmp(a, "--sxf-colors")) opt.colors = jww::Dxf2JwwOptions::Sxf;
        else if (!std::strcmp(a, "--layers")) {
            std::string v = need(a);
            if (v == "auto") opt.layers = jww::Dxf2JwwOptions::Auto;
            else if (v == "order") opt.layers = jww::Dxf2JwwOptions::Order;
            else if (v == "jw") opt.layers = jww::Dxf2JwwOptions::JwNames;
            else { std::fprintf(stderr, "dxf2jww: --layers auto|order|jw\n"); return 2; }
        } else if (!std::strcmp(a, "--encoding")) {
            opt.encoding = need(a);
            if (opt.encoding != "utf8" && opt.encoding != "cp932" && opt.encoding != "cp1252") { std::fprintf(stderr, "dxf2jww: --encoding utf8|cp932|cp1252\n"); return 2; }
        } else if (!std::strcmp(a, "--unit")) {
            opt.unit = std::atof(need(a));
            if (!(opt.unit > 0)) { std::fprintf(stderr, "dxf2jww: --unit needs a positive number\n"); return 2; }
        } else if (!std::strcmp(a, "--no-settings")) opt.setting_texts = false;
        else if (!std::strcmp(a, "-q")) quiet = true;
        else if (!std::strcmp(a, "--version")) { std::puts("dxf2jww " JWW_TOOLS_VERSION); return 0; }
        else if (!std::strcmp(a, "-h") || !std::strcmp(a, "--help")) { usage(); return 0; }
        else if (a[0] == '-' && a[1]) { std::fprintf(stderr, "dxf2jww: unknown option %s\n", a); usage(); return 2; }
        else if (in.empty()) in = a;
        else if (out.empty()) out = a;
        else { usage(); return 2; }
    }
    if (in.empty()) { usage(); return 2; }
    if (out.empty()) {
        out = in;
        auto dot = out.find_last_of('.');
        auto sl = out.find_last_of("/\\");
        if (dot != std::string::npos && (sl == std::string::npos || dot > sl)) out.erase(dot);
        out += ".jww";
    }
    {
        std::string ext = out.size() >= 4 ? out.substr(out.size() - 4) : "";
        for (char& c : ext) if (c >= 'A' && c <= 'Z') c = char(c + 32);
        if (ext == ".jws") opt.format = "jws";
    }
    std::vector<uint8_t> data;
    {
        std::FILE* f = jww::u8fopen(in, "rb");
        if (!f) { std::fprintf(stderr, "dxf2jww: cannot open %s\n", in.c_str()); return 1; }
        uint8_t buf[65536];
        size_t n;
        while ((n = std::fread(buf, 1, sizeof buf, f)) > 0) data.insert(data.end(), buf, buf + n);
        std::fclose(f);
    }
    jww::Dxf2JwwReport rep;
    jww::Drawing dw;
    try {
        jww::dxf::Document doc = jww::dxf::read(data, opt.encoding);
        if (!quiet)
            for (auto& w : doc.warnings) std::fprintf(stderr, "dxf2jww: %s: warning: %s\n", in.c_str(), w.c_str());
        dw = jww::dxf_to_jww(doc, opt, rep);
        jww::write_file(out, dw);
    } catch (const std::exception& e) {
        std::fprintf(stderr, "dxf2jww: %s: %s\n", in.c_str(), e.what());
        return 1;
    }
    if (!quiet) {
        std::fprintf(stderr, "dxf2jww: %s -> %s: scale 1/%g, %zu figures, %zu blocks, %zu layers\n", in.c_str(), out.c_str(), rep.scale,
                     rep.figures, rep.blocks, rep.layers);
        for (auto& n : rep.notes) std::fprintf(stderr, "dxf2jww: %s: note: %s\n", in.c_str(), n.c_str());
        if (!rep.skipped.empty()) {
            std::string s;
            for (auto& [k, v] : rep.skipped) s += (s.empty() ? "" : ", ") + k + " " + std::to_string(v);
            std::fprintf(stderr, "dxf2jww: %s: not converted: %s\n", in.c_str(), s.c_str());
        }
    }
    return 0;
}
