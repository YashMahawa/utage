// Shaping, font fallback and a glyph atlas with pre-blurred copies.
//
// Glow and exit blur are baked per glyph: blurring is linear, so a line drawn
// from blurred glyphs equals the blurred line, without any blur pass per frame.
#pragma once
#include "fontsys.hpp"
#include "gfx.hpp"
#include <memory>
#include <unordered_map>

struct Style {
    float size = 16;           // logical px
    int weight = 400, round = 30, opsz = 0;
    bool tabular = false, user = false; // user: the lyric typeface chosen in settings
    bool operator==(const Style&) const = default;
};
struct Face;
struct Glyph { Face* face; uint32_t id; float x, y, adv; int cluster; };
struct Shaped {
    std::vector<Glyph> glyphs; // visual order, logical px
    float width = 0;
    bool rtl = false, joined = false; // joined: letters connect and must not be split apart
};
// Pre-blurred versions of a glyph.
enum Level : int { Sharp = 0, Blur1, Blur2, Blur3, Blur4, Glow, Height, kLevels };

class Text {
public:
    explicit Text(Gfx& g);
    ~Text();
    bool init();
    void reset();                                        // drop glyphs and shapes
    const Shaped& shape(std::string_view s, const Style& st, int rtl = -1);
    float width(std::string_view s, const Style& st) { return shape(s, st).width; }
    float ascent(const Style& st);
    float height(const Style& st);                       // ascent + descent
    void glyph(const Glyph& g, const Style& st, float x, float baseline, Vec4 a, Vec4 b, int level = Sharp, float grow = 1, float line = 1, float rest = -1e9f);
    bool warming = false;                                // rasterise only, draw nothing
    void draw(const Shaped& s, const Style& st, float x, float baseline, Vec4 c, int level = Sharp);
    // Top-left positioned; align 0 left, 0.5 centre, 1 right within maxW. Elides.
    float put(std::string_view s, const Style& st, float x, float y, Vec4 c, float maxW = 0, float align = 0);
    std::vector<std::string> wrap(std::string_view s, const Style& st, float maxW);
    void glassText(std::string_view s, const Style& st, float x, float baseline, float alpha);
    // A square drawing cached in the atlas next to the glyphs.
    void sprite(uint32_t id, float cx, float cy, float size, Vec4 c, float grow, const std::function<void(int, std::vector<uint8_t>&)>& paint);
    static std::vector<std::string> families();
    size_t cached() const { return shapes.size(); }

private:
    struct Slot { float u0, v0, u1, v1, w, h, left, top; bool empty; };
    struct Key { Face* f; uint32_t id; uint32_t size; uint16_t sub; uint16_t level; bool operator==(const Key&) const = default; };
    struct KeyHash { size_t operator()(const Key& k) const { size_t h = reinterpret_cast<size_t>(k.f) >> 4; h = h * 1000003 ^ k.id; h = h * 1000003 ^ k.size; return h * 1000003 ^ (size_t(k.sub) << 8 | k.level); } };
    Gfx& gfx;
    void* ft = nullptr;
    std::unordered_map<std::string, std::unique_ptr<Face>> faces;
    std::unordered_map<std::string, Shaped> shapes;
    std::unordered_map<Key, Slot, KeyHash> slots;
    std::unordered_map<std::string, std::string> fallbacks;
    int penX = 1, penY = 1, rowH = 0;
    std::string userFile; int userIndex = 0; std::string userName = "\x01";
    int faceIndex(const fontsys::File& f);
    Face* primary(const Style& st);
    Face* open(const std::string& file, int index, const Style& st, bool ours);
    Face* covering(char32_t c, const Style& st);
    const Slot& slot(const Glyph& g, float px, int sub, int level);
    bool place(int w, int h, int& x, int& y);
};
