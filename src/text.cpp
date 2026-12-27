#include "text.hpp"
#include "settings.hpp"
#include <fribidi.h>
#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_MULTIPLE_MASTERS_H
#include FT_OUTLINE_H
#include <hb-ft.h>
#include <hb.h>
#include <cstring>

struct Face {
    FT_Face ft = nullptr;
    hb_font_t* hb = nullptr;
    float size = 0;
    float asc = 0, desc = 0; // per em
    void setSize(float px) {
        if (px == size) return;
        size = px;
        FT_Set_Char_Size(ft, FT_F26Dot6(std::lround(px * 64)), 0, 72, 72);
        hb_ft_font_changed(hb);
    }
    ~Face() { hb_font_destroy(hb); FT_Done_Face(ft); }
};

Text::Text(Gfx& g) : gfx(g) {}
Text::~Text() { slots.clear(); shapes.clear(); faces.clear(); if (ft) FT_Done_FreeType(static_cast<FT_Library>(ft)); }
bool Text::init() {
    FT_Library l;
    if (FT_Init_FreeType(&l)) return false;
    ft = l;
    return primary(Style{}) != nullptr;
}
void Text::reset() {
    slots.clear(); shapes.clear();
    penX = penY = 1; rowH = 0;
    gfx.atlasClear();
    if (faces.size() > 14) faces.clear();
}

Face* Text::open(const std::string& file, int index, const Style& st, bool ours) {
    char tag[64];
    snprintf(tag, sizeof tag, "|%d|%d|%d|%d", index, st.weight / 10, ours ? st.round : 0, ours ? st.opsz : 0);
    const std::string key = file + tag;
    if (auto it = faces.find(key); it != faces.end()) return it->second.get();
    FT_Face f;
    if (FT_New_Face(static_cast<FT_Library>(ft), file.c_str(), index, &f)) return nullptr;
    FT_MM_Var* mm = nullptr;
    if (!FT_Get_MM_Var(f, &mm)) {
        std::vector<FT_Fixed> c(mm->num_axis);
        for (unsigned i = 0; i < mm->num_axis; i++) {
            const auto& a = mm->axis[i];
            double v = a.def / 65536.0;
            if (a.tag == FT_MAKE_TAG('w', 'g', 'h', 't')) v = st.weight;
            else if (a.tag == FT_MAKE_TAG('R', 'O', 'N', 'D')) v = st.round;
            else if (a.tag == FT_MAKE_TAG('o', 'p', 's', 'z')) v = st.opsz ? st.opsz : st.size;
            c[i] = std::clamp(FT_Fixed(v * 65536), a.minimum, a.maximum);
        }
        FT_Set_Var_Design_Coordinates(f, mm->num_axis, c.data());
        FT_Done_MM_Var(static_cast<FT_Library>(ft), mm);
    }
    auto face = std::make_unique<Face>();
    face->ft = f;
    face->hb = hb_ft_font_create_referenced(f);
    hb_ft_font_set_load_flags(face->hb, FT_LOAD_NO_HINTING | FT_LOAD_NO_BITMAP);
    face->asc = float(f->ascender) / f->units_per_EM;
    face->desc = float(-f->descender) / f->units_per_EM;
    return (faces[key] = std::move(face)).get();
}

Face* Text::primary(const Style& st) {
    if (st.user && !S.font.empty()) {
        if (userName != S.font) {
            userName = S.font;
            const auto f = fontsys::match(S.font, 400);
            userFile = f.path; userIndex = faceIndex(f);
        }
        if (!userFile.empty()) if (Face* f = open(userFile, userIndex, st, false)) return f;
    }
    static const std::string file = assetPath("GoogleSansFlex.ttf").string();
    return open(file, 0, st, true);
}

int Text::faceIndex(const fontsys::File& f) {
    if (f.name.empty()) return f.index;
    FT_Face t;
    for (int i = 0, n = 1; i < n; i++) {
        if (FT_New_Face(static_cast<FT_Library>(ft), f.path.c_str(), i, &t)) break;
        n = int(t->num_faces);
        const char* ps = FT_Get_Postscript_Name(t);
        const bool same = ps && f.name == ps;
        FT_Done_Face(t);
        if (same) return i;
    }
    return 0;
}

