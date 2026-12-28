#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_JPEG
#define STBI_ONLY_PNG
#define STBI_MAX_DIMENSIONS 8192
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
#include "stb_image.h"
#pragma GCC diagnostic pop
#include "art.hpp"
#include <chrono>
#include <set>
#include "match.hpp"
#include "youtube.hpp"
#include "json.hpp"
#include "net.hpp"
#include "settings.hpp"
#ifdef UTAGE_WEBP
#include <webp/decode.h>
#endif

constexpr double kMotionWait = 1.5;

// Area-average reduction: one clean step from any size, no shimmer.
static std::vector<uint8_t> shrink(const uint8_t* s, int sw, int sh, int stride, int dw, int dh) {
    std::vector<uint8_t> out(size_t(dw) * dh * 4);
    std::vector<float> row(size_t(dw) * 4), acc(size_t(dw) * 4);
    const double fx = double(sw) / dw, fy = double(sh) / dh;
    auto line = [&](int y) {
        const uint8_t* p = s + size_t(y) * stride;
        for (int x = 0; x < dw; x++) {
            const double a = x * fx, b = (x + 1) * fx;
            float c[4] = {}; 
            for (int i = int(a); i < b && i < sw; i++) {
                const float w = float(std::min(b, i + 1.0) - std::max(a, double(i)));
                for (int k = 0; k < 4; k++) c[k] += p[i * 4 + k] * w;
            }
            for (int k = 0; k < 4; k++) row[x * 4 + k] = c[k] / float(fx);
        }
    };
    int have = -1;
    for (int y = 0; y < dh; y++) {
        const double a = y * fy, b = (y + 1) * fy;
        std::fill(acc.begin(), acc.end(), 0.f);
        for (int j = int(a); j < b && j < sh; j++) {
            if (have != j) { line(j); have = j; }
            const float w = float((std::min(b, j + 1.0) - std::max(a, double(j))) / fy);
            for (size_t k = 0; k < acc.size(); k++) acc[k] += row[k] * w;
        }
        for (size_t k = 0; k < acc.size(); k++) out[size_t(y) * dw * 4 + k] = uint8_t(clampf(acc[k] + 0.5f, 0, 255));
    }
    return out;
}

std::shared_ptr<Image> decodeImage(const std::string& b, int maxSide) {
    if (b.size() < 16) return nullptr;
    auto img = std::make_shared<Image>();
    int w = 0, h = 0;
    uint8_t* px = nullptr;
    bool webp = false;
#ifdef UTAGE_WEBP
    if (!b.compare(0, 4, "RIFF") && !b.compare(8, 4, "WEBP")) { px = WebPDecodeRGBA((const uint8_t*)b.data(), b.size(), &w, &h); webp = true; }
#endif
    if (!webp) { int n; px = stbi_load_from_memory((const stbi_uc*)b.data(), int(b.size()), &w, &h, &n, 4); }
    if (!px) return nullptr;
    // Centre crop to a square, then reduce to the size it is shown at.
    const int side = std::min(w, h);
    const uint8_t* at = px + (size_t((h - side) / 2) * w + (w - side) / 2) * 4;
    const int target = std::min(side, maxSide);
    img->w = img->h = target;
    img->wide = w > h * 1.2;
    img->px = shrink(at, side, side, w * 4, target, target);
#ifdef UTAGE_WEBP
    if (webp) WebPFree(px); else
#endif
    stbi_image_free(px);
    return img;
}

// Covers made of a single strong hue would fill the room with one flat colour.
// Those are opened up: neighbouring hues drift through, the chroma comes off
// its ceiling and light and dark are pulled apart. Everything is weighted by
// how single-hued the cover is, so varied covers pass through untouched.
static void enrich(std::vector<float>& px) {
    struct Lab { float L, a, b; };
    const size_t n = px.size() / 4;
    std::vector<Lab> lab(n);
    auto lin = [](float v) { v /= 255; return v <= 0.04045f ? v / 12.92f : std::pow((v + 0.055f) / 1.055f, 2.4f); };
    auto enc = [](float v) { v = clampf(v, 0, 1); return 255 * (v <= 0.0031308f ? v * 12.92f : 1.055f * std::pow(v, 1 / 2.4f) - 0.055f); };
    float sx = 0, sy = 0, sum = 0, light = 0;
    for (size_t i = 0; i < n; i++) {
        const float r = lin(px[i * 4]), g = lin(px[i * 4 + 1]), b = lin(px[i * 4 + 2]);
        const float l = std::cbrt(0.4122215f * r + 0.5363325f * g + 0.0514460f * b), m = std::cbrt(0.2119035f * r + 0.6806995f * g + 0.1073970f * b), t = std::cbrt(0.0883025f * r + 0.2817188f * g + 0.6299787f * b);
        lab[i] = {0.2104543f * l + 0.7936178f * m - 0.0040720f * t, 1.9779985f * l - 2.4285922f * m + 0.4505937f * t, 0.0259040f * l + 0.7827718f * m - 0.8086758f * t};
        sx += lab[i].a; sy += lab[i].b; sum += std::hypot(lab[i].a, lab[i].b); light += lab[i].L;
    }
    const float chroma = sum / n, mean = light / n, one = sum > 0 ? std::hypot(sx, sy) / sum : 0;
    const float k = smooth((one - 0.86f) / 0.11f) * smooth((chroma - 0.07f) / 0.07f);
    if (k <= 0) return;
    for (size_t i = 0; i < n; i++) {
        const float u = float(i % kThumb) / kThumb, v = float(i / kThumb) / kThumb;
        float c = std::hypot(lab[i].a, lab[i].b), h = std::atan2(lab[i].b, lab[i].a);
        const float drift = std::sin(u * 4.4f + v * 2.3f + 0.4f) * 0.65f + std::sin(v * 5.2f - u * 1.9f + 2.1f) * 0.35f;
        const float depth = std::sin(u * 3.1f - v * 4.6f + 1.2f);
        // Yellow turns muddy towards green, so warm colours lean to amber instead.
        const float sour = std::exp(-std::pow((h - 1.95f) / 0.55f, 2.f));
        h += k * (drift > 0 ? mixf(0.8f, 0.06f, sour) : 0.8f) * drift;
        const float knee = 0.09f, over = std::max(0.f, c - knee);
        c = mixf(c, std::min(c, knee) + 0.05f * (1 - std::exp(-over / 0.05f)), k);
        const float L = clampf(mixf(lab[i].L, mean + (lab[i].L - mean) * 1.25f + 0.1f * depth, k), 0.08f, 0.86f);
        const float a = c * std::cos(h), b = c * std::sin(h);
        const float l = std::pow(L + 0.3963378f * a + 0.2158038f * b, 3.f), m = std::pow(L - 0.1055613f * a - 0.0638542f * b, 3.f), t = std::pow(L - 0.0894842f * a - 1.2914855f * b, 3.f);
        px[i * 4] = enc(4.0767417f * l - 3.3077116f * m + 0.2309699f * t);
        px[i * 4 + 1] = enc(-1.2684380f * l + 2.6097574f * m - 0.3413194f * t);
        px[i * 4 + 2] = enc(-0.0041961f * l - 0.7034186f * m + 1.7076147f * t);
    }
}

