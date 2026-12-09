// jww-tools: reader for Jw_cad drawings (.jww / .jws)
// SPDX-License-Identifier: MIT
#pragma once
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>
#include <map>

namespace jww {

// Common attributes of every Jw_cad figure (CData).
struct Base {
    uint32_t group = 0;     // 曲線属性番号
    uint8_t pen_style = 1;  // 線種番号 (1..9 standard, 11..15 random, 16..19 double-length, 31.. SXF)
    uint16_t pen_color = 1; // 線色番号 (1..9, 100+ SXF extended)
    uint16_t pen_width = 0; // 線幅 (Ver.3.51+)
    uint16_t layer = 0;     // レイヤ番号 0..15
    uint16_t glayer = 0;    // レイヤグループ番号 0..15
    uint16_t flag = 0;      // 属性フラグ
};

struct Pt { double x = 0, y = 0; };

enum class Kind { Line, Arc, Point, Text, Solid, Block, Dim };

struct Entity {
    Kind kind = Kind::Line;
    Base b;
    // Line: p[0]-p[1]
    // Arc: p[0]=center, r, start, sweep, tilt (radians), flat, full
    // Point: p[0], temporary, code, angle, scale
    // Text: p[0]=start, p[1]=end, text_type, size_x, size_y, spacing, angle (deg), font, str
    // Solid: p[0..3] = the corners in drawing order (stored as m_start, m_end, m_DPoint2, m_DPoint3);
    //        color (RGB, when pen_color==10)
    //        pen_style>=101: arc solid; p[0]=center, p[1]=(r, flat), p[2]=(tilt, start), p[3]=(sweep, kind)
    // Block: p[0]=base point, sx, sy, angle (rad), number
    // Dim: sub[0]=line, sub[1]=text, sxf_mode, sub[2..3]=aux lines, sub[4..7]=points
    Pt p[4];
    double r = 0, start = 0, sweep = 0, tilt = 0, flat = 1;
    bool full = false;
    bool temporary = false;
    uint32_t code = 0;
    double angle = 0, scale = 0;
    uint32_t text_type = 0;
    double size_x = 0, size_y = 0, spacing = 0;
    std::string font, str;  // UTF-8
    uint32_t color = 0;
    double sx = 1, sy = 1;
    uint32_t number = 0;
    uint16_t sxf_mode = 0;
    std::vector<Entity> sub;
};

struct BlockDef {
    Base b;
    uint32_t number = 0;
    bool referenced = false;
    uint32_t time = 0;
    std::string name;      // UTF-8, "@@SfigorgFlag@@n" suffix removed
    int sfig_flag = 0;     // 複合図形種別 (Ver.4.10+): 1..4, 0 = none
    std::string sfig_suffix;  // the removed suffix as it was ("@@SfigorgFlag@@1"); written back after name
    std::vector<Entity> ents;
};

struct Image {
    std::string name;
    std::vector<uint8_t> data;
};

struct Layer {
    uint32_t state = 2, protect = 0;
    std::string name;
};
struct LayerGroup {
    uint32_t state = 2, write_layer = 0, protect = 0;
    double scale = 1;
    std::string name;
    Layer layers[16];
};

struct PenDef { uint32_t color = 0, width = 1, prt_color = 0, prt_width = 1; double prt_point_r = 0; std::string name; };
// Line type: for the random lines 11..15, unit_dot is the screen amplitude and prt_rand_wide the printer amplitude.
struct LineTypeDef { uint32_t pattern = 0, unit_dot = 0, pitch = 0, prt_pitch = 0, prt_rand_wide = 0; std::string name; uint32_t segments = 0; double seg[10] = {0}; };

// Header fields of a .jww that the conversions do not use, kept so that a drawing can be written
// back unchanged. Names follow "Jw_cadのデータ形式" (member names in brackets); file order.
struct HeaderData {
    uint32_t dummy1[14] = {};            // ダミー
    uint32_t sunpou[5] = {};             // 寸法関係の設定 [m_lnSunpou1..5]
    uint32_t dummy2 = 0;                 // ダミー
    // (線描画の最大幅: Drawing::max_draw_width)
    double prt_origin_x = 0, prt_origin_y = 0;  // プリンタ出力範囲の原点 [m_DPPrtGenten]
    double prt_scale = 1;                // プリンタ出力倍率 [m_dPrtBairitsu]
    uint32_t prt_set = 0;                // プリンタ90°回転出力、基準点位置 [m_nPrtSet]
    uint32_t memori_mode = 0;            // 目盛設定モード [m_nMemoriMode]
    double memori_min_dot = 0;           // 目盛表示最小間隔ドット
    double memori_x = 0, memori_y = 0;   // 目盛表示間隔
    double memori_ref_x = 0, memori_ref_y = 0;  // 目盛基準点
    // (レイヤ名・レイヤグループ名: Drawing::groups)
    double kage_level = 0, kage_lat = 0; // 日影: 測定面高さ, 緯度
    uint32_t kage_9_15 = 0;              // 9～15の測定の指定
    double kabe_kage_level = 0;          // 壁面日影測定面高さ
    double tenku_level = 0, tenku_r2 = 0;  // 天空図: 測定面高さ, 半径×2 (Ver.3.00+)
    uint32_t mm_3d = 0;                  // 2.5Dの計算単位
    double view_scale = 1, view_x = 0, view_y = 0;     // 保存時の画面倍率、原点
    double range_scale = 1, range_x = 0, range_y = 0;  // 範囲記憶倍率と基準点
    double jump_scale[9] = {}, jump_x[9] = {}, jump_y[9] = {};  // マークジャンプ 1..8 (1..4 before Ver.3.00)
    uint32_t jump_glayer[9] = {};        // マークジャンプのレイヤグループ (Ver.3.00+)
    double moji_dm[6] = {};              // 文字の描画状態: dDm11, dDm12, dDm13, dDm21, dDm22, m_dMojiBG (Ver.3.00+)
    uint32_t moji_lndm1 = 0, moji_bg = 0; // lnDm1, m_nMojiBG
    double fukusen[10] = {};             // 複線間隔
    double ryougawa_tome = 0;            // 両側複線の留線出の寸法
    // (pens 0..9, line types 2..19: Drawing::pens, Drawing::ltypes)
    uint32_t draw_gamen_ten = 0, draw_prt_ten = 0, bitmap_first = 0, gyaku_draw = 0, gyaku_search = 0,
             color_print = 0, lay_jun_print = 0, col_jun_print = 0, prt_renzoku = 0, prt_kyoutsuu_gray = 0;
    // (プリンタ出力時に表示のみレイヤは出力しない: Drawing::prt_disp_only)
    uint32_t draw_time = 0, eye_init = 0, eye_h[3] = {};   // Ver.2.23+
    double eye_z1 = 0, eye_y1 = 0, eye_z2 = 0, eye_y2 = 0, eye_v3 = 0;
    double sen_nagasa = 0, box_x = 0, box_y = 0, en_hankei = 0;  // Ver.2.25+
    uint32_t solid_ninni = 0;            // ソリッドを任意色で書くフラグ (Ver.2.30+; 既定値: Drawing::solid_color_default)
    // (SXF pens/line types, 文字種1..10: Drawing)
    double moji_size_x = 0, moji_size_y = 0, moji_kankaku = 0;  // 書込み文字
    uint32_t moji_color = 0, moji_shu = 0;
    double moji_seiri_gyoukan = 0, moji_seiri_suu = 0;  // 文字位置整理
    uint32_t moji_zure_on = 0;           // 文字基準点のずれ位置使用
    double moji_zure_x[3] = {}, moji_zure_y[3] = {};
};

// A string whose bytes in the file are not what the writer would produce from its UTF-8 value
// (e.g. CP932 codes with no Unicode mapping, NEC/IBM duplicates, a non-minimal length prefix,
// an ANSI string in a Unicode file). index = position among all strings of the file.
struct RawString { size_t index = 0; std::string utf8; std::vector<uint8_t> bytes; };

constexpr uint32_t kNoPaper = 0xFFFFFFFF;  // symbols (.jws) have no sheet

struct Drawing {
    std::string format;   // "jww" or "jws"
    uint32_t version = 0;
    std::string memo;
    uint32_t paper = 0;   // 図面サイズ code
    uint32_t write_glayer = 0;
    LayerGroup groups[16];
    bool header_complete = false;   // header parsed field by field up to the figure list
    bool list_found_by_scan = false;
    std::map<int, PenDef> pens;     // 0..9, 100..356
    std::map<int, LineTypeDef> ltypes; // 2..9, 11..15, 16..19, 30..62
    uint32_t solid_color_default = 0;
    int32_t max_draw_width = 0;     // <= -101: pen widths are in 1/100 mm
    uint32_t prt_disp_only = 0;
    double moji_x[11] = {0}, moji_y[11] = {0}, moji_d[11] = {0};
    uint32_t moji_col[11] = {0};
    std::vector<Entity> ents;
    std::vector<BlockDef> blocks;
    std::vector<Image> images;
    std::vector<std::string> warnings;
    bool unicode_strings = false;