Face* Text::covering(char32_t c, const Style& st) {
    // One lookup per 128-character block and weight class is plenty.
    const std::string key = std::to_string(c >= 0x3400 && c < 0x9fff ? 0x3400 >> 7 : c >> 7) + (st.weight >= 600 ? "b" : "r");
    auto it = fallbacks.find(key);
    if (it == fallbacks.end()) {
        const auto f = fontsys::covering(c, st.weight);
        it = fallbacks.emplace(key, f.path.empty() ? std::string() : std::to_string(faceIndex(f)) + ":" + f.path).first;
    }
    if (it->second.empty()) return nullptr;
    const size_t colon = it->second.find(':');
    return open(it->second.substr(colon + 1), atoi(it->second.c_str()) & 0xffff, st, false);
}
std::vector<std::string> Text::families() { return fontsys::families(); }

static bool isMark(char32_t c) {
    const auto t = fribidi_get_bidi_type(c);
    return t == FRIBIDI_TYPE_NSM || c == 0x200d || c == 0x200c || (c >= 0xfe00 && c <= 0xfe0f)
        || (c >= 0x900 && c < 0xe00 && ((c & 0x7f) >= 0x3e && (c & 0x7f) <= 0x4d)); // Indic vowel signs
}

const Shaped& Text::shape(std::string_view s, const Style& st, int rtl) {
    char head[80];
    snprintf(head, sizeof head, "%d|%d|%d|%d|%d|%d|%d|", int(st.size * gfx.scale * 64), int(gfx.scale * 1000), st.weight, st.round, st.opsz, st.tabular | st.user << 1, rtl);
    std::string key = head;
    key += s;
    if (auto it = shapes.find(key); it != shapes.end()) return it->second;
    if (shapes.size() > 6000) shapes.clear();
    Shaped out;
    const std::u32string u = toU32(s);
    const int n = int(u.size());
    const float px = st.size * gfx.scale, inv = 1 / (64 * gfx.scale);
    if (n) {
        // Embedding levels give both the direction of each run and their order.
        std::vector<FriBidiCharType> types(n);
        std::vector<FriBidiLevel> levels(n);
        std::vector<FriBidiStrIndex> map(n);
        fribidi_get_bidi_types((const FriBidiChar*)u.data(), n, types.data());
        FriBidiParType base = rtl < 0 ? FRIBIDI_PAR_ON : rtl ? FRIBIDI_PAR_RTL : FRIBIDI_PAR_LTR;
        std::vector<FriBidiBracketType> br(n);
        fribidi_get_bracket_types((const FriBidiChar*)u.data(), n, types.data(), br.data());
        [[maybe_unused]] auto lv = fribidi_get_par_embedding_levels_ex(types.data(), br.data(), n, &base, levels.data());
        out.rtl = base == FRIBIDI_PAR_RTL || base == FRIBIDI_PAR_WRTL;
        Face* main = primary(st);
        struct Run { int from, to; Face* face; int level; hb_script_t script; };
        std::vector<Run> runs;
        auto* funcs = hb_unicode_funcs_get_default();
        for (int i = 0; i < n; i++) {
            hb_script_t sc = hb_unicode_script(funcs, u[i]);
            const bool soft = sc == HB_SCRIPT_COMMON || sc == HB_SCRIPT_INHERITED || sc == HB_SCRIPT_UNKNOWN;
            Face* f = main;
            if (!FT_Get_Char_Index(main->ft, u[i])) {
                if (!runs.empty() && (isMark(u[i]) || FT_Get_Char_Index(runs.back().face->ft, u[i]))) f = runs.back().face;
                else if (Face* c = covering(u[i], st)) f = c;
            } else if (!runs.empty() && isMark(u[i])) f = runs.back().face;
            if (!runs.empty() && runs.back().face == f && runs.back().level == levels[i] && (soft || runs.back().script == sc || runs.back().script == HB_SCRIPT_COMMON)) {
                runs.back().to = i + 1;
                if (!soft) runs.back().script = sc;
            } else runs.push_back({i, i + 1, f, levels[i], soft ? HB_SCRIPT_COMMON : sc});
        }
        int top = 0;
        for (auto& r : runs) top = std::max(top, r.level);
        for (int l = top; l > 0; l--)
            for (size_t i = 0; i < runs.size();) {
                size_t j = i;
                while (j < runs.size() && runs[j].level >= l) j++;
                if (j > i) std::reverse(runs.begin() + long(i), runs.begin() + long(j));
                i = std::max(j, i + 1);
            }
        hb_buffer_t* buf = hb_buffer_create();
        float x = 0;
        for (auto& r : runs) {
            r.face->setSize(px);
            hb_buffer_clear_contents(buf);
            hb_buffer_add_utf32(buf, (const uint32_t*)u.data(), n, unsigned(r.from), r.to - r.from);
            hb_buffer_set_direction(buf, r.level & 1 ? HB_DIRECTION_RTL : HB_DIRECTION_LTR);
            if (r.script != HB_SCRIPT_COMMON) hb_buffer_set_script(buf, r.script);
            hb_buffer_set_cluster_level(buf, HB_BUFFER_CLUSTER_LEVEL_MONOTONE_GRAPHEMES);
            hb_buffer_guess_segment_properties(buf);
            const hb_feature_t feat[] = {{HB_TAG('t', 'n', 'u', 'm'), 1, 0, unsigned(-1)}};
            hb_shape(r.face->hb, buf, feat, st.tabular ? 1 : 0);
            unsigned count;
            auto* info = hb_buffer_get_glyph_infos(buf, &count);
            auto* pos = hb_buffer_get_glyph_positions(buf, &count);
            for (unsigned i = 0; i < count; i++) {
                out.glyphs.push_back({r.face, info[i].codepoint, x + pos[i].x_offset * inv, -pos[i].y_offset * inv, pos[i].x_advance * inv, int(info[i].cluster)});
                x += pos[i].x_advance * inv;
            }
            for (auto sc : {HB_SCRIPT_ARABIC, HB_SCRIPT_SYRIAC, HB_SCRIPT_NKO, HB_SCRIPT_MONGOLIAN, HB_SCRIPT_DEVANAGARI, HB_SCRIPT_BENGALI, HB_SCRIPT_GURMUKHI}) out.joined |= r.script == sc;
        }
        hb_buffer_destroy(buf);
        out.width = x;
    }
    return shapes.emplace(std::move(key), std::move(out)).first->second;
}