Thumb blurThumb(const uint8_t* rgba, int w, int h, int stride) {
    std::vector<uint8_t> small = w == kThumb && h == kThumb ? std::vector<uint8_t>(rgba, rgba + size_t(stride) * h) : shrink(rgba, w, h, stride, kThumb, kThumb);
    constexpr int R = 14;
    float k[R + 1], sum = 0;
    for (int i = 0; i <= R; i++) { k[i] = std::exp(-i * i / (2 * 5.4f * 5.4f)); sum += i ? 2 * k[i] : k[i]; }
    std::vector<float> a(small.begin(), small.end()), b(a.size());
    for (int pass = 0; pass < 2; pass++) {
        for (int y = 0; y < kThumb; y++) for (int x = 0; x < kThumb; x++) for (int c = 0; c < 4; c++) {
            float v = 0;
            for (int i = -R; i <= R; i++) {
                const int xx = pass ? x : std::clamp(x + i, 0, kThumb - 1), yy = pass ? std::clamp(y + i, 0, kThumb - 1) : y;
                v += a[(yy * kThumb + xx) * 4 + c] * k[std::abs(i)];
            }
            b[(y * kThumb + x) * 4 + c] = v / sum;
        }
        a.swap(b);
    }
    enrich(a);
    Thumb t(a.size());
    for (size_t i = 0; i < a.size(); i++) t[i] = i % 4 == 3 ? 255 : uint8_t(clampf(a[i] + 0.5f, 0, 255));
    return t;
}

// The strongest colour in the cover, lifted until dark text reads on it.
Vec4 accentOf(const Thumb& t) {
    float bins[24] = {}, rs[24] = {}, gs[24] = {}, bs[24] = {};
    for (size_t i = 0; i + 3 < t.size(); i += 4) {
        const float r = t[i] / 255.f, g = t[i + 1] / 255.f, b = t[i + 2] / 255.f;
        const float hi = std::max({r, g, b}), lo = std::min({r, g, b}), d = hi - lo;
        if (d < 0.04f) continue;
        float h = hi == r ? std::fmod((g - b) / d + 6, 6.f) : hi == g ? (b - r) / d + 2 : (r - g) / d + 4;
        const int k = int(h * 4) % 24;
        const float w = d * (0.3f + hi);
        bins[k] += w; rs[k] += r * w; gs[k] += g * w; bs[k] += b * w;
    }
    int best = 0;
    for (int i = 1; i < 24; i++) if (bins[i] > bins[best]) best = i;
    if (bins[best] < 0.5f) return {0.86f, 0.87f, 0.9f, 1};
    Vec4 c{rs[best] / bins[best], gs[best] / bins[best], bs[best] / bins[best], 1};
    const float hi = std::max({c.r, c.g, c.b}), lo = std::min({c.r, c.g, c.b}), d = std::max(0.02f, hi - lo);
    auto sat = [&](float v) { return 1 - (hi - v) / d * 0.62f; };
    c = {sat(c.r), sat(c.g), sat(c.b), 1};
    for (int i = 0; i < 12 && 0.2126f * c.r + 0.7152f * c.g + 0.0722f * c.b < 0.6f; i++) c = mixc(c, white(1), 0.09f);
    return c;
}

Thumb lastThumb() {
    std::string s = readFile(cacheDir() / "last.rgba");
    if (s.size() == size_t(kThumb * kThumb * 4)) return Thumb(s.begin(), s.end());
    // First run: a dusk of coral, magenta, teal and gold.
    struct { float x, y, r, g, b; } p[] = {{0.15f, 0.2f, 0.98f, 0.38f, 0.30f}, {0.8f, 0.15f, 0.12f, 0.55f, 0.66f}, {0.55f, 0.55f, 0.86f, 0.18f, 0.44f}, {0.2f, 0.85f, 0.10f, 0.20f, 0.42f}, {0.85f, 0.85f, 1.0f, 0.68f, 0.30f}};
    Thumb t(kThumb * kThumb * 4);
    for (int y = 0; y < kThumb; y++) for (int x = 0; x < kThumb; x++) {
        float r = 0, g = 0, b = 0, w = 0;
        for (auto& q : p) {
            const float dx = x / float(kThumb) - q.x, dy = y / float(kThumb) - q.y, k = std::exp(-(dx * dx + dy * dy) * 11) + 1e-4f;
            r += q.r * k; g += q.g * k; b += q.b * k; w += k;
        }
        uint8_t* o = &t[(y * kThumb + x) * 4];
        o[0] = uint8_t(r / w * 255); o[1] = uint8_t(g / w * 255); o[2] = uint8_t(b / w * 255); o[3] = 255;
    }
    return t;
}

