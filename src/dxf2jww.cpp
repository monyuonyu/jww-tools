// jww-tools: DXF -> Jw_cad conversion (dxf2jww)
// The coordinate mapping is the inverse of jww2dxf's default (the lower-left corner of the sheet is
// the DXF origin, every layer group at one scale), so that jww2dxf(dxf2jww(x)) reproduces x.
// SPDX-License-Identifier: MIT
#include "dxf2jww.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <functional>
#include <set>
#include <stdexcept>

namespace jww {

namespace {

constexpr double kPi = 3.14159265358979323846;
#include "aci_table.inc"

// ---- colours -----------------------------------------------------------
// Jw_cad pens 1..9 and the colours they stand for in DXF (jww2dxf writes pen n as ACI
// 4, 7, 3, 2, 6, 5, 4, 1, 9). Pen 7 (dark cyan on screen) has no ACI of its own.
struct PenRgb { int pen; uint32_t rgb; };
const PenRgb kPenRgb[] = {
    {1, 0x00FFFF}, {2, 0x000000}, {2, 0xFFFFFF}, {3, 0x00FF00}, {4, 0xFFFF00}, {5, 0xFF00FF},
    {6, 0x0000FF}, {7, 0x008080}, {8, 0xFF0000}, {9, 0x808080}, {9, 0xC0C0C0},
};

uint32_t colorref(uint32_t rgb) { return ((rgb >> 16) & 0xFF) | (rgb & 0xFF00) | ((rgb & 0xFF) << 16); }

struct Col {
    bool rgb = false;  // true: v is 0xRRGGBB; false: v is an ACI number
    uint32_t v = 7;
    uint32_t to_rgb() const { return rgb ? v : kAciRgb[v & 0xFF]; }
    bool operator<(const Col& o) const { return rgb != o.rgb ? rgb < o.rgb : v < o.v; }
};

// ---- geometry -------------------------------------------------------------
struct Aff {  // x' = a x + b y + tx, y' = c x + d y + ty
    double a = 1, b = 0, c = 0, d = 1, tx = 0, ty = 0;
    Pt ap(Pt p) const { return {a * p.x + b * p.y + tx, c * p.x + d * p.y + ty}; }
    Pt vec(Pt v) const { return {a * v.x + b * v.y, c * v.x + d * v.y}; }
    Aff operator*(const Aff& o) const {  // this after o
        Aff r;
        r.a = a * o.a + b * o.c; r.b = a * o.b + b * o.d;
        r.c = c * o.a + d * o.c; r.d = c * o.b + d * o.d;
        Pt t = ap({o.tx, o.ty});
        r.tx = t.x; r.ty = t.y;
        return r;
    }
    double det() const { return a * d - b * c; }
    static Aff scale(double s) { Aff r; r.a = r.d = s; return r; }
    static Aff move(double x, double y) { Aff r; r.tx = x; r.ty = y; return r; }
    static Aff rot(double t) { Aff r; r.a = std::cos(t); r.b = -std::sin(t); r.c = std::sin(t); r.d = std::cos(t); return r; }
};
struct V3 { double x, y, z; };
V3 cross(V3 a, V3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
V3 unit(V3 a) { double l = std::sqrt(a.x * a.x + a.y * a.y + a.z * a.z); return l > 0 ? V3{a.x / l, a.y / l, a.z / l} : V3{0, 0, 1}; }
double cross2(Pt a, Pt b) { return a.x * b.y - a.y * b.x; }
double dot2(Pt a, Pt b) { return a.x * b.x + a.y * b.y; }
double len2(Pt a) { return std::hypot(a.x, a.y); }
Pt sub(Pt a, Pt b) { return {a.x - b.x, a.y - b.y}; }

// Object coordinate system (arbitrary axis algorithm) projected on the XY plane; z = elevation.
Aff ocs(V3 n, double z) {
    n = unit(n);
    V3 ax = (std::fabs(n.x) < 1.0 / 64 && std::fabs(n.y) < 1.0 / 64) ? cross({0, 1, 0}, n) : cross({0, 0, 1}, n);
    ax = unit(ax);
    V3 ay = cross(n, ax);
    Aff r;
    r.a = ax.x; r.b = ay.x; r.c = ax.y; r.d = ay.y;
    r.tx = z * n.x; r.ty = z * n.y;
    return r;
}
V3 extrusion(const dxf::Record& r) { return {r.num(210, 0), r.num(220, 0), r.num(230, 1)}; }

double norm_angle(double a) {
    a = std::fmod(a, 2 * kPi);
    if (a < 0) a += 2 * kPi;
    if (a >= 2 * kPi) a = 0;
    return a;
}

std::string upper(const std::string& s) { return dxf::upper(s); }

// Points of an elliptic arc P(t) = c + u cos t + v sin t, chord error below tol.
std::vector<Pt> arc_points(Pt c, Pt u, Pt v, double t0, double t1, double tol, bool include_end = true) {
    double rmax = std::max(len2(u), len2(v));
    double step = rmax > tol ? 2 * std::acos(1 - tol / rmax) : kPi / 4;
    int n = std::max(1, std::min(4096, int(std::ceil(std::fabs(t1 - t0) / std::max(step, 1e-4)))));
    std::vector<Pt> pts;
    for (int i = 0; i <= n; i++) {
        if (i == n && !include_end) break;
        double t = t0 + (t1 - t0) * i / n;
        pts.push_back({c.x + u.x * std::cos(t) + v.x * std::sin(t), c.y + u.y * std::cos(t) + v.y * std::sin(t)});
    }
    return pts;
}

// ---- splines --------------------------------------------------------------
struct Nurbs {
    int p = 3;
    std::vector<double> k;   // knots
    std::vector<Pt> c;       // control points
    std::vector<double> w;   // weights (empty: all 1)
    Pt at(double t) const {
        int n = int(c.size());
        int s = p;
        while (s < n - 1 && t >= k[s + 1]) s++;
        std::vector<double> X(p + 1), Y(p + 1), W(p + 1);
        for (int j = 0; j <= p; j++) {
            int i = s - p + j;
            double ww = w.empty() ? 1 : w[i];
            X[j] = c[i].x * ww; Y[j] = c[i].y * ww; W[j] = ww;
        }
        for (int r = 1; r <= p; r++)
            for (int j = p; j >= r; j--) {
                int i = s - p + j;
                double den = k[i + p - r + 1] - k[i];
                double al = den != 0 ? (t - k[i]) / den : 0;
                X[j] = (1 - al) * X[j - 1] + al * X[j];
                Y[j] = (1 - al) * Y[j - 1] + al * Y[j];
                W[j] = (1 - al) * W[j - 1] + al * W[j];
            }
        return W[p] != 0 ? Pt{X[p] / W[p], Y[p] / W[p]} : Pt{X[p], Y[p]};
    }
};

double seg_dist(Pt p, Pt a, Pt b) {
    Pt d = sub(b, a);
    double l = dot2(d, d);
    double t = l > 0 ? std::max(0.0, std::min(1.0, dot2(sub(p, a), d) / l)) : 0;
    return len2(sub(p, {a.x + d.x * t, a.y + d.y * t}));
}

void refine(const std::function<Pt(double)>& f, double t0, Pt a, double t1, Pt b, double tol, int depth, std::vector<Pt>& out) {
    double tm = (t0 + t1) / 2;
    Pt m = f(tm);
    double q1 = t0 + (t1 - t0) / 4, q3 = t0 + 3 * (t1 - t0) / 4;
    double err = std::max({seg_dist(m, a, b), seg_dist(f(q1), a, b), seg_dist(f(q3), a, b)});
    if (depth < 18 && err > tol) {
        refine(f, t0, a, tm, m, tol, depth + 1, out);
        refine(f, tm, m, t1, b, tol, depth + 1, out);
    } else
        out.push_back(b);
}

// Polyline approximation of a curve f on [t0, t1] split at the given breaks.
std::vector<Pt> sample(const std::function<Pt(double)>& f, std::vector<double> breaks, double tol) {
    std::vector<Pt> out;
    if (breaks.size() < 2) return out;
    out.push_back(f(breaks[0]));
    for (size_t i = 0; i + 1 < breaks.size(); i++) {
        double a = breaks[i], b = breaks[i + 1];
        if (!(b > a)) continue;
        for (int q = 0; q < 4; q++) {  // at least 4 pieces per span (S-shaped spans)
            double t0 = a + (b - a) * q / 4, t1 = a + (b - a) * (q + 1) / 4;
            refine(f, t0, f(t0), t1, f(t1), tol, 0, out);
        }
    }
    return out;
}

// Natural cubic spline through points (chord-length parameter), for splines given by fit points only.
std::vector<Pt> interpolate(const std::vector<Pt>& p, double tol) {
    size_t n = p.size();
    if (n < 3) return p;
    std::vector<double> t(n, 0);
    for (size_t i = 1; i < n; i++) t[i] = t[i - 1] + std::max(1e-12, len2(sub(p[i], p[i - 1])));
    auto solve = [&](int axis) {
        std::vector<double> y(n), m(n, 0), a(n, 0), b(n, 0), c(n, 0), r(n, 0);
        for (size_t i = 0; i < n; i++) y[i] = axis ? p[i].y : p[i].x;
        for (size_t i = 1; i + 1 < n; i++) {
            double h0 = t[i] - t[i - 1], h1 = t[i + 1] - t[i];
            a[i] = h0; b[i] = 2 * (h0 + h1); c[i] = h1;
            r[i] = 6 * ((y[i + 1] - y[i]) / h1 - (y[i] - y[i - 1]) / h0);
        }
        // Thomas algorithm on 1..n-2 (natural ends: m0 = mn-1 = 0)
        for (size_t i = 2; i + 1 < n; i++) {
            double w = a[i] / b[i - 1];
            b[i] -= w * c[i - 1];
            r[i] -= w * r[i - 1];
        }
        for (size_t i = n - 2; i >= 1; i--) {
            m[i] = (r[i] - (i + 2 < n ? c[i] * m[i + 1] : 0)) / b[i];
            if (i == 1) break;
        }
        return std::make_pair(y, m);
    };
    auto X = solve(0), Y = solve(1);
    auto f = [&](double s) {
        size_t i = std::upper_bound(t.begin(), t.end(), s) - t.begin();
        if (i == 0) i = 1;
        if (i >= n) i = n - 1;
        double h = t[i] - t[i - 1], A = (t[i] - s) / h, B = (s - t[i - 1]) / h;
        auto ev = [&](const std::pair<std::vector<double>, std::vector<double>>& q) {
            return A * q.first[i - 1] + B * q.first[i] + ((A * A * A - A) * q.second[i - 1] + (B * B * B - B) * q.second[i]) * h * h / 6;
        };
        return Pt{ev(X), ev(Y)};
    };
    return sample(f, t, tol);
}

// ---- solids from polygons: trapezoids between the vertex heights (even-odd fill) ----
struct Quad { Pt p[4]; };
std::vector<Quad> trapezoids(const std::vector<std::vector<Pt>>& loops) {
    struct E { Pt a, b; };  // a.y < b.y
    std::vector<E> es;
    std::vector<double> ys;
    for (auto& L : loops) {
        for (size_t i = 0; i < L.size(); i++) {
            Pt a = L[i], b = L[(i + 1) % L.size()];
            if (!std::isfinite(a.x) || !std::isfinite(a.y) || !std::isfinite(b.x) || !std::isfinite(b.y)) continue;
            ys.push_back(a.y);
            if (a.y == b.y) continue;
            if (a.y > b.y) std::swap(a, b);
            es.push_back({a, b});
        }
    }
    std::sort(ys.begin(), ys.end());
    ys.erase(std::unique(ys.begin(), ys.end()), ys.end());
    std::vector<size_t> order(es.size());
    for (size_t i = 0; i < es.size(); i++) order[i] = i;
    std::sort(order.begin(), order.end(), [&](size_t x, size_t y) { return es[x].a.y < es[y].a.y; });
    auto xat = [&](const E& e, double y) {
        if (y <= e.a.y) return e.a.x;
        if (y >= e.b.y) return e.b.x;
        return e.a.x + (e.b.x - e.a.x) * (y - e.a.y) / (e.b.y - e.a.y);
    };
    struct Open { size_t l, r; double y0; };
    std::vector<Open> open;
    std::vector<Quad> out;
    auto close = [&](const Open& o, double y1) {
        const E &L = es[o.l], &R = es[o.r];
        Quad q;
        q.p[0] = {xat(L, o.y0), o.y0};
        q.p[1] = {xat(R, o.y0), o.y0};
        q.p[2] = {xat(R, y1), y1};
        q.p[3] = {xat(L, y1), y1};
        if (q.p[0].x == q.p[1].x && q.p[2].x == q.p[3].x) return;
        out.push_back(q);
    };
    std::vector<size_t> active;
    size_t next = 0;
    for (size_t s = 0; s + 1 < ys.size(); s++) {
        double y0 = ys[s], y1 = ys[s + 1], ym = (y0 + y1) / 2;
        while (next < order.size() && es[order[next]].a.y <= y0) active.push_back(order[next++]);
        active.erase(std::remove_if(active.begin(), active.end(), [&](size_t i) { return es[i].b.y <= y0; }), active.end());
        std::vector<std::pair<double, size_t>> xs;
        for (size_t i : active)
            if (es[i].a.y <= y0 && es[i].b.y >= y1) xs.push_back({xat(es[i], ym), i});
        std::sort(xs.begin(), xs.end());
        std::vector<Open> now;
        for (size_t k = 0; k + 1 < xs.size(); k += 2) {
            size_t l = xs[k].second, r = xs[k + 1].second;
            auto it = std::find_if(open.begin(), open.end(), [&](const Open& o) { return o.l == l && o.r == r; });
            if (it != open.end()) { now.push_back(*it); open.erase(it); }
            else now.push_back({l, r, y0});
        }
        for (auto& o : open) close(o, y0);
        open = now;
    }
    if (!ys.empty())
        for (auto& o : open) close(o, ys.back());
    return out;
}

// ---- line types ------------------------------------------------------------
int style_by_pattern(const std::vector<double>& pat) {
    int dashes = 0, dots = 0;
    double dash = 0, total = 0;
    for (double v : pat) {
        total += std::fabs(v);
        if (v > 0) {
            if (dashes == 0 || v > dash) dash = v;
            dashes++;
        } else if (v == 0) dots++;
    }
    if (dashes == 0 && dots == 0) return 1;
    // a short dash counts as a dot
    int longd = 0, shortd = dots;
    for (double v : pat)
        if (v > 0) { if (v >= dash * 0.5) longd++; else shortd++; }
    if (longd == 0) return 9;
    if (shortd == 0) {
        if (total > 0 && dash / total >= 0.7) return 4;
        return total <= 3 ? 2 : 3;
    }
    if (shortd == 1) return total <= 10 ? 5 : 6;
    return total <= 10 ? 7 : 8;
}

// ---- layer names written by jww2dxf: "<group><layer>[_name]" ----------------
bool jw_layer_name(const std::string& n, int& slot, std::string& rest) {
    auto hex = [](char c) { return (c >= '0' && c <= '9') ? c - '0' : (c >= 'A' && c <= 'F') ? c - 'A' + 10 : -1; };
    if (n.size() < 2) return false;
    int g = hex(n[0]), l = hex(n[1]);
    if (g < 0 || l < 0) return false;
    if (n.size() > 2 && n[2] != '_') return false;
    slot = g * 16 + l;
    rest = n.size() > 3 ? n.substr(3) : "";
    return true;
}

// ---- text helpers -------------------------------------------------------------
// TEXT control codes: %%c %%d %%p %%% %%nnn, %%u/%%o toggles; "^ " is a literal caret.
std::string text_codes(const std::string& s) {
    std::string o;
    for (size_t i = 0; i < s.size(); i++) {
        if (s[i] == '%' && i + 2 < s.size() && s[i + 1] == '%') {
            char c = s[i + 2];
            if (c == 'c' || c == 'C') { o += "φ"; i += 2; continue; }
            if (c == 'd' || c == 'D') { o += "°"; i += 2; continue; }
            if (c == 'p' || c == 'P') { o += "±"; i += 2; continue; }
            if (c == '%') { o += '%'; i += 2; continue; }
            if (c == 'u' || c == 'U' || c == 'o' || c == 'O' || c == 'k' || c == 'K') { i += 2; continue; }
            if (c >= '0' && c <= '9') {
                size_t j = i + 2;
                int v = 0;
                while (j < s.size() && j < i + 5 && s[j] >= '0' && s[j] <= '9') v = v * 10 + (s[j++] - '0');
                if (v > 0 && v < 128) o += char(v);
                i = j - 1;
                continue;
            }
        }
        if (s[i] == '^' && i + 1 < s.size()) {
            if (s[i + 1] == ' ') { o += '^'; i++; continue; }
            i++;  // ^I etc.: control characters, dropped
            continue;
        }
        o += s[i];
    }
    return o;
}

// MTEXT: the plain text of each paragraph (formatting codes removed).
std::vector<std::string> mtext_lines(const std::string& s) {
    std::vector<std::string> lines(1);
    for (size_t i = 0; i < s.size(); i++) {
        char c = s[i];
        if (c == '{' || c == '}') continue;
        if (c == '\n') { lines.emplace_back(); continue; }
        if (c == '\r') continue;
        if (c != '\\' || i + 1 >= s.size()) { lines.back() += c; continue; }
        char k = s[++i];
        switch (k) {
            case 'P': lines.emplace_back(); break;
            case 'X': lines.emplace_back(); break;
            case '~': lines.back() += ' '; break;
            case '\\': case '{': case '}': lines.back() += k; break;
            case 'L': case 'l': case 'O': case 'o': case 'K': case 'k': case 'N': break;
            case 'S': {  // stacked text "a^b", "a/b", "a#b" up to ';'
                size_t e = s.find(';', i);
                std::string st = s.substr(i + 1, e == std::string::npos ? std::string::npos : e - i - 1);
                for (char& ch : st) if (ch == '^' || ch == '#') ch = '/';
                lines.back() += st;
                i = e == std::string::npos ? s.size() : e;
                break;
            }
            case 'A': case 'C': case 'c': case 'F': case 'f': case 'H': case 'h': case 'Q': case 'q':
            case 'T': case 't': case 'W': case 'w': case 'p': {  // value up to ';'
                size_t e = s.find(';', i);
                i = e == std::string::npos ? s.size() : e;
                break;
            }
            case 'U': case 'u': case 'M': case 'm':  // already decoded by the reader; keep as is
                lines.back() += '\\';
                lines.back() += k;
                break;
            default: lines.back() += k;
        }
    }
    return lines;
}

// Jw_cad character advance: half-width characters are half as wide.
double text_width(const std::string& u, double sx, double spacing) {
    double w = 0;
    int n = 0;
    for (size_t i = 0; i < u.size();) {
        unsigned char c = u[i];
        uint32_t cp;
        int k;
        if (c < 0x80) { cp = c; k = 1; }
        else if ((c >> 5) == 6) { cp = c & 0x1F; k = 2; }
        else if ((c >> 4) == 14) { cp = c & 0x0F; k = 3; }
        else { cp = c & 0x07; k = 4; }
        for (int j = 1; j < k && i + j < u.size(); j++) cp = (cp << 6) | (uint8_t(u[i + j]) & 0x3F);
        i += k;
        bool half = cp < 0x80 || (cp >= 0xFF61 && cp <= 0xFF9F);
        w += half ? sx / 2 : sx;
        n++;
    }
    if (n > 1) w += spacing * (n - 1);
    return w;
}

std::string font_for(const dxf::Document& doc, const std::string& style_name, bool& vertical) {
    vertical = false;
    auto it = doc.styles.find(upper(style_name));
    std::string fam, file;
    if (it != doc.styles.end()) {
        fam = it->second.family;
        file = it->second.font;
        vertical = (it->second.flags & 4) != 0;
    }
    if (!fam.empty()) return fam;
    std::string f = upper(file);
    if (f.find("MSMINCHO") != std::string::npos || file.find("明朝") != std::string::npos) return "ＭＳ 明朝";
    if (f.find("MSGOTHIC") != std::string::npos || file.find("ゴシック") != std::string::npos) return "ＭＳ ゴシック";
    if (!file.empty() && f.find(".SHX") == std::string::npos && f.find('.') == std::string::npos) return file;  // a family name
    return "ＭＳ ゴシック";
}

// ---- the converter -----------------------------------------------------------------
class Converter {
public:
    Converter(const dxf::Document& doc, const Dxf2JwwOptions& o, Dxf2JwwReport& rep, Drawing& dw, bool measure)
        : doc_(doc), o_(o), rep_(rep), dw_(dw), measure_(measure) {}

    struct Ctx {
        Aff m;                 // record coordinates (WCS) -> Jw_cad paper millimetres
        int slot0 = -1;        // layer slot for figures on layer "0" (inside blocks); -1: layer "0" itself
        Col bycol;             // BYBLOCK colour, line type and weight (the INSERT's)
        int bystyle = 1;
        int bylw = -3;
        Col laycol;            // BYLAYER on layer "0" inside a block: the INSERT's layer
        int laystyle = 1;
        int laylw = -3;
        std::vector<Entity>* out = nullptr;
        int depth = 0;
        double tol = 0.01;     // chord error, paper mm
        std::set<std::string>* path = nullptr;  // blocks being expanded (cycles)
        bool expand = false;   // expand every INSERT (inside dimensions)
    };

    void run(const Aff& top) {
        prepare_layers();
        Ctx c;
        c.m = top;
        c.out = &dw_.ents;
        c.tol = o_.spline_tol > 0 ? o_.spline_tol : 0.01;
        std::set<std::string> path;
        c.path = &path;
        for (const dxf::Record& r : doc_.entities) {
            if (r.integer(67) == 1) { rep_.skipped["(paper space)"]++; continue; }
            convert(r, c);
        }
    }

    // layer slots, in order of first use
    std::map<std::string, int> slot_;
    std::vector<std::string> slot_names_;  // upper names by order of use (for reporting)
    bool jw_names_ = false;
    int next_slot_ = 0;
    size_t folded_ = 0;
    std::map<int, std::string> slot_layer_;  // slot -> DXF layer name (first one)

private:
    const dxf::Document& doc_;
    const Dxf2JwwOptions& o_;
    Dxf2JwwReport& rep_;
    Drawing& dw_;
    bool measure_;
    uint32_t curve_ = 0;  // 曲線属性 numbers for the pieces of splines
    std::map<std::string, uint32_t> defs_;  // block name (upper) -> Jw_cad block number
    std::map<Col, int> sxf_pens_;
    bool use_lw_ = false;

    void prepare_layers() {
        // jww2dxf's layer names ("0A_...") map back to their layer group and layer
        if (o_.layers == Dxf2JwwOptions::JwNames) jw_names_ = true;
        else if (o_.layers == Dxf2JwwOptions::Auto) {
            std::set<std::string> used;
            std::function<void(const std::vector<dxf::Record>&)> scan = [&](const std::vector<dxf::Record>& rs) {
                for (auto& r : rs) {
                    used.insert(doc_.text(r.str(8, "0")));
                    for (auto& s : r.sub) used.insert(doc_.text(s.str(8, "0")));
                }
            };
            scan(doc_.entities);
            for (auto& [k, b] : doc_.blocks) scan(b.ents);
            bool all = !used.empty();
            int jw = 0;
            for (auto& n : used) {
                int s;
                std::string rest;
                if (jw_layer_name(n, s, rest)) jw++;
                else if (n != "0") all = false;
            }
            jw_names_ = all && jw > 0;
        }
        // line weights: when any is given, Jw_cad's widths are set in 1/100 mm
        auto lw_used = [&](const dxf::Record& r) { long v = r.integer(370, -3); return v >= 0; };
        for (auto& r : doc_.entities) use_lw_ |= lw_used(r);
        for (auto& [k, b] : doc_.blocks) for (auto& r : b.ents) use_lw_ |= lw_used(r);
        for (auto& l : doc_.layers) use_lw_ |= l.lineweight >= 0;
    }

public:
    bool uses_lineweights() const { return use_lw_; }

private:
    int slot(const std::string& lname, const Ctx& c) {
        if (c.slot0 >= 0 && lname == "0") return c.slot0;
        std::string key = upper(lname);
        auto it = slot_.find(key);
        if (it != slot_.end()) return it->second;
        int s;
        std::string rest;
        if (jw_names_ && jw_layer_name(lname, s, rest)) {
            // as jww2dxf wrote it: "<g><l>_<group name>_<layer name>"; the rest is kept as the layer name
            if (!measure_) {
                auto& L = dw_.groups[s / 16].layers[s % 16];
                if (L.name.empty()) L.name = rest;
            }
        } else if (jw_names_) {
            s = 0;  // layer "0" outside blocks: the first layer
        } else {
            if (next_slot_ < 256) {
                s = next_slot_++;
                if (!measure_) dw_.groups[s / 16].layers[s % 16].name = lname;
            } else {
                s = 255;
                folded_++;
            }
        }
        slot_[key] = s;
        if (!slot_layer_.count(s)) slot_layer_[s] = lname;
        slot_names_.push_back(lname);
        return s;
    }

    const dxf::Layer* layer_of(const dxf::Record& r) const { return doc_.layer(doc_.text(r.str(8, "0"))); }

    Col color_of(const dxf::Record& r, const Ctx& c) const {
        Col col;
        if (r.has(420)) { col.rgb = true; col.v = uint32_t(r.integer(420)) & 0xFFFFFF; return col; }
        long aci = r.integer(62, 256);
        if (aci == 0) return c.bycol;
        if (aci == 256 || aci == 257) {
            if (r.str(8, "0") == "0" && c.slot0 >= 0) return c.laycol;  // layer 0 inside a block: the insert's layer
            const dxf::Layer* l = layer_of(r);
            if (!l) return col;
            if (l->has_rgb) { col.rgb = true; col.v = l->rgb; return col; }
            col.v = uint32_t(std::abs(l->color)) & 0xFF;
            if (col.v == 0) col.v = 7;
            return col;
        }
        col.v = uint32_t(std::abs(aci)) & 0xFF;
        return col;
    }

    int pen(const Col& c) {
        if (!c.rgb && c.v >= 1 && c.v <= 9) return pen_for_aci(int(c.v));
        if (o_.colors == Dxf2JwwOptions::Sxf) return sxf_pen(c);
        return c.rgb ? pen_for_rgb(c.v) : pen_for_aci(int(c.v));
    }
    // SXF extended colours: the 16 named ones (101..116) when the RGB matches, else user colours 117..356.
    int sxf_pen(const Col& c) {
        uint32_t rgb = c.to_rgb();
        auto it = sxf_pens_.find(Col{true, rgb});
        if (it != sxf_pens_.end()) return it->second;
        for (int n = 101; n <= 116; n++) {
            auto p = dw_.pens.find(n);
            if (p != dw_.pens.end() && p->second.color == colorref(rgb)) return sxf_pens_[Col{true, rgb}] = n;
        }
        int n = 117 + int(sxf_pens_.size());
        if (n > 356) return pen_for_rgb(rgb);
        if (!measure_) {
            PenDef& p = dw_.pens[n];
            p.color = p.prt_color = colorref(rgb);
            p.width = p.prt_width = 18;
            p.prt_point_r = 0.18;
            char b[32];
            std::snprintf(b, sizeof b, "RGB%06X", unsigned(rgb));
            p.name = b;
        }
        return sxf_pens_[Col{true, rgb}] = n;
    }

    int style_of(const dxf::Record& r, const Ctx& c) {
        std::string n = doc_.text(r.str(6, "BYLAYER"));
        std::string u = upper(n);
        if (u == "BYBLOCK") return c.bystyle;
        if (u == "BYLAYER") {
            if (r.str(8, "0") == "0" && c.slot0 >= 0) return c.laystyle;
            const dxf::Layer* l = layer_of(r);
            n = l ? l->ltype : "CONTINUOUS";
            if (upper(n) == "BYBLOCK" || upper(n) == "BYLAYER") n = "CONTINUOUS";
        }
        auto it = doc_.ltypes.find(upper(n));
        return jw_line_style(n, it != doc_.ltypes.end() ? it->second.pattern : std::vector<double>{});
    }

    int lw_of(const dxf::Record& r, const Ctx& c) const {
        long v = r.integer(370, -1);
        if (v == -2) return c.bylw;
        if (v == -1) {
            if (r.str(8, "0") == "0" && c.slot0 >= 0) return c.laylw;
            const dxf::Layer* l = layer_of(r);
            return l ? l->lineweight : -3;
        }
        return int(v);
    }

    Base base(const dxf::Record& r, const Ctx& c, Col* col_out = nullptr) {
        Base b;
        int s = slot(doc_.text(r.str(8, "0")), c);
        b.glayer = uint16_t(s / 16);
        b.layer = uint16_t(s % 16);
        Col col = color_of(r, c);
        if (col_out) *col_out = col;
        b.pen_color = uint16_t(pen(col));
        b.pen_style = uint8_t(style_of(r, c));
        int lw = lw_of(r, c);
        b.pen_width = use_lw_ && lw >= 0 ? uint16_t(std::max(lw, 1)) : 0;
        return b;
    }

    // The properties of a block's figures on layer "0" / BYBLOCK when inserted by r.
    void inherit(const dxf::Record& r, const Base& b, const Col& col, const Ctx& c, Ctx& inner) {
        inner.slot0 = b.glayer * 16 + b.layer;
        inner.bycol = col;
        inner.bystyle = b.pen_style;
        inner.bylw = lw_of(r, c);
        dxf::Record lay;  // a figure on the insert's layer with everything BYLAYER
        lay.g.push_back({8, r.str(8, "0")});
        Ctx cl = c;
        inner.laycol = color_of(lay, cl);
        inner.laystyle = style_of(lay, cl);
        inner.laylw = lw_of(lay, cl);
    }

    void count(const std::string& t) { if (!measure_) rep_.converted[t]++; }
    void skip(const std::string& t) { if (!measure_) rep_.skipped[t]++; }

    // ---- figures -------------------------------------------------------
    void emit(Entity e, const Ctx& c) { c.out->push_back(std::move(e)); }

    void line(Pt a, Pt b, const Base& bs, const Ctx& c, uint32_t group = 0) {
        Entity e;
        e.kind = Kind::Line;
        e.b = bs;
        e.b.group = group;
        e.p[0] = a; e.p[1] = b;
        emit(e, c);
    }
    void polyline(const std::vector<Pt>& pts, const Base& bs, const Ctx& c, uint32_t group = 0) {
        for (size_t i = 0; i + 1 < pts.size(); i++) line(pts[i], pts[i + 1], bs, c, group);
    }

    // Arc of P(t) = c + u cos t + v sin t (target space) as a Jw_cad arc: radius along the tilt,
    // flatness = minor/major, start and sweep as parameters.
    void ellipse(Pt ctr, Pt u, Pt v, double t0, double t1, bool full, const Base& bs, const Ctx& c) {
        double uu = dot2(u, u), vv = dot2(v, v), uv = dot2(u, v);
        if (uu == 0 && vv == 0) return;
        double ts = 0.5 * std::atan2(2 * uv, uu - vv);
        Pt a = {u.x * std::cos(ts) + v.x * std::sin(ts), u.y * std::cos(ts) + v.y * std::sin(ts)};
        Pt b = {-u.x * std::sin(ts) + v.x * std::cos(ts), -u.y * std::sin(ts) + v.y * std::cos(ts)};
        double s0 = t0 - ts, s1 = t1 - ts;
        if (cross2(a, b) < 0) {  // mirrored: run the parameter the other way
            double n0 = -s1, n1 = -s0;
            s0 = n0; s1 = n1;
        }
        double ra = len2(a), rb = len2(b);
        if (ra == 0) return;
        Entity e;
        e.kind = Kind::Arc;
        e.b = bs;
        e.p[0] = ctr;
        e.r = ra;
        e.flat = rb / ra;
        e.tilt = std::atan2(a.y, a.x);
        if (std::fabs(e.flat - 1) < 1e-10) {  // a circle: no tilt
            e.flat = 1;
            s0 += e.tilt; s1 += e.tilt;
            e.tilt = 0;
        }
        if (full) {
            e.full = true;
            e.start = 0;
            e.sweep = 2 * kPi;
        } else {
            e.start = norm_angle(s0);
            e.sweep = s1 - s0;
        }
        if (std::fabs(e.tilt) < 1e-15) e.tilt = 0;
        emit(e, c);
    }

    void solid(Pt p0, Pt p1, Pt p2, Pt p3, Base bs, const Col& col, const Ctx& c) {
        Entity e;
        e.kind = Kind::Solid;
        bs.pen_style = 1;
        bs.pen_width = 0;
        e.b = bs;
        if (col.rgb || col.v > 9) { e.b.pen_color = 10; e.color = colorref(col.to_rgb()); }  // any colour: RGB
        e.p[0] = p0; e.p[1] = p1; e.p[2] = p2; e.p[3] = p3;
        emit(e, c);
    }

    // ---- entity dispatch ---------------------------------------------------------
    void convert(const dxf::Record& r, const Ctx& c) {
        const std::string& t = r.type;
        if (t == "LINE") {
            Base b = base(r, c);
            line(c.m.ap({r.num(10), r.num(20)}), c.m.ap({r.num(11), r.num(21)}), b, c);
        } else if (t == "POINT") {
            Entity e;
            e.kind = Kind::Point;
            e.b = base(r, c);
            e.b.pen_style = 1;
            e.b.pen_width = 0;
            e.p[0] = c.m.ap({r.num(10), r.num(20)});
            emit(e, c);
        } else if (t == "CIRCLE" || t == "ARC") {
            Base b = base(r, c);
            Aff o = c.m * ocs(extrusion(r), r.num(30));
            double rad = r.num(40);
            double a0 = t == "ARC" ? r.num(50) * kPi / 180 : 0, a1 = t == "ARC" ? r.num(51) * kPi / 180 : 2 * kPi;
            if (t == "ARC") while (a1 <= a0) a1 += 2 * kPi;
            ellipse(o.ap({r.num(10), r.num(20)}), o.vec({rad, 0}), o.vec({0, rad}), a0, a1, t == "CIRCLE", b, c);
        } else if (t == "ELLIPSE") {
            Base b = base(r, c);
            V3 n = unit(extrusion(r));
            V3 mj = {r.num(11), r.num(21), r.num(31)};
            V3 mn = cross(n, mj);
            double ratio = r.num(40, 1);
            Pt ctr = c.m.ap({r.num(10), r.num(20)});
            Pt u = c.m.vec({mj.x, mj.y}), v = c.m.vec({mn.x * ratio, mn.y * ratio});
            double p0 = r.num(41, 0), p1 = r.num(42, 2 * kPi);
            while (p1 <= p0) p1 += 2 * kPi;
            bool full = std::fabs(p1 - p0 - 2 * kPi) < 1e-9;
            ellipse(ctr, u, v, p0, p1, full, b, c);
        } else if (t == "LWPOLYLINE") {
            lwpolyline(r, c);
        } else if (t == "POLYLINE") {
            polyline_entity(r, c);
        } else if (t == "SPLINE") {
            spline(r, c);
        } else if (t == "TEXT" || t == "ATTRIB") {
            if (t == "ATTRIB" && (r.integer(70) & 1)) { skip("ATTRIB (invisible)"); return; }
            text(r, c);
        } else if (t == "MTEXT") {
            mtext(r, c);
        } else if (t == "SOLID" || t == "TRACE") {
            Col col;
            Base b = base(r, c, &col);
            Aff o = c.m * ocs(extrusion(r), r.num(30));
            Pt q[4] = {o.ap({r.num(10), r.num(20)}), o.ap({r.num(11), r.num(21)}), o.ap({r.num(12), r.num(22)}),
                       o.ap({r.num(13, r.num(12)), r.num(23, r.num(22))})};
            solid(q[0], q[1], q[3], q[2], b, col, c);  // DXF corner order 1 2 4 3
        } else if (t == "3DFACE") {
            Col col;
            Base b = base(r, c, &col);
            Pt q[4] = {c.m.ap({r.num(10), r.num(20)}), c.m.ap({r.num(11), r.num(21)}), c.m.ap({r.num(12), r.num(22)}),
                       c.m.ap({r.num(13, r.num(12)), r.num(23, r.num(22))})};
            solid(q[0], q[1], q[2], q[3], b, col, c);
        } else if (t == "HATCH") {
            hatch(r, c);
            return;
        } else if (t == "INSERT") {
            insert(r, c);
            return;
        } else if (t == "DIMENSION" || t == "ARC_DIMENSION" || t == "LARGE_RADIAL_DIMENSION") {
            dimension(r, c);
            return;
        } else if (t == "LEADER") {
            Base b = base(r, c);
            std::vector<Pt> pts;
            for (size_t i = 0; i < r.g.size(); i++)
                if (r.g[i].code == 10) {
                    double x = std::strtod(r.g[i].v.c_str(), nullptr), y = 0;
                    if (i + 1 < r.g.size() && r.g[i + 1].code == 20) y = std::strtod(r.g[i + 1].v.c_str(), nullptr);
                    pts.push_back(c.m.ap({x, y}));
                }
            polyline(pts, b, c);
        } else if (t == "IMAGE") {
            image(r, c);
        } else if (t == "ATTDEF" || t == "VIEWPORT" || t == "SEQEND") {
            return;  // attribute templates and viewports are not drawn in model space
        } else {
            skip(t);
            return;
        }
        count(t);
    }

    void lwpolyline(const dxf::Record& r, const Ctx& c) {
        Base b = base(r, c);
        Aff o = c.m * ocs(extrusion(r), r.num(38));
        struct Vx { double x = 0, y = 0, bulge = 0; };
        std::vector<Vx> vs;
        for (const auto& p : r.g) {
            if (p.code == 10) { vs.emplace_back(); vs.back().x = std::strtod(p.v.c_str(), nullptr); }
            else if (!vs.empty() && p.code == 20) vs.back().y = std::strtod(p.v.c_str(), nullptr);
            else if (!vs.empty() && p.code == 42) vs.back().bulge = std::strtod(p.v.c_str(), nullptr);
        }
        bool closed = r.integer(70) & 1;
        for (size_t i = 0; i < vs.size(); i++) {
            if (i + 1 == vs.size() && !closed) break;
            const Vx& a = vs[i];
            const Vx& z = vs[(i + 1) % vs.size()];
            if (vs.size() == 1) break;
            segment({a.x, a.y}, {z.x, z.y}, a.bulge, o, b, c);
        }
        if (vs.size() == 1) {
            Pt p = o.ap({vs[0].x, vs[0].y});
            line(p, p, b, c);
        }
    }
    // A polyline segment with a bulge (tan of a quarter of the included angle, positive = CCW), in OCS.
    void segment(Pt a, Pt z, double bulge, const Aff& o, const Base& b, const Ctx& c) {
        if (std::fabs(bulge) < 1e-12 || (a.x == z.x && a.y == z.y)) {
            line(o.ap(a), o.ap(z), b, c);
            return;
        }
        Pt d = sub(z, a);
        double k = (1 - bulge * bulge) / (4 * bulge);
        Pt ctr = {(a.x + z.x) / 2 - d.y * k, (a.y + z.y) / 2 + d.x * k};
        double rad = len2(sub(a, ctr));
        double th = 4 * std::atan(std::fabs(bulge));
        double t0 = bulge > 0 ? std::atan2(a.y - ctr.y, a.x - ctr.x) : std::atan2(z.y - ctr.y, z.x - ctr.x);
        ellipse(o.ap(ctr), o.vec({rad, 0}), o.vec({0, rad}), t0, t0 + th, false, b, c);
    }

    void polyline_entity(const dxf::Record& r, const Ctx& c) {
        Base b = base(r, c);
        long f = r.integer(70);
        auto vpt = [](const dxf::Record& v) { return Pt{v.num(10), v.num(20)}; };
        if (f & 64) {  // polyface mesh: the visible edges of its faces
            std::vector<Pt> pts;
            std::set<std::pair<long, long>> done;
            for (auto& v : r.sub) {
                long vf = v.integer(70);
                if ((vf & 128) && (vf & 64)) pts.push_back(c.m.ap(vpt(v)));
                else if (vf & 128) {
                    long idx[4] = {v.integer(71), v.integer(72), v.integer(73), v.integer(74)};
                    int n = idx[3] ? 4 : idx[2] ? 3 : 2;
                    for (int k = 0; k < n; k++) {
                        long i0 = idx[k], i1 = idx[(k + 1) % n];
                        if (i0 <= 0) continue;  // negative: invisible edge
                        long a = std::labs(i0), z = std::labs(i1);
                        if (a < 1 || z < 1 || a > long(pts.size()) || z > long(pts.size())) continue;
                        if (!done.insert({std::min(a, z), std::max(a, z)}).second) continue;
                        line(pts[a - 1], pts[z - 1], b, c);
                    }
                }
            }
            return;
        }
        if (f & 16) {  // polygon mesh: lines along the rows and columns
            long M = r.integer(71), N = r.integer(72);
            std::vector<Pt> pts;
            for (auto& v : r.sub) pts.push_back(c.m.ap(vpt(v)));
            if (M * N != long(pts.size()) || M < 1 || N < 1) { skip("POLYLINE (bad mesh)"); return; }
            for (long i = 0; i < M; i++)
                for (long j = 0; j < N; j++) {
                    if (j + 1 < N || (f & 32)) line(pts[i * N + j], pts[i * N + (j + 1) % N], b, c);
                    if (i + 1 < M || (f & 1)) line(pts[i * N + j], pts[((i + 1) % M) * N + j], b, c);
                }
            return;
        }
        std::vector<const dxf::Record*> vs;
        for (auto& v : r.sub)
            if (!(v.integer(70) & 16)) vs.push_back(&v);  // spline frame control points are not on the curve
        bool closed = f & 1;
        if (f & 8) {  // 3D polyline
            std::vector<Pt> pts;
            for (auto* v : vs) pts.push_back(c.m.ap(vpt(*v)));
            if (closed && !pts.empty()) pts.push_back(pts.front());
            polyline(pts, b, c);
            return;
        }
        Aff o = c.m * ocs(extrusion(r), r.num(30));
        for (size_t i = 0; i + 1 < vs.size() + (closed ? 1 : 0) && vs.size() > 1; i++) {
            const dxf::Record& a = *vs[i];
            const dxf::Record& z = *vs[(i + 1) % vs.size()];
            segment(vpt(a), vpt(z), a.num(42), o, b, c);
        }
    }

    void spline(const dxf::Record& r, const Ctx& c) {
        Base b = base(r, c);
        Nurbs s;
        s.p = int(r.integer(71, 3));
        std::vector<Pt> fit;
        for (size_t i = 0; i < r.g.size(); i++) {
            const auto& q = r.g[i];
            double v = std::strtod(q.v.c_str(), nullptr);
            if (q.code == 40) s.k.push_back(v);
            else if (q.code == 41) s.w.push_back(v);
            else if (q.code == 10) s.c.push_back({v, 0});
            else if (q.code == 20 && !s.c.empty()) s.c.back().y = v;
            else if (q.code == 11) fit.push_back({v, 0});
            else if (q.code == 21 && !fit.empty()) fit.back().y = v;
        }
        for (auto& p : s.c) p = c.m.ap(p);
        for (auto& p : fit) p = c.m.ap(p);
        std::vector<Pt> pts;
        bool ok = s.p >= 1 && s.c.size() > size_t(s.p) && s.k.size() == s.c.size() + s.p + 1 && (s.w.empty() || s.w.size() == s.c.size());
        if (ok) {
            std::vector<double> br;
            for (size_t i = s.p; i <= s.c.size(); i++) br.push_back(s.k[i]);
            pts = sample([&](double t) { return s.at(t); }, br, c.tol);
        } else if (fit.size() >= 2) {
            pts = interpolate(fit, c.tol);
            if (!measure_) rep_.converted["SPLINE (from fit points)"]++;
        } else {
            skip("SPLINE (no control points)");
            return;
        }
        curve_++;
        polyline(pts, b, c, pts.size() > 2 ? curve_ : 0);
    }

    // ---- text ------------------------------------------------------------------
    Entity make_text(const std::string& str, Pt start, Pt dir, Pt up, double h, double wf, double oblique, const std::string& style,
                     const Base& bs, double spacing = 0) {
        Entity e;
        e.kind = Kind::Text;
        e.b = bs;
        e.b.pen_style = 1;
        e.b.pen_width = 0;
        bool vertical = false;
        e.font = font_for(doc_, style, vertical);
        if (vertical) e.b.flag |= 0x20;
        double ld = len2(dir), lu = len2(up);
        e.size_y = h * lu / o_.text_factor;
        e.size_x = h * ld * wf / o_.text_factor;
        e.spacing = spacing;
        e.angle = ld > 0 ? std::atan2(dir.y, dir.x) * 180 / kPi : 0;
        if (std::fabs(e.angle) < 1e-12) e.angle = 0;
        e.str = str;
        e.p[0] = start;
        double w = text_width(str, e.size_x, e.spacing);
        Pt du = ld > 0 ? Pt{dir.x / ld, dir.y / ld} : Pt{1, 0};
        e.p[1] = {start.x + du.x * w, start.y + du.y * w};
        // text type: a preset (文字種1..10) when the size matches, else 0 (任意サイズ)
        e.text_type = 0;
        for (int i = 1; i <= 10; i++)
            if (dw_.moji_x[i] == e.size_x && dw_.moji_y[i] == e.size_y && dw_.moji_d[i] == e.spacing) { e.text_type = uint32_t(i); break; }
        if (std::fabs(oblique) > 1e-9) e.text_type += 10000;  // 斜体
        return e;
    }

    void text(const dxf::Record& r, const Ctx& c) {
        Base b = base(r, c);
        std::string s = text_codes(doc_.text(r.str(1)));
        if (s.empty()) return;
        Aff o = c.m * ocs(extrusion(r), r.num(30));
        double h = r.num(40, 1), wf = r.num(41, 1), rot = r.num(50) * kPi / 180;
        if (wf <= 0) wf = 1;
        std::string style = doc_.text(r.str(7, "STANDARD"));
        long ha = r.integer(72), va = r.integer(73);
        if (r.integer(71) & 6) skip("TEXT (mirrored: written unmirrored)");
        Pt dir = o.vec({std::cos(rot), std::sin(rot)}), up = o.vec({-std::sin(rot), std::cos(rot)});
        Pt p10 = o.ap({r.num(10), r.num(20)});
        Pt p11 = r.has(11) ? o.ap({r.num(11), r.num(21)}) : p10;
        if (ha == 3 || ha == 5) {  // aligned / fit: between the two points; the characters are spaced out
            Pt d = sub(p11, p10);
            double L = len2(d);
            if (L > 0) dir = {d.x / L * len2(dir), d.y / L * len2(dir)};
            Entity e = make_text(s, p10, dir, up, h, wf, r.num(51), style, b);
            double natural = text_width(s, e.size_x, 0);
            size_t n = 0;
            for (size_t i = 0; i < s.size(); i++) n += (uint8_t(s[i]) & 0xC0) != 0x80;
            if (n > 1 && L > 0) {
                e.spacing = (L - natural) / double(n - 1);
                e.text_type = std::fabs(r.num(51)) > 1e-9 ? 10000 : 0;
            }
            e.p[1] = p11;
            emit(e, c);
            return;
        }
        Entity e = make_text(s, p10, dir, up, h, wf, r.num(51), style, b);
        if (ha != 0 || va != 0) {  // the alignment point is 11
            double w = len2(sub(e.p[1], e.p[0]));
            double ld = len2(dir), lu = len2(up);
            Pt du = ld > 0 ? Pt{dir.x / ld, dir.y / ld} : Pt{1, 0}, uu = lu > 0 ? Pt{up.x / lu, up.y / lu} : Pt{0, 1};
            double fx = ha == 1 || ha == 4 ? 0.5 : ha == 2 ? 1 : 0;
            double hy = h * lu;
            double fy = ha == 4 ? 0.5 : va == 2 ? 0.5 : va == 3 ? 1 : 0;
            Pt st = {p11.x - du.x * w * fx - uu.x * hy * fy, p11.y - du.y * w * fx - uu.y * hy * fy};
            e.p[0] = st;
            e.p[1] = {st.x + du.x * w, st.y + du.y * w};
        }
        emit(e, c);
    }

    void mtext(const dxf::Record& r, const Ctx& c) {
        Base b = base(r, c);
        std::string raw;
        for (const auto& q : r.g)
            if (q.code == 3) raw += q.v;
        raw += r.str(1);
        auto lines = mtext_lines(doc_.text(raw));
        while (!lines.empty() && lines.back().empty()) lines.pop_back();
        if (lines.empty()) return;
        double h = r.num(40, 1);
        Pt dirw;
        if (r.has(11)) dirw = {r.num(11), r.num(21)};
        else {
            double rot = r.num(50);  // MTEXT: radians
            Aff o = ocs(extrusion(r), 0);
            dirw = o.vec({std::cos(rot), std::sin(rot)});
        }
        double dl = len2(dirw);
        if (dl == 0) dirw = {1, 0}, dl = 1;
        dirw = {dirw.x / dl, dirw.y / dl};
        V3 n = unit(extrusion(r));
        V3 upv = cross(n, {dirw.x, dirw.y, 0});
        Pt upw = {upv.x, upv.y};
        Pt ins = c.m.ap({r.num(10), r.num(20)});
        Pt dir = c.m.vec(dirw), up = c.m.vec(upw);
        double ld = len2(dir), lu = len2(up);
        Pt du = ld > 0 ? Pt{dir.x / ld, dir.y / ld} : Pt{1, 0}, uu = lu > 0 ? Pt{up.x / lu, up.y / lu} : Pt{0, 1};
        long att = r.integer(71, 1);
        double hy = h * lu, pitch = hy * 5.0 / 3.0 * r.num(44, 1);
        double total = hy + pitch * double(lines.size() - 1);
        int row = int((att - 1) / 3), col = int((att - 1) % 3);
        // baseline of the first line, below the insertion point: top, middle or bottom attachment
        double first = row == 0 ? hy : row == 1 ? hy - total / 2 : hy - total;
        std::string style = doc_.text(r.str(7, "STANDARD"));
        for (size_t i = 0; i < lines.size(); i++) {
            std::string s = text_codes(lines[i]);
            if (s.empty()) continue;
            Entity e = make_text(s, {0, 0}, dir, up, h, 1, 0, style, b);
            double w = text_width(s, e.size_x, e.spacing);
            double fx = col == 1 ? 0.5 : col == 2 ? 1 : 0;
            double down = first + pitch * double(i);
            Pt st = {ins.x - du.x * w * fx - uu.x * down, ins.y - du.y * w * fx - uu.y * down};
            e.p[0] = st;
            e.p[1] = {st.x + du.x * w, st.y + du.y * w};
            emit(e, c);
        }
    }

    void image(const dxf::Record& r, const Ctx& c) {
        auto it = doc_.imagedefs.find(upper(r.str(340)));
        if (it == doc_.imagedefs.end() || it->second.empty()) { skip("IMAGE (no file name)"); return; }
        Base b = base(r, c);
        Pt u = c.m.vec({r.num(11), r.num(21)}), v = c.m.vec({r.num(12), r.num(22)});
        double pw = r.num(13), ph = r.num(23);
        double wmm = len2(u) * pw, hmm = len2(v) * ph;
        char buf[64];
        std::snprintf(buf, sizeof buf, ",%.6g,%.6g", wmm, hmm);
        std::string path = it->second;
        for (char& ch : path) if (ch == '/') ch = '\\';
        Entity e = make_text("^@BM" + path + buf, c.m.ap({r.num(10), r.num(20)}), u, v, 1, 1, 0, "STANDARD", b);
        e.size_x = e.size_y = 3;
        e.text_type = 0;
        e.p[1] = e.p[0];
        emit(e, c);
    }

    // ---- hatch ---------------------------------------------------------------------
    void hatch(const dxf::Record& r, const Ctx& c) {
        bool solidfill = r.integer(70) == 1 || upper(r.str(2)) == "SOLID";
        if (!solidfill) { skip("HATCH (pattern fill)"); return; }
        Col col;
        Base b = base(r, c, &col);
        if (r.integer(450) == 1 && !r.has(420)) {  // gradient: its first colour
            for (size_t i = 0; i < r.g.size(); i++)
                if (r.g[i].code == 421) { col.rgb = true; col.v = uint32_t(std::atol(r.g[i].v.c_str())) & 0xFFFFFF; break; }
            b.pen_color = uint16_t(pen(col));
        }
        Aff o = c.m * ocs(extrusion(r), r.num(30));
        const auto& g = r.g;
        size_t i = 0;
        auto num = [&](size_t k) { return std::strtod(g[k].v.c_str(), nullptr); };
        auto seek = [&](int code) { while (i < g.size() && g[i].code != code) i++; return i < g.size(); };
        auto take = [&](int code, double def = 0) {  // the next group if it has this code
            if (i < g.size() && g[i].code == code) return num(i++);
            return def;
        };
        if (!seek(91)) { skip("HATCH (no boundary)"); return; }
        long npaths = long(num(i++));
        std::vector<std::vector<Pt>> loops;
        struct Circ { Pt c; double r; };
        std::vector<Circ> circles;  // paths that are one full circle (OCS)
        bool only_circles = true;
        for (long pth = 0; pth < npaths; pth++) {
            if (!seek(92)) break;
            long flags = long(num(i++));
            std::vector<Pt> L;
            if (flags & 2) {  // polyline
                long hasb = long(take(72)), closed = long(take(73));
                (void)closed;
                long nv = long(take(93));
                struct Vx { Pt p; double bulge; };
                std::vector<Vx> vs;
                for (long k = 0; k < nv; k++) {
                    Vx v{{take(10), take(20)}, 0};
                    if (hasb) v.bulge = take(42);
                    vs.push_back(v);
                }
                bool circle2 = vs.size() == 2 && std::fabs(std::fabs(vs[0].bulge) - 1) < 1e-9 && std::fabs(vs[1].bulge - vs[0].bulge) < 1e-9;
                if (circle2) circles.push_back({{(vs[0].p.x + vs[1].p.x) / 2, (vs[0].p.y + vs[1].p.y) / 2}, len2(sub(vs[0].p, vs[1].p)) / 2});
                else only_circles = false;
                for (size_t k = 0; k < vs.size(); k++) {
                    Pt a = vs[k].p, z = vs[(k + 1) % vs.size()].p;
                    double bu = vs[k].bulge;
                    if (std::fabs(bu) < 1e-12) { L.push_back(o.ap(a)); continue; }
                    Pt d = sub(z, a);
                    double kk = (1 - bu * bu) / (4 * bu);
                    Pt ctr = {(a.x + z.x) / 2 - d.y * kk, (a.y + z.y) / 2 + d.x * kk};
                    double rad = len2(sub(a, ctr)), th = 4 * std::atan(bu);
                    double t0 = std::atan2(a.y - ctr.y, a.x - ctr.x);
                    auto pts = arc_points(o.ap(ctr), o.vec({rad, 0}), o.vec({0, rad}), t0, t0 + th, c.tol, false);
                    L.insert(L.end(), pts.begin(), pts.end());
                }
            } else {
                long ne = long(take(93));
                if (ne != 1) only_circles = false;
                for (long k = 0; k < ne; k++) {
                    long et = long(take(72));
                    if (et == 1) {
                        Pt a{take(10), take(20)}, z{take(11), take(21)};
                        L.push_back(o.ap(a));
                        (void)z;
                        only_circles = false;
                    } else if (et == 2 || et == 3) {
                        Pt ctr{take(10), take(20)};
                        Pt maj{1, 0};
                        double rad = 1, ratio = 1;
                        if (et == 2) rad = take(40);
                        else { maj = {take(11), take(21)}; ratio = take(40); }
                        double s0 = take(50) * kPi / 180, s1 = take(51) * kPi / 180;
                        bool ccw = take(73, 1) != 0;
                        if (!ccw) { s0 = -s0; s1 = -s1; }
                        double sw = s1 - s0;
                        if (ccw && sw <= 0) sw += 2 * kPi;
                        if (!ccw && sw >= 0) sw -= 2 * kPi;
                        bool full = std::fabs(std::fabs(sw) - 2 * kPi) < 1e-9 || std::fabs(sw) > 2 * kPi;
                        if (et == 2 && full && ne == 1) circles.push_back({ctr, rad});
                        else only_circles = false;
                        Pt u = et == 2 ? Pt{rad, 0} : maj, v = et == 2 ? Pt{0, rad} : Pt{-maj.y * ratio, maj.x * ratio};
                        auto pts = arc_points(o.ap(ctr), o.vec(u), o.vec(v), s0, s0 + sw, c.tol, false);
                        L.insert(L.end(), pts.begin(), pts.end());
                    } else if (et == 4) {
                        Nurbs s;
                        s.p = int(take(94, 3));
                        long rational = long(take(73)); take(74);
                        long nk = long(take(95)), nc = long(take(96));
                        for (long q = 0; q < nk; q++) s.k.push_back(take(40));
                        for (long q = 0; q < nc; q++) {
                            Pt p{take(10), take(20)};
                            s.c.push_back(o.ap(p));
                            if (rational) s.w.push_back(take(42, 1));
                        }
                        long nf = long(take(97));
                        std::vector<Pt> fit;
                        for (long q = 0; q < nf; q++) { Pt p{take(11), take(21)}; fit.push_back(o.ap(p)); }
                        take(12); take(22); take(13); take(23);
                        only_circles = false;
                        std::vector<Pt> pts;
                        if (s.p >= 1 && s.c.size() > size_t(s.p) && s.k.size() == s.c.size() + s.p + 1) {
                            std::vector<double> br;
                            for (size_t q = s.p; q <= s.c.size(); q++) br.push_back(s.k[q]);
                            pts = sample([&](double t) { return s.at(t); }, br, c.tol);
                        } else pts = interpolate(fit, c.tol);
                        if (!pts.empty()) pts.pop_back();
                        L.insert(L.end(), pts.begin(), pts.end());
                    }
                }
            }
            if (L.size() >= 3) loops.push_back(L);
        }
        if (loops.empty()) { skip("HATCH (empty boundary)"); return; }
        // whole circles as Jw_cad circle solids (one circle: 円ソリッド; two concentric: 円環ソリッド)
        if (only_circles && (circles.size() == 1 || circles.size() == 2) && size_t(npaths) == circles.size()) {
            Circ a = circles[0];
            Circ in{a.c, 0};
            bool ring = false;
            if (circles.size() == 2) {
                Circ z = circles[1];
                if (len2(sub(a.c, z.c)) < 1e-9 * std::max(1.0, a.r)) {
                    ring = true;
                    if (z.r > a.r) std::swap(a, z);
                    in = z;
                }
            }
            Pt ctr = o.ap(a.c), u = o.vec({a.r, 0}), v = o.vec({0, a.r});
            double sc = len2(u);
            if ((circles.size() == 1 || ring) && std::fabs(len2(v) - sc) < 1e-9 * std::max(1.0, sc) && std::fabs(dot2(u, v)) < 1e-9 * sc * sc) {
                Entity e;
                e.kind = Kind::Solid;
                e.b = b;
                e.b.pen_style = ring ? 105 : 101;
                e.b.pen_width = 0;
                if (col.rgb || col.v > 9) { e.b.pen_color = 10; e.color = colorref(col.to_rgb()); }
                e.p[0] = ctr;
                e.p[1] = {sc, 1};
                e.p[2] = {0, 0};
                e.p[3] = {2 * kPi, ring ? in.r * sc / a.r : 100};
                emit(e, c);
                count("HATCH");
                return;
            }
        }
        auto quads = trapezoids(loops);
        for (auto& q : quads) solid(q.p[0], q.p[1], q.p[2], q.p[3], b, col, c);
        count("HATCH");
    }

    // ---- blocks ----------------------------------------------------------------------
    std::vector<Aff> insert_transforms(const dxf::Record& r, const dxf::Block& blk) {
        Aff o = ocs(extrusion(r), r.num(30));
        double sx = r.num(41, 1), sy = r.num(42, 1), rot = r.num(50) * kPi / 180;
        long cols = std::max(1L, r.integer(70, 1)), rows = std::max(1L, r.integer(71, 1));
        double dc = r.num(44), dr = r.num(45);
        std::vector<Aff> out;
        for (long i = 0; i < rows; i++)
            for (long j = 0; j < cols; j++) {
                Pt off = Aff::rot(rot).vec({dc * double(j), dr * double(i)});
                Aff s;
                s.a = sx; s.d = sy;
                Aff a = o * Aff::move(r.num(10) + off.x, r.num(20) + off.y) * Aff::rot(rot) * s * Aff::move(-blk.bx, -blk.by);
                out.push_back(a);
            }
        return out;
    }

    void insert(const dxf::Record& r, const Ctx& c) {
        std::string name = doc_.text(r.str(2));
        auto it = doc_.blocks.find(upper(name));
        if (it == doc_.blocks.end()) { skip("INSERT (block not found)"); return; }
        const dxf::Block& blk = it->second;
        if (blk.flags & 4) { skip("INSERT (external reference)"); return; }
        if (c.depth > 32 || c.path->count(upper(name))) { skip("INSERT (nested too deep or recursive)"); return; }
        Col col;
        Base b = base(r, c, &col);
        Ctx inner = c;
        inner.depth = c.depth + 1;
        inherit(r, b, col, c, inner);
        auto xs = insert_transforms(r, blk);
        for (const Aff& a : xs) {
            Aff full = c.m * a;
            // Jw_cad block reference: position, rotation and two scales (no shear)
            double sx = std::hypot(full.a, full.c), sy = std::hypot(full.b, full.d), det = full.det();
            bool shear = sx == 0 || std::fabs(full.a * full.b + full.c * full.d) > 1e-9 * std::fabs(det);
            if (o_.explode || shear || measure_ || c.expand) {
                inner.m = full;
                c.path->insert(upper(name));
                for (const dxf::Record& e : blk.ents) convert(e, inner);
                c.path->erase(upper(name));
            } else {
                uint32_t num = definition(blk, inner, c);
                if (!num) continue;
                Entity e;
                e.kind = Kind::Block;
                e.b = b;
                e.b.pen_style = 1;
                e.b.pen_width = 0;
                e.p[0] = full.ap({blk.bx, blk.by});  // the base point
                // the definition is in paper units already (scaled by the same factor): remove it
                double k = scale_factor(c);
                e.sx = sx / k;
                e.sy = (det < 0 ? -sy : sy) / k;
                e.angle = std::atan2(full.c, full.a);
                if (std::fabs(e.angle) < 1e-15) e.angle = 0;
                e.number = num;
                emit(e, c);
            }
        }
        count("INSERT");
        for (const dxf::Record& at : r.sub) convert(at, c);  // attributes
    }
    // the uniform scale of a context (block definitions and the top level are uniform)
    double scale_factor(const Ctx& c) const { return std::sqrt(std::fabs(c.m.det())); }

    uint32_t definition(const dxf::Block& blk, const Ctx& inner, const Ctx& outer) {
        std::string key = upper(blk.name);
        auto it = defs_.find(key);
        if (it != defs_.end()) return it->second;
        BlockDef bd;
        bd.name = blk.name;
        bd.b.glayer = uint16_t(inner.slot0 / 16);
        bd.b.layer = uint16_t(inner.slot0 % 16);
        bd.b.pen_style = 1;
        bd.b.pen_color = 1;
        bd.referenced = true;
        bd.time = uint32_t(std::time(nullptr));
        uint32_t num = add_block(dw_, BlockDef());  // reserve the number (nested definitions come after)
        defs_[key] = num;
        size_t idx = dw_.blocks.size() - 1;
        Ctx d = inner;
        d.m = Aff::scale(scale_factor(outer)) * Aff::move(-blk.bx, -blk.by);
        std::vector<Entity> ents;
        d.out = &ents;
        outer.path->insert(key);
        for (const dxf::Record& e : blk.ents) convert(e, d);
        outer.path->erase(key);
        bd.number = num;
        bd.ents = std::move(ents);
        dw_.blocks[idx] = std::move(bd);
        if (!measure_) rep_.blocks++;
        return num;
    }

    void dimension(const dxf::Record& r, const Ctx& c) {
        std::string name = doc_.text(r.str(2));
        auto it = doc_.blocks.find(upper(name));
        if (name.empty() || it == doc_.blocks.end()) { skip(r.type + " (no block)"); return; }
        Col col;
        Base b = base(r, c, &col);
        Ctx inner = c;
        inner.depth = c.depth + 1;
        inherit(r, b, col, c, inner);
        // the dimension block is drawn in WCS (insertion point 0,0); its arrows are expanded too
        inner.m = c.m * Aff::move(-it->second.bx, -it->second.by);
        inner.expand = true;
        if (c.path->count(upper(name))) return;
        c.path->insert(upper(name));
        std::vector<Entity> parts;
        Ctx in2 = inner;
        in2.out = &parts;
        for (const dxf::Record& e : it->second.ents) convert(e, in2);
        c.path->erase(upper(name));
        if (!(o_.dims && r.type == "DIMENSION" && linear_dim(r, c, b, parts)))
            for (Entity& e : parts) emit(std::move(e), c);
        count(r.type);
    }

    // A linear (rotated / aligned) DIMENSION as Jw_cad's dimension figure (CDataSunpou): the
    // dimension line between the feet of the two definition points, its text and the four points.
    // The block's other parts (extension lines, arrows, ticks) stay separate figures.
    bool linear_dim(const dxf::Record& r, const Ctx& c, const Base& b, std::vector<Entity>& parts) {
        long kind = r.integer(70) & 7;
        if (kind != 0 && kind != 1) return false;
        if (!r.has(13) || !r.has(14)) return false;
        // the feet are found in WCS (where the dimension is square) and then mapped: a block
        // inserted with unequal scales skews right angles
        Pt w1 = {r.num(13), r.num(23)}, w2 = {r.num(14), r.num(24)}, w10 = {r.num(10), r.num(20)};
        Pt dir;
        if (kind == 0) {  // 50: the angle in the dimension's OCS
            double a = r.num(50) * kPi / 180;
            dir = ocs(extrusion(r), 0).vec({std::cos(a), std::sin(a)});
        } else {
            dir = sub(w2, w1);
        }
        double L = len2(dir);
        if (!(L > 0)) return false;
        dir = {dir.x / L, dir.y / L};
        auto foot = [&](Pt p) { double t = dot2(sub(p, w10), dir); return Pt{w10.x + dir.x * t, w10.y + dir.y * t}; };
        const Aff& o = c.m;
        Pt d1 = o.ap(w1), d2 = o.ap(w2), a1 = o.ap(foot(w1)), a2 = o.ap(foot(w2));
        if (!(len2(sub(a2, a1)) > 0)) return false;
        // the text: the block's text figure (the measurement as drawn); else none is made up
        size_t ti = parts.size();
        for (size_t i = 0; i < parts.size(); i++)
            if (parts[i].kind == Kind::Text) { ti = i; break; }
        if (ti == parts.size()) return false;
        // drop the block's own drawing of the dimension line (it is now the figure's line)
        auto on = [&](const Entity& e, Pt p, Pt q) {
            auto close_to = [](Pt u, Pt v) { return len2(sub(u, v)) < 1e-6 * std::max(1.0, len2(u)); };
            auto inside = [&](Pt x) {
                Pt pq = sub(q, p);
                double l = len2(pq);
                if (!(l > 0)) return false;
                double t = dot2(sub(x, p), pq) / (l * l);
                Pt f = {p.x + pq.x * t, p.y + pq.y * t};
                return t > -1e-9 && t < 1 + 1e-9 && close_to(f, x);
            };
            return e.kind == Kind::Line && inside(e.p[0]) && inside(e.p[1]);
        };
        Entity dim;
        dim.kind = Kind::Dim;
        dim.b = b;
        dim.b.pen_style = 1;
        dim.b.pen_width = 0;
        dim.b.flag = 0x2000;
        dim.sxf_mode = 0;
        Entity ln;
        ln.kind = Kind::Line;
        ln.b = b;
        ln.b.flag = 0x2000;
        ln.p[0] = a1; ln.p[1] = a2;
        Entity tx = parts[ti];
        tx.b.flag |= 0x4000;
        // SXF mode 0 (Jw_cad's own dimensions): Jw_cad draws the line and the text only, so the
        // extension lines stay ordinary lines (below) and the aux lines are left empty
        Entity e1 = ln, e2 = ln;
        e1.b.flag = e2.b.flag = 0;
        e1.p[0] = e1.p[1] = a1;
        e2.p[0] = e2.p[1] = a2;
        auto point = [&](Pt p) {
            Entity e;
            e.kind = Kind::Point;
            e.b = b;
            e.b.pen_style = 1;
            e.b.pen_width = 0;
            e.b.flag = 0;
            e.p[0] = p;
            return e;
        };
        dim.sub = {ln, tx, e1, e2, point(a1), point(a2), point(d1), point(d2)};
        std::vector<Entity> rest;
        for (size_t i = 0; i < parts.size(); i++) {
            if (i == ti) continue;
            const Entity& e = parts[i];
            if (on(e, a1, a2)) continue;
            rest.push_back(std::move(parts[i]));
        }
        emit(std::move(dim), c);
        for (Entity& e : rest) emit(std::move(e), c);
        return true;
    }
};

// Bounding box of figures (paper coordinates, blocks expanded by the measuring pass).
void bounds(const std::vector<Entity>& es, double& x0, double& y0, double& x1, double& y1) {
    auto add = [&](Pt p) {
        if (!std::isfinite(p.x) || !std::isfinite(p.y)) return;
        x0 = std::min(x0, p.x); y0 = std::min(y0, p.y); x1 = std::max(x1, p.x); y1 = std::max(y1, p.y);
    };
    for (const Entity& e : es) {
        switch (e.kind) {
            case Kind::Line: add(e.p[0]); add(e.p[1]); break;
            case Kind::Arc: {
                double a = e.r, b = e.r * e.flat;
                double ext = std::max(a, b);
                add({e.p[0].x - ext, e.p[0].y - ext}); add({e.p[0].x + ext, e.p[0].y + ext});
                break;
            }
            case Kind::Text: add(e.p[0]); add(e.p[1]); break;
            case Kind::Solid: if (e.b.pen_style < 101) for (auto& p : e.p) add(p); else { add({e.p[0].x - e.p[1].x, e.p[0].y - e.p[1].x}); add({e.p[0].x + e.p[1].x, e.p[0].y + e.p[1].x}); } break;
            default: add(e.p[0]);
        }
    }
}

double unit_mm(int insunits) {
    switch (insunits) {
        case 1: return 25.4;        // inches
        case 2: return 304.8;       // feet
        case 3: return 1609344;     // miles
        case 4: return 1;           // mm
        case 5: return 10;          // cm
        case 6: return 1000;        // m
        case 7: return 1e6;         // km
        case 8: return 25.4e-6;     // microinches
        case 9: return 0.0254;      // mils
        case 10: return 914.4;      // yards
        case 14: return 100;        // decimetres
        default: return 1;          // unitless / mm
    }
}

}  // namespace

int pen_for_aci(int aci) {
    static const int direct[10] = {2, 8, 4, 3, 1, 6, 5, 2, 9, 9};  // ACI 0..9 (0 = BYBLOCK: black)
    if (aci >= 0 && aci <= 9) return direct[aci];
    return pen_for_rgb(kAciRgb[aci & 0xFF]);
}

int pen_for_rgb(uint32_t rgb) {
    int best = 2;
    long long bd = -1;
    int r = int((rgb >> 16) & 0xFF), g = int((rgb >> 8) & 0xFF), b = int(rgb & 0xFF);
    for (const PenRgb& p : kPenRgb) {
        int pr = int((p.rgb >> 16) & 0xFF), pg = int((p.rgb >> 8) & 0xFF), pb = int(p.rgb & 0xFF);
        long long d = 1LL * (r - pr) * (r - pr) + 1LL * (g - pg) * (g - pg) + 1LL * (b - pb) * (b - pb);
        if (bd < 0 || d < bd) { bd = d; best = p.pen; }
    }
    return best;
}

int jw_line_style(const std::string& name, const std::vector<double>& pattern) {
    std::string u = dxf::upper(name);
    static const struct { const char* n; int s; } names[] = {
        {"CONTINUOUS", 1}, {"DASHED1", 2}, {"DASHED2", 3}, {"DASHED3", 4}, {"CENTER1", 5}, {"CENTER2", 6},
        {"PHANTOM1", 7}, {"PHANTOM2", 8}, {"DOT", 9}, {"RAND1", 11}, {"RAND2", 12}, {"RAND3", 13}, {"RAND4", 14},
        {"RAND5", 15}, {"LONG1", 16}, {"LONG2", 17}, {"LONG3", 18}, {"LONG4", 19},
    };
    for (auto& n : names)
        if (u == n.n) return n.s;
    if (!pattern.empty()) return style_by_pattern(pattern);
    // common AutoCAD names without a pattern in the file
    if (u.find("DOT") == 0) return 9;
    if (u.find("HIDDEN") == 0) return 2;
    if (u.find("DASHDOT") == 0 || u.find("CENTER") == 0) return 5;
    if (u.find("DIVIDE") == 0 || u.find("PHANTOM") == 0) return 7;
    if (u.find("DASH") == 0) return 3;
    return 1;
}

Drawing dxf_to_jww(const dxf::Document& doc, const Dxf2JwwOptions& o, Dxf2JwwReport& rep) {
    Drawing dw = new_drawing(o.format);
    rep.unit = o.unit > 0 ? o.unit : unit_mm(doc.insunits);
    if (o.unit <= 0 && doc.insunits != 0 && doc.insunits != 4)
        rep.notes.push_back("drawing units ($INSUNITS " + std::to_string(doc.insunits) + ") converted to millimetres (x" + std::to_string(rep.unit) + ")");
    const bool jws = o.format == "jws";
    Pt paper = paper_size(o.paper);
    double ox = (o.center || jws) ? 0 : paper.x / 2, oy = (o.center || jws) ? 0 : paper.x / 2 / std::sqrt(2.0);

    // measuring pass: extents in millimetres (blocks expanded)
    double x0 = 1e300, y0 = 1e300, x1 = -1e300, y1 = -1e300;
    {
        Drawing tmp = new_drawing(o.format);
        Dxf2JwwReport r2;
        Converter m(doc, o, r2, tmp, true);
        m.run(Aff::scale(rep.unit));
        bounds(tmp.ents, x0, y0, x1, y1);
    }
    bool empty = x0 > x1;
    double shift_x = 0, shift_y = 0;  // --fit: DXF millimetres added before scaling
    double N = o.scale;
    if (!(N > 0)) {
        static const double usual[] = {1, 2, 2.5, 5, 10, 20, 25, 30, 40, 50, 60, 100, 150, 200, 250, 300, 400, 500, 600,
                                       1000, 1200, 1500, 2000, 2500, 3000, 4000, 5000, 6000, 10000, 20000, 25000, 50000, 100000};
        N = 0;
        double W = paper.x, H = paper.y;
        auto fits = [&](double n, bool by_size) {
            if (empty) return true;
            if (by_size || o.fit || jws) return (x1 - x0) <= W * n && (y1 - y0) <= H * n;
            double lx = o.center ? -W * n / 2 : 0, ly = o.center ? -H * n / 2 : 0;
            return x0 >= lx && y0 >= ly && x1 <= lx + W * n && y1 <= ly + H * n;
        };
        for (double n : usual) if (fits(n, false)) { N = n; break; }
        if (N == 0) {
            for (double n : usual) if (fits(n, true)) { N = n; break; }
            if (N == 0) N = std::pow(10, std::ceil(std::log10(std::max((x1 - x0) / W, (y1 - y0) / H))));
            if (!jws && !o.fit)
                rep.notes.push_back("the drawing does not lie on the sheet from the DXF origin; scale 1/" + std::to_string(int(N)) +
                                    " fits its size (use --fit to move it onto the sheet)");
        }
    }
    rep.scale = N;
    if (o.fit && !empty && !jws) {
        double W = paper.x * N, H = paper.y * N;
        double cx = o.center ? 0 : W / 2, cy = o.center ? 0 : H / 2;
        shift_x = cx - (x0 + x1) / 2;
        shift_y = cy - (y0 + y1) / 2;
    }
    if (!jws) dw.paper = o.paper;
    for (auto& g : dw.groups) g.scale = N;

    // DXF -> paper millimetres: (x * unit + shift) / N - origin (jww2dxf: (x + origin) * N)
    Aff top = Aff::move(-ox, -oy) * Aff::scale(1 / N) * Aff::move(shift_x, shift_y) * Aff::scale(rep.unit);
    Converter cv(doc, o, rep, dw, false);
    cv.run(top);

    // layers and groups: the write layer of each group used is its first layer; hidden layers
    std::set<int> used_groups;
    for (auto& [key, s] : cv.slot_) used_groups.insert(s / 16);
    int first_slot = cv.slot_.empty() ? 0 : 256;
    for (auto& [key, s] : cv.slot_) first_slot = std::min(first_slot, s);
    for (int g = 0; g < 16; g++) {
        auto& G = dw.groups[g];
        int wl = -1;
        for (int l = 0; l < 16 && wl < 0; l++)
            if (cv.slot_layer_.count(g * 16 + l)) wl = l;
        for (int l = 0; l < 16; l++) G.layers[l].state = 2;
        if (wl < 0) wl = 0;
        G.write_layer = uint32_t(wl);
        G.layers[wl].state = 3;
        G.state = 2;
        for (auto& [s, name] : cv.slot_layer_) {
            if (s / 16 != g) continue;
            const dxf::Layer* L = doc.layer(name);
            bool off = L && (L->color < 0 || (L->flags & 1));
            if (off && s % 16 != wl) G.layers[s % 16].state = 0;
        }
    }
    dw.write_glayer = uint32_t(first_slot / 16);
    dw.groups[dw.write_glayer].state = 3;
    rep.layers = cv.slot_.size();
    if (cv.folded_) rep.notes.push_back("more than 256 layers: " + std::to_string(cv.folded_) + " further layers were put on layer group F, layer F");
    if (cv.uses_lineweights()) {
        // widths in 1/100 mm (Ver.6.00+: -(previous maximum width + 200)); pen defaults as Jw_cad's dots at 300 dpi
        dw.max_draw_width = -300;
        static const uint32_t w[10] = {8, 8, 17, 25, 34, 42, 51, 59, 68, 8};
        for (int n = 0; n <= 9; n++) dw.pens[n].prt_width = w[n];
    }
    rep.figures = dw.ents.size();
    if (jws) update_jws_extent(dw);
    else if (o.setting_texts) append_setting_texts(dw);
    return dw;
}

}  // namespace jww