float Text::ascent(const Style& st) { return primary(st)->asc * st.size; }
float Text::height(const Style& st) { Face* f = primary(st); return (f->asc + f->desc) * st.size; }

bool Text::place(int w, int h, int& x, int& y) {
    if (penX + w + 1 > gfx.atlasSize) { penX = 1; penY += rowH + 1; rowH = 0; }
    if (penY + h + 1 > gfx.atlasSize) return false;
    x = penX; y = penY;
    penX += w + 1; rowH = std::max(rowH, h);
    return true;
}

static std::vector<uint8_t> blurred(const std::vector<uint8_t>& src, int w, int h, float sigma, int div, int pad, int& ow, int& oh, float gain) {
    ow = (w + 2 * pad + div - 1) / div; oh = (h + 2 * pad + div - 1) / div;
    std::vector<float> a(size_t(ow) * oh), b(a.size());
    for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) a[size_t((y + pad) / div) * ow + (x + pad) / div] += src[size_t(y) * w + x];
    const float s = sigma / div;
    const int R = std::max(1, int(std::ceil(s * 3)));
    std::vector<float> k(R + 1);
    float sum = 0;
    for (int i = 0; i <= R; i++) { k[i] = std::exp(-i * i / (2 * s * s)); sum += i ? 2 * k[i] : k[i]; }
    for (int y = 0; y < oh; y++) for (int x = 0; x < ow; x++) {
        float v = 0;
        for (int i = std::max(-R, -x); i <= R && x + i < ow; i++) v += a[size_t(y) * ow + x + i] * k[std::abs(i)];
        b[size_t(y) * ow + x] = v / sum;
    }
    std::vector<uint8_t> out(a.size());
    for (int y = 0; y < oh; y++) for (int x = 0; x < ow; x++) {
        float v = 0;
        for (int i = std::max(-R, -y); i <= R && y + i < oh; i++) v += b[size_t(y + i) * ow + x] * k[std::abs(i)];
        out[size_t(y) * ow + x] = uint8_t(clampf(v / sum / float(div * div) * gain + 0.5f, 0, 255));
    }
    return out;
}