void trimCache(bool all) {
    net::work([all, limit = uintmax_t(S.cacheMb) << 20]() -> MainFn {
        struct F { fs::path p; fs::file_time_type t; uintmax_t s; };
        std::vector<F> files;
        uintmax_t total = 0;
        std::error_code ec;
        for (auto dir : {"art", "lyrics", "tracks"})
            for (auto it = fs::directory_iterator(cacheDir() / dir, ec); it != fs::directory_iterator(); it.increment(ec)) {
                if (ec) break;
                if (!it->is_regular_file(ec)) continue;
                files.push_back({it->path(), it->last_write_time(ec), it->file_size(ec)});
                total += files.back().s;
            }
        // Pictures no song points to any more: a smaller copy of a cover that was fetched again for a sharper screen.
        std::set<std::string> used;
        for (auto it = fs::directory_iterator(cacheDir() / "tracks", ec); it != fs::directory_iterator(); it.increment(ec)) {
            if (ec) break;
            const Json j = Json::parse(readFile(it->path()));
            for (const char* f : {"file", "video"}) if (const std::string at = j[f].str(); !at.empty()) used.insert(fs::path(at).filename().string());
        }
        const auto old = fs::file_time_type::clock::now() - std::chrono::hours(48);
        std::erase_if(files, [&](auto& f) {
            if (f.p.parent_path().filename() != "art" || f.t > old || used.count(f.p.filename().string()) || !fs::remove(f.p, ec)) return false;
            total -= f.s; return true;
        });
        std::sort(files.begin(), files.end(), [](auto& a, auto& b) { return a.t < b.t; });
        for (auto& f : files) {
            if (!all && total <= limit) break;
            fs::remove(f.p, ec);
            total -= f.s;
        }
        return {};
    });
}

static std::string localPath(const std::string& url) {
    if (url.rfind("file://", 0) && url.rfind('/', 0)) return {};
    std::string s = url.rfind("file://", 0) ? url : url.substr(7), o;
    if (auto p = s.find('/'); p != s.npos && p) s = s.substr(p); // file://localhost/...
    for (size_t i = 0; i < s.size(); i++)
        if (s[i] == '%' && i + 2 < s.size()) { o += char(strtol(s.substr(i + 1, 2).c_str(), nullptr, 16)); i += 2; } else o += s[i];
    if (o.size() > 2 && o[0] == '/' && o[2] == ':') o.erase(0, 1); // file:///C:/...
    return o;
}

void ArtStore::track(const TrackInfo& t, const std::string& art) {
    const std::string k = t.title.empty() ? "" : t.artist + "\n" + t.title + "\n" + t.album;
    if (k == key) {
        // Browsers also correct the length late, and until then it is the last song's: what was
        // looked up with it may have been turned down for no reason.
        if (t.length > 0 && std::fabs(t.length - info.length) > 2) {
            info.length = t.length; playerArt = art;
            if (!k.empty() && S.artOnline && !t.artist.empty() && (!sure || video.empty())) {
                const int req = ++request;
                asking = false; since = now();
                if (cover && !cover->card) file = cover->path;
                if (video.empty()) { forget("unmoving"); motion(req, ""); }
                if (!sure) { search(req); if (!cover) { looking = true; fallback(req); } } else searching = false;
                return;
            }
        }
        // Browsers publish the cover a moment after the title.
        if (art != playerArt) { playerArt = art; if (!cover && !sure && !k.empty()) { if (!searching) looking = true; fallback(request); } }
        return;
    }
    // Browsers fill in the album late. That is still the same song: look again, but keep what is shown.
    const bool same = !key.empty() && t.title == info.title && t.artist == info.artist;
    if (same && cover && !cover->card) { key = k; info = t; playerArt = art; return; }
    key = k; info = t; playerArt = art;
    const int req = ++request;
    file.clear();
    if (!same) { video.clear(); cover.reset(); }
    looking = !k.empty() && !cover;
    searching = asking = sure = false; held.reset(); older.clear(); tries = motionTries = 0; motionAt = 0;
    since = now();
    revision++;
    if (changed) changed();
    if (k.empty()) return;
    Json saved = Json::parse(readFile(cacheDir() / "tracks" / (hex(hash64(key)) + ".json")));
    std::error_code ec;
    const bool have = saved["key"].str() == key && fs::exists(saved["file"].str(), ec);
    // A small cover, or a frame of a video, kept by an earlier version is replaced as soon as a real one is found.
    auto poor = [&] { int w = 0, h = 0, n; const std::string b = readFile(saved["file"].str()); return stbi_info_from_memory(reinterpret_cast<const stbi_uc*>(b.data()), int(b.size()), &w, &h, &n) && (std::min(w, h) < 500 || w > h * 1.2); };
    if (have && S.artOnline && (!saved["matched"].truth() || poor())) older = saved["file"].str();
    else if (have) {
        sure = true;
        fs::last_write_time(saved["file"].str(), fs::file_time_type::clock::now(), ec);
        motion(req, saved["video"].str());
        useFile(req, saved["file"].str(), false);
        // Saved for a smaller display than the one connected now: fetch a sharper copy behind it.
        if (S.artOnline && saved["size"].num(1400) < tier()) search(req);
        return;
    }
    motion(req, saved["key"].str() == key ? saved["video"].str() : "");
    if (S.artOnline && !t.artist.empty()) search(req);
    fallback(req); // shown at once if the player's own cover is sharp enough
}
// What was found for a song is kept, so next time both covers are known at once.
void ArtStore::remember(const char* field, const Json& value) {
    const fs::path at = cacheDir() / "tracks" / (hex(hash64(key)) + ".json");
    Json j = Json::parse(readFile(at));
    if (j["key"].str() != key) { j = Json::object(); j.set("key", key); }
    j.set(field, value);
    writeFile(at, j.dump());
}
void ArtStore::forget(const char* field) {
    const fs::path at = cacheDir() / "tracks" / (hex(hash64(key)) + ".json");
    if (Json j = Json::parse(readFile(at)); j["key"].str() == key && j.has(field)) { j.set(field, 0.0); writeFile(at, j.dump()); }
}
void ArtStore::present() {
    if (!held) return;
    cover = std::move(held); held.reset(); looking = false; revision++;
    if (changed) changed();
}