    // ---- kept for writing the drawing back (jww_write.cpp) ----
    HeaderData hd;
    Pt jws_origin;                       // .jws: insertion origin
    double jws_extent[4] = {0, 0, 0, 0}; // .jws: min x, min y, max x, max y of the figures and the origin
    std::vector<uint8_t> jws_head;       // .jws: the 452 header bytes as read (version, origin, scales and extent are taken from the fields)
    std::vector<uint8_t> raw_header;     // header bytes after the version when the layout was not recognised (list_found_by_scan)
    std::vector<std::pair<std::string, uint16_t>> classes;  // figure classes in order of first appearance, with their schema number
    std::vector<RawString> raw_strings;  // strings to write back byte for byte (sorted by index)
    bool image_count = false;            // Ver.7.00+: the embedded image count is present (even when 0)
    std::vector<uint8_t> trailing;       // bytes after the last part that was read
    std::vector<std::string> unwritable; // what the writer cannot reproduce exactly (empty for every drawing seen so far)
};

// ---- writing (jww_write.cpp) ----
// Serialises a drawing to .jww/.jws bytes (CArchive rules of the format description). A drawing read
// by read_file() is written back byte for byte. Throws std::runtime_error when it cannot be written
// (e.g. a figure list that was not read to the end).
std::vector<uint8_t> write_buffer(const Drawing& dw);
void write_file(const std::string& path, const Drawing& dw);
// A new empty drawing as Jw_cad 10 writes it: data version 700, Unicode strings, A3, all layer
// groups at 1/1, write group 0 (src/jww_defaults.inc says where each value comes from).
// format "jws": an empty symbol (no header; origin (0,0); call update_jws_extent before writing).
Drawing new_drawing(const std::string& format = "jww");
// .jws: sets jws_extent from the figures (Jw_cad: the box around the figures and the origin).
void update_jws_extent(Drawing& dw);
// Appends the six setting texts ("Printer_Orientation = 0", ... at (0,-1000), pen 9) that Jw_cad 10
// writes at the end of every drawing it saves.
void append_setting_texts(Drawing& dw);
// Adds a block definition and returns its number (1 + the largest number in use).
uint32_t add_block(Drawing& dw, BlockDef bd);

// Reads a .jww/.jws file. Throws std::runtime_error on fatal errors; recoverable problems go to warnings.
Drawing read_file(const std::string& path);
Drawing read_buffer(const std::vector<uint8_t>& data);

// Encoding helpers
std::string sjis_to_utf8(const std::string& s);
std::string utf8_to_sjis(const std::string& s, bool* lossy = nullptr);
std::string utf16_to_utf8(const std::u16string& s);
// UTF-8 (also lone surrogates as produced by utf16_to_utf8) -> UTF-16.
std::u16string utf8_to_utf16(const std::string& s);
// UTF-8 -> CP932 for Jw_cad strings: characters CP932 lacks become '?' (as Windows does).
std::string utf8_to_cp932(const std::string& s, bool* lossy = nullptr);

// fopen() for UTF-8 paths (uses _wfopen on Windows).
std::FILE* u8fopen(const std::string& path, const char* mode);

// Paper size in mm (width, height) for a 図面サイズ code.
Pt paper_size(uint32_t code);

}  // namespace jww