const Text::Slot& Text::slot(const Glyph& g, float px, int sub, int level) {
    const Key key{g.face, g.id, uint32_t(std::lround(px * 64)), uint16_t(sub), uint16_t(level)};
    if (auto it = slots.find(key); it != slots.end()) return it->second;
    g.face->setSize(px);
    Slot s{};
    s.empty = true;
    FT_Face f = g.face->ft;
    if (!FT_Load_Glyph(f, g.id, FT_LOAD_NO_HINTING | FT_LOAD_NO_BITMAP)) {
        if (f->glyph->format == FT_GLYPH_FORMAT_OUTLINE) FT_Outline_Translate(&f->glyph->outline, sub * 16, 0);
        FT_Render_Glyph(f->glyph, FT_RENDER_MODE_NORMAL);
        const auto& bm = f->glyph->bitmap;
        const int w = int(bm.width), h = int(bm.rows);
        if (w && h && bm.pixel_mode == FT_PIXEL_MODE_GRAY) {
            std::vector<uint8_t> a(size_t(w) * h);
            for (int y = 0; y < h; y++) memcpy(&a[size_t(y) * w], bm.buffer + y * bm.pitch, size_t(w));
            const float left = float(f->glyph->bitmap_left), top = float(f->glyph->bitmap_top);
            int ow = w, oh = h, div = 1, pad = 0;
            if (level != Sharp) {
                static const float sig[] = {0, 0.034f, 0.068f, 0.102f, 0.14f, 0.21f, 0.078f};
                const float sigma = std::max(0.8f, sig[level] * px);
                div = 1;
                while (div < 16 && sigma / (div * 2) >= 1.6f) div *= 2;
                if (level == Height) div = std::max(1, std::min(div, 4));
                pad = (int(std::ceil(sigma * 2.7f)) + div - 1) / div * div;
                // Glow is a bright rim hugging the letter inside a faint, still narrow halo. Neighbours add up,
                // so a wide halo would turn into fog between and inside letters.
                constexpr float kRim = 1.0f, kHalo = 0.65f, kTight = 0.36f;
                auto wide = blurred(a, w, h, sigma, div, pad, ow, oh, level == Glow ? kHalo : 1.f);
                if (level == Glow) {
                    int rw, rh;
                    const auto rim = blurred(a, w, h, std::max(0.7f, sigma * kTight), div, pad, rw, rh, kRim);
                    for (size_t i = 0; i < wide.size() && i < rim.size(); i++) wide[i] = uint8_t(std::min(255, wide[i] + rim[i]));
                }
                a.swap(wide);
            }
            int x, y;
            if (!place(ow, oh, x, y)) {
                gfx.flush(); // what is queued still points at the old atlas
                slots.clear(); penX = penY = 1; rowH = 0;
                gfx.atlasClear();
                if (!place(ow, oh, x, y)) return slots[key] = s;
            }
            gfx.atlasUpload(x, y, ow, oh, a.data());
            const float n = float(gfx.atlasSize);
            s = {x / n, y / n, (x + ow) / n, (y + oh) / n, float(ow * div), float(oh * div), left - pad, top + pad, false};
        }
    }
    return slots[key] = s;
}