void ArtStore::useFile(int req, const std::string& path, bool keep) {
    if (req != request) return;
    if (path == file && cover) return;
    file = path;
    if (keep) { remember("file", path); remember("size", double(tier())); remember("matched", true); }
    decode(req);
}
// When nothing better exists a small picture still fills its place, enlarged with a smooth curve instead of blocks.
static std::shared_ptr<Image> enlarge(const Image& in, int side) {
    auto out = std::make_shared<Image>();
    out->w = out->h = side; out->wide = in.wide; out->px.resize(size_t(side) * side * 4, 255);
    struct Tap { int at[4]; float w[4]; };
    std::vector<Tap> taps(static_cast<size_t>(side));
    for (int x = 0; x < side; x++) {
        const float u = (x + 0.5f) * in.w / side - 0.5f, f = u - std::floor(u);
        for (int k = 0; k < 4; k++) taps[x].at[k] = std::clamp(int(std::floor(u)) + k - 1, 0, in.w - 1);
        auto& w = taps[x].w; // Catmull-Rom
        w[0] = f * (-0.5f + f * (1 - 0.5f * f)); w[1] = 1 + f * f * (-2.5f + 1.5f * f); w[2] = f * (0.5f + f * (2 - 1.5f * f)); w[3] = f * f * (-0.5f + 0.5f * f);
    }
    std::vector<float> mid(size_t(side) * in.h * 3); // across, then down
    for (int y = 0; y < in.h; y++) for (int x = 0; x < side; x++) for (int c = 0; c < 3; c++) {
        float v = 0; for (int k = 0; k < 4; k++) v += in.px[(size_t(y) * in.w + taps[x].at[k]) * 4 + c] * taps[x].w[k];
        mid[(size_t(y) * side + x) * 3 + c] = v;
    }
    for (int y = 0; y < side; y++) for (int x = 0; x < side; x++) for (int c = 0; c < 3; c++) {
        float v = 0; for (int k = 0; k < 4; k++) v += mid[(size_t(taps[y].at[k]) * side + x) * 3 + c] * taps[y].w[k];
        out->px[(size_t(y) * side + x) * 4 + c] = uint8_t(clampf(v + 0.5f, 0, 255));
    }
    return out;
}
void ArtStore::decode(int req) {
    net::work([=, this, path = file, px = pixels]() -> MainFn {
        auto c = std::make_shared<Cover>();
        c->path = path;
        c->image = decodeImage(readFile(path), std::max(px, 256));
        const bool wide = c->image && c->image->wide, small = c->image && c->image->w < 360 && c->image->w < px * 0.7;
        if (c->image) {
            c->thumb = blurThumb(c->image->px.data(), c->image->w, c->image->h, c->image->w * 4);
            c->accent = accentOf(c->thumb);
            c->card = small;
            if (small) c->image = enlarge(*c->image, std::max(px, 256));
            writeFile(cacheDir() / "last.rgba", std::string_view((const char*)c->thumb.data(), c->thumb.size()));
        }
        return [=, this] {
            if (req != request || path != file) return;
            // A sharp one is on its way or already here. A wide picture is a frame of a video, not a cover.
            if ((small || (wide && !sure)) && (searching || cover)) { file.clear(); return; }
            if (!c->image) { file.clear(); if (sure) { sure = false; if (S.artOnline && !searching) return search(req); } if (!searching) { looking = false; revision++; if (changed) changed(); } return; }
            // A good cover is never swapped for another one of the same song.
            if (cover && cover->path != path && !cover->card && cover->image && cover->image->w >= px * 0.7) { file = cover->path; return; }
            held = c;
            // Still and animated covers arrive as one, unless the second takes too long.
            if (cover || !asking || now() - since > kMotionWait) present();
        };
    });
}
void ArtStore::setPixels(int px) {
    px = std::clamp(px, 64, 3000);
    if (px != askedPixels) { askedPixels = px; askedAt = now(); }
}
static fs::path screenFile() { return cacheDir() / "largest-cover"; }
void ArtStore::setLargest(int px) {
    // Remembered for good: a 4K screen that was used once will probably be used again.
    if (!largest) largest = atoi(readFile(screenFile()).c_str());
    if (px <= largest) return;
    largest = px;
    writeFile(screenFile(), std::to_string(px));
}
void ArtStore::recheck() {
    if (key.empty() || searching || !S.artOnline || info.artist.empty()) return;
    const Json saved = Json::parse(readFile(cacheDir() / "tracks" / (hex(hash64(key)) + ".json")));
    if (!saved.has("file") || saved["size"].num(1400) < tier()) search(request);
}
int ArtStore::tier() {
    if (S.artQuality > 0) return S.artQuality < 1.5f ? 1400 : S.artQuality < 2.5f ? 2000 : 3000;
    if (!largest) largest = std::max(1, atoi(readFile(screenFile()).c_str()));
    const float need = float(largest) * S.coverSize / 100 * 1.25f;
    return need > 2000 ? 3000 : need > 1400 ? 2000 : 1400;
}
void ArtStore::release() { if (cover && cover->image) { auto c = std::make_shared<Cover>(*cover); c->image.reset(); cover = c; } }
// The network failed, which says nothing about the album.
void ArtStore::later() { if (motionTries < 3) motionAt = now() + 12 * ++motionTries; }
void ArtStore::tick() {
    if (motionAt > 0 && now() > motionAt) { motionAt = 0; if (video.empty() && S.motionCover) motionOnline(request); }
    // One picture pixel per screen pixel, once the size has stopped changing.
    if (askedPixels != pixels && now() - askedAt > 0.2) { pixels = askedPixels; if (!file.empty()) decode(request); }
    if (held && now() - since > kMotionWait) present();
    // A small picture is a stopgap: ask the catalogues again a few times.
    static const double waits[] = {4, 15, 60};
    if (cover && cover->card && !searching && S.artOnline && tries < 3 && now() - since > waits[tries]) { tries++; search(request); }
    if (looking && !searching && !asking && !held && file.empty() && !cover && now() - since > 3) { looking = false; revision++; if (changed) changed(); } }

void ArtStore::fallback(int req) {
    if (req != request || sure) return;
    const std::string low = lower(playerArt);
    const bool icon = contains(low, "application-") || contains(low, "web-browser") || contains(low, "icons/hicolor");
    if (const auto local = localPath(playerArt); !local.empty() && !icon) return useFile(req, local, false);
    std::string url = low.rfind("http", 0) ? "" : playerArt;
    if (auto id = yt::idOf(info.url); !id.empty()) url = "https://i.ytimg.com/vi/" + id + "/maxresdefault.jpg";
    if (url.empty()) return; // tick() gives up after a while
   
    const fs::path to = cacheDir() / "art" / (hex(hash64(url)) + ".img");
    std::error_code ec;
    if (fs::exists(to, ec)) return useFile(req, to.string(), false);
    net::get(url, 9000, [=, this](std::string b) -> MainFn {
        const bool ok = b.size() > 200 && writeFile(to, b);
        return [=, this] { if (req == request && !cover) { if (ok) useFile(req, to.string(), false); else if (!searching) { looking = false; revision++; if (changed) changed(); } } };
    });
}

void ArtStore::search(int req, size_t round) {
    searching = true;
    const match::Reading want = match::read(info, round);
    if (round >= match::rounds(want)) return searchWide(req);
    const std::string size = std::to_string(tier());
    match::search(want, round, [=, this](std::string body) -> MainFn {
        std::vector<Find> found;
        Json reply = Json::parse(body);
        for (auto& r : reply["results"].items) {
            const int score = match::fit(want, r["trackName"].str(), r["artistName"].str(), r["collectionName"].str(), r["trackTimeMillis"].num() / 1000);
            if (!score) continue;
            const std::string small = r["artworkUrl100"].str();
            const auto p = small.rfind("/100x100bb");
            if (p == small.npos || std::any_of(found.begin(), found.end(), [&](auto& f) { return f.small == small; })) continue;
            found.push_back({small, small.substr(0, p) + "/" + size + "x" + size + "bb.jpg", score});
        }
        std::stable_sort(found.begin(), found.end(), [](auto& a, auto& b) { return a.score > b.score; });
        if (found.size() > 6) found.resize(6);
        return [=, this] {
            if (req != request) return;
            if (found.empty()) return search(req, round + 1);
            choose(req, found);
        };
    });
}
// The player's own picture is small, but it shows which edition is playing. The catalogue
// cover that looks the same wins; names decide only when none does.
static std::vector<float> glance(const std::string& bytes) {
    constexpr int n = 12;
    auto im = decodeImage(bytes, 128);
    std::vector<float> v;
    if (!im || im->w < n || im->h < n) return v;
    const int side = std::min(im->w, im->h), ox = (im->w - side) / 2, oy = (im->h - side) / 2;
    for (int y = 0; y < n; y++) for (int x = 0; x < n; x++) {
        float sum[3] = {}; int count = 0;
        for (int j = y * side / n; j < (y + 1) * side / n; j++) for (int i = x * side / n; i < (x + 1) * side / n; i++, count++)
            for (int k = 0; k < 3; k++) sum[k] += im->px[(size_t(j + oy) * size_t(im->w) + size_t(i + ox)) * 4 + size_t(k)];
        for (float c : sum) v.push_back(c / float(std::max(1, count)));
    }
    return v;
}
void ArtStore::choose(int req, std::vector<Find> found) {
    if (found.empty()) return searchWide(req);
    const std::string mine = localPath(playerArt);
    if (found.size() == 1 || mine.empty()) return fetchCover(req, found[0].url);
    struct Round { std::vector<std::vector<float>> seen; size_t left; };
    auto round = std::make_shared<Round>(Round{std::vector<std::vector<float>>(found.size()), found.size()});
    for (size_t i = 0; i < found.size(); i++) net::get(found[i].small, 4000, [=, this](std::string b) -> MainFn {
        auto look = glance(b);
        return [=, this] {
            if (req != request) return;
            round->seen[i] = look;
            if (--round->left) return;
            // Read now, not earlier: browsers swap this file a moment after the title changes.
            const auto own = glance(readFile(localPath(playerArt)));
            size_t best = 0; float nearest = 1e9f;
            for (size_t c = 0; c < found.size(); c++) {
                if (own.empty() || round->seen[c].size() != own.size()) continue;
                float d = 0; for (size_t k = 0; k < own.size(); k++) d += std::fabs(own[k] - round->seen[c][k]);
                d /= float(own.size());
                if (d < nearest) { nearest = d; best = c; }
            }
            fetchCover(req, found[nearest < 14 ? best : 0].url);
        };
    });
}
void ArtStore::fetchCover(int req, const std::string& wanted) {
    std::string url = wanted; // the same picture may be here already, larger, for another song
    if (const size_t at = url.rfind('/'); at != url.npos && url.ends_with("bb.jpg")) for (int size : {2000, 3000}) {
        const std::string larger = url.substr(0, at + 1) + std::to_string(size) + "x" + std::to_string(size) + "bb.jpg";
        if (std::error_code ec; size > tier() && fs::exists(cacheDir() / "art" / (hex(hash64(larger)) + ".img"), ec)) { url = larger; break; }
    }
    const fs::path to = cacheDir() / "art" / (hex(hash64(url)) + ".img");
    auto use = [=, this] { if (req != request) return; searching = false; sure = true; useFile(req, to.string(), true); };
    if (std::error_code ec; fs::exists(to, ec)) return use();
    net::get(url, 9000, [=, this](std::string b) -> MainFn {
        const bool ok = b.size() > 200 && writeFile(to, b);
        return [=, this] { if (req != request) return; if (ok) use(); else searchWide(req); };
    });
}
// YouTube Music knows songs from every country, also those no shop sells. Its reply is read as strictly as the others.
struct Wide { std::string url, line; int score = 0; TrackInfo song; };
static Wide widest(const match::Reading& want, const std::string& body, int size) {
    Wide best;
    const Json reply = Json::parse(body);
    for (auto& tab : reply["contents"]["tabbedSearchResultsRenderer"]["tabs"].items)
        for (auto& part : tab["tabRenderer"]["content"]["sectionListRenderer"]["contents"].items)
            for (auto& entry : part["musicShelfRenderer"]["contents"].items) {
                const Json& row = entry["musicResponsiveListItemRenderer"];
                std::vector<std::string> cells;
                for (auto& c : row["flexColumns"].items) { std::string t; for (auto& run : c["musicResponsiveListItemFlexColumnRenderer"]["text"]["runs"].items) t += run["text"].str(); cells.push_back(t); }
                if (cells.size() < 2) continue;
                std::vector<std::string> about; // "artist • album • 2:34"
                const std::string dot = " • ";
                for (size_t from = 0;;) { const size_t at = cells[1].find(dot, from); about.push_back(cells[1].substr(from, at == std::string::npos ? at : at - from)); if (at == std::string::npos) break; from = at + dot.size(); }
                if (about.size() < 2) continue;
                double length = 0; int m = 0, sec = 0;
                if (sscanf(about.back().c_str(), "%d:%d", &m, &sec) == 2) length = m * 60 + sec;
                const std::string album = about.size() > 2 ? about[1] : "";
                const int score = match::fit(want, cells[0], about[0], album, length);
                std::string url;
                for (auto& t : row["thumbnail"]["musicThumbnailRenderer"]["thumbnail"]["thumbnails"].items) url = t["url"].str();
                const size_t cut = url.rfind("=w"); // the size is part of the address
                if (score <= best.score || cut == url.npos || url.rfind("https://", 0)) continue;
                best = {url.substr(0, cut) + "=w" + std::to_string(size) + "-h" + std::to_string(size) + "-l90-rj", cells[0] + " / " + about[0] + " / " + album, score, {cells[0], about[0], album, "", length}};
            }
    return best;
}
static std::string wideQuestion(const match::Reading& want) {
    Json client, context, ask;
    client.set("clientName", std::string("WEB_REMIX")); client.set("clientVersion", std::string("1.20261201.01.00")); client.set("hl", std::string("en"));
    context.set("client", client); ask.set("context", context); ask.set("query", want.plainest); ask.set("params", std::string("EgWKAQIIAWoKEAkQBRAKEAMQBA==")); // songs only
    return ask.dump();
}
void knownWidely(const TrackInfo& t, std::function<MainFn(TrackInfo)> done) {
    const match::Reading want = match::read(t);
    net::post("https://music.youtube.com/youtubei/v1/search?prettyPrint=false", wideQuestion(want), 8000, [=](std::string body) -> MainFn { return done(widest(want, body, 1200).song); });
}
void ArtStore::searchWide(int req) {
    if (req != request) return;
    const match::Reading want = match::read(info);
    net::post("https://music.youtube.com/youtubei/v1/search?prettyPrint=false", wideQuestion(want), 8000, [=, this, size = tier()](std::string body) -> MainFn {
        const std::string url = widest(want, body, size).url;
        if (url.empty()) return [=, this] { searchMore(req); };
        return [=, this] {
            if (req != request) return;
            const fs::path to = cacheDir() / "art" / (hex(hash64(url)) + ".img");
            net::get(url, 9000, [=, this](std::string b) -> MainFn {
                if (b.size() < 200 || !writeFile(to, b)) return [=, this] { searchMore(req); };
                return [=, this] { if (req != request) return; searching = false; sure = true; useFile(req, to.string(), true); };
            });
        };
    });
}
// The last catalogue, asked only when the others have no match.
void ArtStore::searchMore(int req) {
    if (req != request) return;
    auto none = [=, this] { if (req != request) return; searching = false; if (!cover) { looking = true; if (!older.empty()) { sure = true; useFile(req, older, false); } else fallback(req); } };
    match::Reading want = match::read(info); want.loose = true;
    net::get("https://api.deezer.com/search?limit=20&q=" + net::escape(want.queries[want.queries.size() > 1 ? 1 : 0]), 6000, [=, this](std::string body) -> MainFn { // filed under the lead artist
        std::string url;
        int best = 0;
        Json reply = Json::parse(body);
        for (auto& r : reply["data"].items) {
            const int score = match::fit(want, r["title"].str(), r["artist"]["name"].str(), r["album"]["title"].str(), r["duration"].num());
            if (score > best) { best = score; url = r["album"]["cover_xl"].str(); }
        }
        if (url.rfind("https://", 0)) return none;
        return [=, this] {
            if (req != request) return;
            const fs::path to = cacheDir() / "art" / (hex(hash64(url)) + ".img");
            net::get(url, 9000, [=, this](std::string b) -> MainFn {
                if (b.size() < 200 || !writeFile(to, b)) return none;
                return [=, this] { if (req != request) return; searching = false; sure = true; useFile(req, to.string(), true); };
            });
        };
    });
}