void Text::glyph(const Glyph& g, const Style& st, float x, float base, Vec4 a, Vec4 b, int level, float grow, float line, float rest) {
    if (!warming && a.a <= 0.002f && b.a <= 0.002f) return;
    const float sc = gfx.scale, px = st.size * sc;
    const float dx = (x + g.x * line) * sc + gfx.ox, dy = (base + g.y * line) * sc + gfx.oy;
    // Quarter-pixel columns keep letter spacing even without hinting.
    // A line that is growing keeps the columns it will rest on, or every letter
    // would hop between them at its own moment.
    const float rx = rest > -1e8f ? (rest + g.x) * sc + gfx.ox : dx;
    const float fx = std::floor(rx * 4 + 0.5f) / 4, ix = std::floor(fx);
    const int sub = level == Sharp ? int((fx - ix) * 4) & 3 : 0;
    const Slot& s = slot(g, px, sub, level);
    if (s.empty || warming) return;
    const float k = grow * line, pen = level == Sharp ? dx + ix - rx : dx;
    Rect r{pen + s.left * k + g.adv * sc * line * (1 - grow) / 2, dy - s.top * k, s.w * k, s.h * k};
    r = {(r.x - gfx.ox) / sc, (r.y - gfx.oy) / sc, r.w / sc, r.h / sc};
    const float uv[4] = {s.u0, s.v0, s.u1, s.v1};
    gfx.push(ShGlyph, r, a, b, {}, {}, uv);
}
void Text::draw(const Shaped& s, const Style& st, float x, float base, Vec4 c, int level) {
    base = (std::round(base * gfx.scale + gfx.oy) - gfx.oy) / gfx.scale;
    for (auto& g : s.glyphs) glyph(g, st, x, base, c, c, level);
}
float Text::put(std::string_view str, const Style& st, float x, float y, Vec4 c, float maxW, float align) {
    const Shaped* s = &shape(str, st);
    if (maxW > 0 && s->width > maxW) {
        std::u32string u = toU32(str);
        size_t lo = 0, hi = u.size();
        while (lo < hi) { size_t m = (lo + hi + 1) / 2; if (shape(rtrim(toU8(u.substr(0, m))) + "…", st).width <= maxW) lo = m; else hi = m - 1; }
        s = &shape(rtrim(toU8(u.substr(0, lo))) + "…", st);
    }
    if (align > 0) x += (maxW - s->width) * align;
    draw(*s, st, x, y + ascent(st), c);
    return s->width;
}
std::vector<std::string> Text::wrap(std::string_view s, const Style& st, float maxW) {
    std::vector<std::string> out;
    std::string row, word;
    std::istringstream in{std::string(s)};
    while (in >> word) {
        const std::string next = row.empty() ? word : row + " " + word;
        if (!row.empty() && width(next, st) > maxW) { out.push_back(row); row = word; } else row = next;
    }
    if (!row.empty()) out.push_back(row);
    return out;
}
void Text::glassText(std::string_view str, const Style& st, float x, float base, float alpha) {
    const Shaped& s = shape(str, st);
    const float sc = gfx.scale, px = st.size * sc;
    for (auto& g : s.glyphs) {
        const Slot sharp = slot(g, px, 0, Sharp), soft = slot(g, px, 0, Height);
        if (sharp.empty || soft.empty) continue;
        const float dx = std::round((x + g.x) * sc + gfx.ox) + sharp.left, dy = std::round(base * sc + gfx.oy) - sharp.top;
        const float uv[4] = {sharp.u0, sharp.v0, sharp.u1, sharp.v1};
        // Matching window inside the padded, softened copy.
        const float kx = (soft.u1 - soft.u0) / soft.w, ky = (soft.v1 - soft.v0) / soft.h;
        const float ax = soft.u0 + (sharp.left - soft.left) * kx, ay = soft.v0 + (soft.top - sharp.top) * ky;
        gfx.push(ShGlassGlyph, {(dx - gfx.ox) / sc, (dy - gfx.oy) / sc, sharp.w / sc, sharp.h / sc}, white(alpha), white(alpha), {}, {ax, ay, ax + sharp.w * kx, ay + sharp.h * ky}, uv);
    }
}

void Text::sprite(uint32_t id, float cx, float cy, float size, Vec4 c, float grow, const std::function<void(int, std::vector<uint8_t>&)>& paint) {
    const float sc = gfx.scale;
    const int px = std::max(4, int(std::lround(size * sc)));
    const Key key{nullptr, id, uint32_t(px), 0, 0};
    auto it = slots.find(key);
    if (it == slots.end()) {
        std::vector<uint8_t> a(size_t(px) * px);
        paint(px, a);
        int x, y;
        if (!place(px, px, x, y)) { gfx.flush(); slots.clear(); penX = penY = 1; rowH = 0; gfx.atlasClear(); if (!place(px, px, x, y)) return; }
        gfx.atlasUpload(x, y, px, px, a.data());
        const float n = float(gfx.atlasSize);
        it = slots.emplace(key, Slot{x / n, y / n, (x + px) / n, (y + px) / n, float(px), float(px), 0, 0, false}).first;
    }
    const Slot& s = it->second;
    float x = cx * sc + gfx.ox - px / 2.f, y = cy * sc + gfx.oy - px / 2.f;
    if (std::fabs(grow - 1) < 0.004f) { x = std::round(x); y = std::round(y); grow = 1; }
    x += px * (1 - grow) / 2; y += px * (1 - grow) / 2;
    const float uv[4] = {s.u0, s.v0, s.u1, s.v1};
    gfx.push(ShGlyph, {(x - gfx.ox) / sc, (y - gfx.oy) / sc, px * grow / sc, px * grow / sc}, c, c, {}, {}, uv);
}