// Animated covers. The public web page of an album names its moving cover, a short silent
// clip offered in several sizes. The one that fits the screen is kept with the still covers.
void ArtStore::setVideo(int req, const std::string& path) {
    if (req != request) return;
    asking = false;
    if (!path.empty() && path != video) { video = path; if (!held) { revision++; if (changed) changed(); } }
    present();
}
void ArtStore::motion(int req, const std::string& known) {
    if (!S.motionCover || info.artist.empty()) return;
    std::error_code ec;
    if (!known.empty() && fs::exists(known, ec)) { fs::last_write_time(known, fs::file_time_type::clock::now(), ec); return setVideo(req, known); }
    asking = true;
#ifdef __linux__ // Caelestia's own lookup, if this is a Caelestia desktop
    net::work([=, this, t = info]() -> MainFn {
        static const bool found = system("command -v caelestia-motion-art >/dev/null 2>&1") == 0;
        if (!found) return [=, this] { motionOnline(req); };
        auto q = [](const std::string& s) { std::string o = "'"; for (char c : s) if (c == '\'') o += "'\\''"; else o += c; return o + "'"; };
        std::string out;
        const std::string cmd = "nice -n 10 caelestia-motion-art --cache-only --title " + q(lyr::searchTitle(t.title)) + " --artist " + q(t.artist) + " --album " + q(t.album) + " 2>/dev/null";
        if (FILE* p = popen(cmd.c_str(), "r")) { char b[2048]; size_t n; while ((n = fread(b, 1, sizeof b, p)) > 0) out.append(b, n); pclose(p); }
        std::string path;
        std::istringstream in(out);
        for (std::string l; std::getline(in, l);) { Json j = Json::parse(l); if (j["status"].str() == "ok") path = j["path"].str(); }
        return [=, this] { if (req != request) return; if (path.empty()) return motionOnline(req); remember("video", path); setVideo(req, path); };
    });
#else
    motionOnline(req);
#endif
}
void ArtStore::motionOnline(int req, size_t round) {
    if (req != request) return;
    if (!S.artOnline) return setVideo(req, "");
    // "None" is remembered for three days; new releases often get theirs later. Marks named "still" are from
    // before 0.1.3, when songs that were not recognised got one too.
    const Json saved = Json::parse(readFile(cacheDir() / "tracks" / (hex(hash64(key)) + ".json")));
    if (saved["key"].str() == key && double(time(nullptr)) - saved["unmoving"].num() < 3 * 86400) return setVideo(req, "");
    auto edition = [](std::string s) { s = lower(trim(s)); for (const char* e : {" - single", " - ep"}) if (s.size() > strlen(e) && s.ends_with(e)) s.resize(s.size() - strlen(e)); return lyr::normalise(s); };
    const match::Reading want = match::read(info, round);
    const std::string album = edition(info.album);
    match::search(want, round, [=, this](std::string body) -> MainFn {
        struct Page { std::string url, album; int score; };
        std::vector<Page> found;
        Json reply = Json::parse(body);
        for (auto& r : reply["results"].items) {
            const int fits = match::fit(want, r["trackName"].str(), r["artistName"].str(), r["collectionName"].str(), r["trackTimeMillis"].num() / 1000);
            if (!fits) continue;
            const std::string al = edition(r["collectionName"].str());
            const int score = fits + (album.empty() ? 0 : al == album ? 400 : contains(al, album) || contains(album, al) ? 200 : 0);
            std::string url = r["collectionViewUrl"].str();
            url = url.substr(0, url.find('?'));
            if (url.rfind("https://music.apple.com/", 0) || std::any_of(found.begin(), found.end(), [&](auto& f) { return f.url == url; })) continue;
            found.push_back({url, al, score});
        }
        std::stable_sort(found.begin(), found.end(), [](auto& a, auto& b) { return a.score > b.score; });
        std::vector<std::string> pages;
        // The player's album decides. Without one, only the first match is trusted.
        for (auto& f : found) if (pages.size() < 3 && (pages.empty() || f.score >= 200)) pages.push_back(f.url);
        if (!album.empty() && !found.empty() && found[0].score < 200) pages.clear();
        const bool answered = !body.empty(), none = found.empty();
        return [=, this] {
            if (req != request) return;
            if (!pages.empty()) return motionPage(req, pages, 0);
            if (none && round + 1 < match::rounds(want)) return motionOnline(req, round + 1);
            // Not recognised is not the same as no moving cover: that is asked again after a few hours.
            if (answered) remember("unmoving", double(time(nullptr)) - (3 * 86400 - 6 * 3600)); else later();
            setVideo(req, "");
        };
    });
}
void ArtStore::motionPage(int req, std::vector<std::string> pages, size_t i) {
    if (req != request) return;
    net::get(pages[i], 9000, [=, this](std::string page) -> MainFn {
        std::string list;
        if (const size_t at = page.find("editorial-video--cover"); at != page.npos) {
            const size_t open = page.rfind('<', at), close = page.find('>', at), src = page.find(" src=\"", open);
            if (open != page.npos && close != page.npos && src < close) list = page.substr(src + 6, page.find('"', src + 6) - src - 6);
        }
        if (list.rfind("https://", 0)) list.clear();
        const bool answered = !page.empty();
        return [=, this] {
            if (req != request) return;
            if (!list.empty()) return motionClip(req, list);
            if (i + 1 < pages.size()) return motionPage(req, pages, i + 1);
            if (answered) remember("unmoving", double(time(nullptr))); else later();
            setVideo(req, "");
        };
    }, {"User-Agent: Mozilla/5.0 (compatible; Utage)"});
}
static std::string besides(const std::string& base, const std::string& u) {
    if (!u.rfind("https://", 0)) return u;
    if (!u.empty() && u[0] == '/') return base.substr(0, base.find('/', 8)) + u;
    return base.substr(0, base.rfind('/') + 1) + u;
}
void ArtStore::motionClip(int req, const std::string& list) {
    if (!largest) largest = std::max(1, atoi(readFile(screenFile()).c_str()));
    const int need = std::max(480, int(float(largest) * S.coverSize / 100));
    net::get(list, 6000, [=, this](std::string body) -> MainFn {
        // The smallest size that stays sharp; among equals the best quality that is not wasteful.
        struct { int side = 0; double rate = 0; std::string url; } best;
        std::istringstream in(body);
        for (std::string l, u; std::getline(in, l);) {
            if (l.rfind("#EXT-X-STREAM-INF:", 0) || !std::getline(in, u)) continue;
            bool fits = contains(l, "avc1");
#ifdef __APPLE__
            fits = fits || contains(l, "hvc1"); // every Mac decodes it, and only it comes larger than 1080
#endif
            const size_t r = l.find("RESOLUTION="), b = l.find(",BANDWIDTH=");
            int w = 0, h = 0;
            if (!fits || r == l.npos || sscanf(l.c_str() + r, "RESOLUTION=%dx%d", &w, &h) != 2 || w != h) continue;
            const double rate = b == l.npos ? 0 : atof(l.c_str() + b + 11);
            if (rate > 9e6) continue;
            const bool better = !best.side || (best.side < need * 0.9 ? w > best.side || (w == best.side && rate > best.rate) : w >= need * 0.9 && (w < best.side || (w == best.side && rate > best.rate)));
            if (better) best = {w, rate, besides(list, trim(u))};
        }
        const std::string url = best.url;
        return [=, this] {
            if (req != request) return;
            if (url.empty()) return setVideo(req, "");
            const fs::path to = cacheDir() / "art" / (hex(hash64(url)) + ".mp4");
            auto use = [=, this] { if (req != request) return; remember("video", to.string()); setVideo(req, to.string()); };
            if (std::error_code ec; fs::exists(to, ec)) return use();
            net::get(url, 6000, [=, this](std::string body) -> MainFn {
                // The pieces are ranges of one file, so the whole file is the clip.
                std::string file; bool single = true;
                std::istringstream in(body);
                for (std::string l; std::getline(in, l);) {
                    l = trim(l);
                    std::string f = l;
                    if (!l.rfind("#EXT-X-MAP:", 0)) { const size_t a = l.find("URI=\""); f = a == l.npos ? "" : l.substr(a + 5, l.find('"', a + 5) - a - 5); }
                    else if (l.empty() || l[0] == '#') continue;
                    if (file.empty()) file = f; else if (f != file) single = false;
                }
                if (file.empty() || !single) return [=, this] { setVideo(req, ""); };
                return [=, this] {
                    if (req != request) return;
                    net::get(besides(url, file), 40000, [=, this](std::string clip) -> MainFn {
                        const bool ok = clip.size() > 1000 && writeFile(to, clip);
                        return [=, this] { if (ok) return use(); if (req == request) later(); setVideo(req, ""); };
                    });
                };
            });
        };
    });
}

// utage --cover "title" "artist" [length]: how a song would be looked up, for checking the matching.
void coverReport(const TrackInfo& t, const std::string& body, size_t round) {
    const match::Reading want = match::read(t, round);
    if (body.empty()) { for (size_t i = 0; i < match::rounds(want); i++) puts(want.asks[i].c_str()); puts(wideQuestion(want).c_str()); return; }
    if (body.find("tabbedSearchResultsRenderer") != body.npos) { const Wide w = widest(want, body, 1200); if (w.score) printf("YouTube Music, score %d: %s\n%s\n", w.score, w.line.c_str(), w.url.c_str()); return; }
    int best = 0; std::string line; Json reply = Json::parse(body);
    for (auto& r : reply["results"].items) if (const int f = match::fit(want, r["trackName"].str(), r["artistName"].str(), r["collectionName"].str(), r["trackTimeMillis"].num() / 1000); f > best) { best = f; line = r["trackName"].str() + " / " + r["artistName"].str() + " / " + r["collectionName"].str() + " / " + std::to_string(int(r["trackTimeMillis"].num() / 1000)) + " s"; }
    if (best) printf("round %zu, score %d: %s\n", round, best, line.c_str());
    for (auto& r : reply["results"].items) if (const int f = match::fit(want, r["trackName"].str(), r["artistName"].str(), r["collectionName"].str(), r["trackTimeMillis"].num() / 1000)) printf("album %d %s %s %s\n", f, r["collectionViewUrl"].str().c_str(), r["artworkUrl100"].str().c_str(), r["collectionName"].str().c_str());
}
