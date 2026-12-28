// Lyric parsers and the provider race, following Caelestia's SyllableLyrics.
#include "lyrics.hpp"
#include "match.hpp"
#include "youtube.hpp"
#include "art.hpp"
#include "../romanisation/romanise.hpp"
#include "json.hpp"
#include "net.hpp"
#include "settings.hpp"
#include "platform.hpp"
#include "util.hpp"
#include <cstring>
#include <atomic>
#include <limits>
#ifdef __linux__
#include <unistd.h>
#endif
#include <sstream>
#include <thread>
#include <chrono>

namespace {
constexpr double kNan = std::numeric_limits<double>::quiet_NaN();

std::string entities(const std::string& s) {
    if (s.find('&') == s.npos) return s;
    std::string o;
    for (size_t i = 0; i < s.size();) {
        size_t e;
        if (s[i] != '&' || (e = s.find(';', i)) == s.npos || e - i > 10) { o += s[i++]; continue; }
        std::string n = s.substr(i + 1, e - i - 1);
        if (n == "lt") o += '<'; else if (n == "gt") o += '>'; else if (n == "quot") o += '"';
        else if (n == "apos") o += '\''; else if (n == "amp") o += '&'; else if (n == "nbsp") o += ' ';
        else if (n[0] == '#') putCode(o, char32_t(n[1] == 'x' || n[1] == 'X' ? strtol(n.c_str() + 2, nullptr, 16) : strtol(n.c_str() + 1, nullptr, 10)));
        else o += s.substr(i, e - i + 1);
        i = e + 1;
    }
    return o;
}
std::string attr(std::string_view tag, std::string_view name) {
    std::string want = std::string(name) + "=\"";
    for (size_t p = 0; (p = tag.find(want, p)) != tag.npos; p++) {
        if (p && !isSpace(tag[p - 1])) continue;
        p += want.size();
        size_t e = tag.find('"', p);
        return std::string(tag.substr(p, e == tag.npos ? e : e - p));
    }
    return {};
}
double clockMs(std::string s) {
    s = trim(s);
    if (s.empty()) return kNan;
    if (s.size() > 2 && s.substr(s.size() - 2) == "ms") return atof(s.c_str());
    double total = 0;
    size_t i = 0;
    while (true) {
        total = total * 60 + atof(s.c_str() + i);
        size_t c = s.find(':', i);
        if (c == s.npos) break;
        i = c + 1;
    }
    return total * 1000;
}
std::string spaces(const std::string& s) { // runs of whitespace become one
    std::string o;
    for (char c : s) if (!isSpace(c)) o += c; else if (o.empty() || o.back() != ' ') o += ' ';
    return o;
}
std::string join(const std::vector<Syllable>& w) { std::string t; for (auto& s : w) t += s.text; return squash(t); }
void finish(LyricLine& l) {
    if (!(l.dur > 0) && !l.words.empty()) l.dur = std::max(0.0, l.words.back().time + l.words.back().dur - l.time);
}

// Repairs word times so nothing lights before it is sung.
void sanitize(std::vector<Syllable>& w, double start, double end) {
    const int n = int(w.size());
    if (!n) return;
    const double lo = start - 1000, hi = end > start ? end + 1500 : 1e18;
    std::vector<char> ok(n);
    double last = -1e18;
    for (int i = 0; i < n; i++) {
        ok[i] = std::isfinite(w[i].time) && w[i].time > 0 && w[i].time >= lo && w[i].time <= hi;
        if (!ok[i]) continue;
        if (w[i].time + 1 < last) ok[i] = 0; else last = w[i].time;
    }
    auto weight = [&](int i) { return double(std::max<size_t>(1, toU32(trim(w[i].text)).size())); };
    for (int k = 0; k < n;) {
        if (ok[k]) { k++; continue; }
        const int first = k;
        while (k < n && !ok[k]) k++;
        const double from = first ? w[first - 1].time + std::max(0.0, w[first - 1].dur) : start;
        const double to = k < n ? w[k].time : end > from ? end : from + 400 * (k - first);
        double sum = 0, cur = from;
        for (int a = first; a < k; a++) sum += weight(a);
        for (int b = first; b < k; b++) {
            const double share = weight(b) / sum * std::max(0.0, to - from);
            w[b].time = cur; w[b].dur = share; cur += share;
        }
    }
    for (int i = 0; i < n; i++) {
        if (i && w[i].time < w[i - 1].time) w[i].time = w[i - 1].time;
        const double next = i + 1 < n ? w[i + 1].time : end > w[i].time ? end : w[i].time + 600;
        double d = w[i].dur;
        if (!std::isfinite(d) || d <= 0) d = next - w[i].time;
        w[i].dur = std::max(60.0, std::min(d, std::max(60.0, next - w[i].time)));
    }
}

Lines settleLines(Lines all) {
    std::stable_sort(all.begin(), all.end(), [](auto& a, auto& b) { return a.time < b.time; });
    for (size_t i = 0; i < all.size(); i++) {
        auto& l = all[i];
        if (l.dur > 0) continue;
        double span = i + 1 < all.size() ? std::max(0.0, all[i + 1].time - l.time) : 4000;
        if (l.words.empty() && span > 9000) span = std::min(span, std::max(2500.0, std::min(7000.0, 1500 + toU32(l.text).size() * 260.0)));
        l.dur = span;
    }
    Lines out;
    for (auto& l : all) {
        const double end = l.time + l.dur;
        sanitize(l.words, l.time, end);
        if (!l.bgWords.empty()) sanitize(l.bgWords, l.bgWords[0].time > 0 ? std::min(l.time, l.bgWords[0].time) : l.time, end + 1500);
        if (!l.text.empty() || !l.bg.empty()) out.push_back(std::move(l));
    }
    return out;
}

// Sides alternate whenever the voice changes; groups stay on the leading side.
void align(Lines& lines, const std::vector<std::string>& singers, std::map<std::string, std::string> types) {
    bool left = true;
    std::string last;
    int right = 0, placed = 0;
    for (size_t i = 0; i < lines.size(); i++) {
        const auto& s = singers[i];
        lines[i].end = false;
        if (s.empty()) continue;
        std::string type = types.count(s) ? types[s] : s == "v1000" ? "group" : s == "v2000" ? "other" : "person";
        placed++;
        if (type == "group") continue;
        if (last.empty()) left = type != "other"; else if (s != last) left = !left;
        last = s;
        if (!left) right++;
        lines[i].end = !left;
    }
    if (placed && double(right) / placed >= 0.85) for (auto& l : lines) l.end = !l.end;
}

// "I'm patient (so patient)" becomes a lead line with an answering line below.
void splitBacking(LyricLine& l) {
    if (!l.bg.empty() || l.text.empty() || l.text.back() != ')') return;
    int depth = 0;
    long open = -1;
    for (long i = long(l.text.size()) - 1; i >= 0; i--) {
        if (l.text[i] == ')') depth++;
        else if (l.text[i] == '(' && --depth == 0) { open = i; break; }
    }
    if (open <= 0) return;
    std::string lead = trim(std::string_view(l.text).substr(0, open)), back = trim(std::string_view(l.text).substr(open));
    bool letters = false;
    for (unsigned char c : back) letters |= isalnum(c) || c >= 0x80;
    if (lead.empty() || !letters) return;
    if (l.words.empty()) { l.text = lead; l.bg = back; return; }
    size_t at = 0;
    for (size_t s = 0; s < l.words.size(); s++) {
        const auto& piece = l.words[s].text;
        size_t skip = 0;
        while (skip < piece.size() && isSpace(piece[skip])) skip++;
        at += skip;
        if (skip < piece.size() && piece[skip] == '(' && at + 1 >= lead.size()) {
            if (!s) return;
            l.bgWords.assign(l.words.begin() + long(s), l.words.end());
            l.words.resize(s);
            l.text = join(l.words); l.bg = join(l.bgWords);
            return;
        }
        at += piece.size() - skip;
    }
}
bool credit(const std::string& t) {
    for (auto p : {"作词", "作曲", "编曲", "制作", "词", "曲"}) {
        if (t.rfind(p, 0)) continue;
        size_t i = strlen(p);
        while (i < t.size() && isSpace(t[i])) i++;
        if (i < t.size() && (t[i] == ':' || !t.compare(i, 3, "："))) return true;
    }
    return false;
}
double lrcOffset(const std::string& s) {
    size_t p = lower(s).find("[offset:");
    return p == s.npos ? 0 : atof(s.c_str() + p + 8);
}
std::vector<std::string> rows(const std::string& s) {
    std::vector<std::string> r;
    std::string row;
    std::istringstream in(s);
    while (std::getline(in, row)) { if (!row.empty() && row.back() == '\r') row.pop_back(); r.push_back(row); }
    return r;
}
// Reads mm:ss.xx up to `close`; returns the index after it, or npos.
size_t stamp(const std::string& s, size_t i, char close, double& ms) {
    size_t c = s.find(':', i), e = s.find(close, i);
    if (e == s.npos || c == s.npos || c > e || c == i || e - i > 12) return s.npos;
    for (size_t k = i; k < e; k++) if (!isdigit((unsigned char)s[k]) && s[k] != ':' && s[k] != '.') return s.npos;
    std::string sec = s.substr(c + 1, e - c - 1);
    for (char& ch : sec) if (ch == ':') ch = '.';
    ms = atof(s.c_str() + i) * 60000 + atof(sec.c_str()) * 1000;
    return e + 1;
}
std::string base64(const std::string& s) {
    std::string o;
    unsigned v = 0; int bits = 0;
    for (char c : s) {
        int d = c >= 'A' && c <= 'Z' ? c - 'A' : c >= 'a' && c <= 'z' ? c - 'a' + 26 : c >= '0' && c <= '9' ? c - '0' + 52 : c == '+' ? 62 : c == '/' ? 63 : -1;
        if (d < 0) continue;
        v = v << 6 | unsigned(d); bits += 6;
        if (bits >= 8) { bits -= 8; o += char(v >> bits & 255); }
    }
    return o;
}
}

namespace lyr {
bool hasWords(const Lines& l) { for (auto& x : l) for (auto& w : x.words) if (w.dur > 0) return true; return false; }
bool hasTiming(const Lines& l) { for (auto& x : l) if (x.time > 0 && !trim(x.text).empty()) return true; return false; }

Lines parseTtml(const std::string& doc, double* length) {
    if (doc.find("<tt") == doc.npos) return {};
    if (length) {
        size_t b = doc.find("<body");
        double d = b == doc.npos ? kNan : clockMs(attr(std::string_view(doc).substr(b, doc.find('>', b) - b), "dur"));
        if (d > 0) *length = d / 1000;
    }
    std::map<std::string, std::string> types;
    for (size_t p = 0; (p = doc.find("<ttm:agent", p)) != doc.npos; p++) {
        auto tag = std::string_view(doc).substr(p, doc.find('>', p) - p);
        types[attr(tag, "xml:id")] = attr(tag, "type");
    }
    Lines lines;
    std::vector<std::string> singers;
    for (size_t p = 0; (p = doc.find("<p", p)) != doc.npos;) {
        const char after = p + 2 < doc.size() ? doc[p + 2] : 0;
        size_t open = doc.find('>', p), close = doc.find("</p>", p);
        if (open == doc.npos || close == doc.npos) break;
        if (!isSpace(after) && after != '>') { p += 2; continue; }
        const std::string tag = doc.substr(p, open - p);
        std::vector<Syllable> lead, back;
        std::string plain;
        struct Span { double begin, end; bool bg; };
        std::vector<Span> stack;
        for (size_t i = open + 1; i < close;) {
            if (doc[i] == '<') {
                size_t e = doc.find('>', i);
                auto t = std::string_view(doc).substr(i, e - i);
                if (t.substr(0, 5) == "<span") { if (t.back() != '/') stack.push_back({clockMs(attr(t, "begin")), clockMs(attr(t, "end")), attr(t, "ttm:role") == "x-bg"}); }
                else if (t.substr(0, 6) == "</span" && !stack.empty()) stack.pop_back();
                i = e + 1;
                continue;
            }
            size_t e = std::min(doc.find('<', i), close);
            const std::string raw = entities(doc.substr(i, e - i));
            i = e;
            bool bg = false;
            for (auto& s : stack) bg |= s.bg;
            auto& target = bg ? back : lead;
            if (!stack.empty() && std::isfinite(stack.back().begin)) {
                const auto& s = stack.back();
                target.push_back({s.begin, std::max(0.0, (std::isfinite(s.end) ? s.end : s.begin) - s.begin), spaces(raw)});
            } else if (trim(raw).empty()) { if (!target.empty() && !raw.empty()) target.back().text += " "; }
            else plain += raw;
        }
        LyricLine l;
        const double b = clockMs(attr(tag, "begin")), e = clockMs(attr(tag, "end"));
        l.time = std::isfinite(b) ? b : lead.empty() ? 0 : lead[0].time;
        l.dur = std::isfinite(b) && std::isfinite(e) ? std::max(0.0, e - b) : 0;
        l.text = lead.empty() ? squash(plain) : join(lead);
        if (!lead.empty()) l.time = std::min(l.time, lead[0].time);
        l.bg = join(back);
        l.words = std::move(lead); l.bgWords = std::move(back);
        finish(l);
        lines.push_back(std::move(l));
        singers.push_back(attr(tag, "ttm:agent"));
        p = close + 4;
    }
    align(lines, singers, types);
    return settleLines(std::move(lines));
}

Lines parseKpoe(const std::string& body, double* length) {
    Json r = Json::parse(body);
    if (length) { double d = r["metadata"]["duration"].num(); *length = d > 1000 ? d / 1000 : d; }
    std::map<std::string, std::string> types;
    for (auto& [k, v] : r["metadata"]["agents"].fields) types[k] = v["type"].str("person");
    Lines lines;
    std::vector<std::string> singers;
    for (auto& row : r["lyrics"].items) {
        LyricLine l;
        l.time = row["time"].num(); l.dur = row["duration"].num();
        for (auto& s : row["syllabus"].items) (s["isBackground"].truth() ? l.bgWords : l.words).push_back({s["time"].num(), s["duration"].num(), s["text"].str()});
        l.text = l.words.empty() ? trim(row["text"].str()) : join(l.words);
        if (!l.words.empty()) l.time = std::min(l.time, l.words[0].time);
        l.bg = join(l.bgWords);
        finish(l); splitBacking(l);
        lines.push_back(std::move(l));
        singers.push_back(row["element"]["singer"].str());
    }
    align(lines, singers, types);
    return settleLines(std::move(lines));
}

Lines parseLrc(const std::string& src) {
    const double offset = lrcOffset(src);
    Lines lines;
    for (auto& row : rows(src)) {
        std::vector<double> stamps;
        size_t i = 0;
        double ms = 0;
        while (i < row.size() && row[i] == '[') {
            size_t n = stamp(row, i + 1, ']', ms);
            if (n == row.npos) break;
            stamps.push_back(ms); i = n;
        }
        if (stamps.empty()) continue;
        std::string body = row.substr(i);
        LyricLine l;
        for (size_t w = body.find('<'); w != body.npos;) {
            size_t n = stamp(body, w + 1, '>', ms);
            if (n == body.npos) { w = body.find('<', w + 1); continue; }
            size_t e = body.find('<', n);
            l.words.push_back({ms - offset, 0, body.substr(n, e == body.npos ? e : e - n)});
            w = e;
        }
        for (size_t w = 0; w < l.words.size(); w++) l.words[w].dur = w + 1 < l.words.size() ? std::max(0.0, l.words[w + 1].time - l.words[w].time) : 600;
        std::erase_if(l.words, [](auto& s) { return s.text.empty(); });
        l.text = l.words.empty() ? squash(body) : join(l.words);
        if (credit(l.text)) continue;
        for (double t : stamps) { LyricLine c = l; c.time = t - offset; finish(c); splitBacking(c); lines.push_back(std::move(c)); }
    }
    return settleLines(std::move(lines));
}

Lines parseQrc(const std::string& src) {
    std::string text = src;
    if (size_t p = src.find("LyricContent=\""); p != src.npos) { p += 14; text = entities(src.substr(p, src.find('"', p) - p)); }
    const double offset = lrcOffset(text);
    Lines lines;
    for (auto& row : rows(text)) {
        double a, d; int used = 0;
        if (sscanf(row.c_str(), "[%lf,%lf]%n", &a, &d, &used) != 2 || !used) continue;
        LyricLine l;
        size_t i = size_t(used);
        while (i < row.size()) {
            // The text itself may hold brackets, so look for "(digits,digits)".
            size_t p = i; double wt = 0, wd = 0; int n = 0;
            for (;; p++) {
                p = row.find('(', p);
                if (p == row.npos) break;
                n = 0;
                if (sscanf(row.c_str() + p, "(%lf,%lf)%n", &wt, &wd, &n) == 2 && n) break;
            }
            if (p == row.npos) break;
            if (p > i) l.words.push_back({wt - offset, wd, row.substr(i, p - i)});
            i = p + size_t(n);
        }
        l.text = join(l.words);
        if (l.text.empty() || credit(l.text)) continue;
        l.time = a - offset; l.dur = d;
        finish(l); splitBacking(l);
        lines.push_back(std::move(l));
    }
    return settleLines(std::move(lines));
}

Lines parseMusixmatch(const std::string& body) {
    Json r = Json::parse(body);
    Json rich = r["richsync"] ? r["richsync"] : r["data"]["richsync"] ? r["data"]["richsync"] : r["lyrics"]["richsync"];
    if (rich.type == Json::String) rich = Json::parse(rich.text);
    const Json& list = rich.type == Json::Array ? rich : r["lyrics"].type == Json::Array ? r["lyrics"] : r["data"]["lyrics"]["lines"] ? r["data"]["lyrics"]["lines"] : r["lines"];
    Lines lines;
    for (auto& row : list.items) {
        const bool ts = row.has("ts");
        auto first = [](const Json& j, std::initializer_list<const char*> k) { for (auto n : k) if (j.has(n)) return j[n].num(); return 0.0; };
        const double start = ts ? row["ts"].num() * 1000 : first(row, {"time", "startTimeMs", "start"});
        const double end = ts ? first(row, {"te", "ts"}) * 1000 : first(row, {"endTimeMs", "end"});
        const Json& words = row["syllabus"] ? row["syllabus"] : row["l"] ? row["l"] : row["words"];
        LyricLine l;
        for (size_t j = 0; j < words.items.size(); j++) {
            auto& w = words.items[j];
            double a, b;
            if (ts && w.has("o")) { a = start + w["o"].num() * 1000; b = words.at(j + 1).has("o") ? start + words.at(j + 1)["o"].num() * 1000 : end; }
            else { a = first(w, {"time", "startTimeMs", "start"}); b = first(w, {"endTimeMs", "end"}); }
            std::string t = w.has("text") ? w["text"].str() : w["c"].str();
            if (!t.empty()) l.words.push_back({a, w.has("duration") ? w["duration"].num() : std::max(0.0, b - a), t});
        }
        l.time = start; l.dur = std::max(0.0, end - start);
        l.text = l.words.empty() ? trim(row["text"].str(row["x"].str())) : join(l.words);
        finish(l); splitBacking(l);
        lines.push_back(std::move(l));
    }
    return settleLines(std::move(lines));
}

static std::string dropBrackets(const std::string& s, bool all) {
    static const char* tags[] = {"official", "music video", "music audio", "video", "audio", "lyric", "visuali", "mv", "hd", "4k", "feat", "ft.", "ft "};
    std::string o;
    for (size_t i = 0; i < s.size();) {
        if (s[i] == '(' || s[i] == '[') {
            size_t e = s.find(s[i] == '(' ? ')' : ']', i);
            if (e != s.npos) {
                std::string in = lower(s.substr(i + 1, e - i - 1));
                bool drop = all;
                for (auto t : tags) drop |= !in.rfind(t, 0);
                if (drop) { while (!o.empty() && isSpace(o.back())) o.pop_back(); i = e + 1; continue; }
            }
        }
        o += s[i++];
    }
    return trim(o);
}
static void dropEnd(std::string& s, const std::string& tail) {
    if (s.size() > tail.size() && lower(s.substr(s.size() - tail.size())) == tail) s = trim(s.substr(0, s.size() - tail.size()));
}
std::string searchTitle(std::string s) { s = dropBrackets(s, false); dropEnd(s, " - topic"); return s; }
std::string searchArtist(std::string s) { dropEnd(s, " - topic"); dropEnd(s, "vevo"); return trim(s); }
std::string normalise(const std::string& s) {
    std::string o;
    for (unsigned char c : lower(dropBrackets(s, true)))
        if (isalnum(c) || c >= 0x80) o += char(c); else if (!o.empty() && o.back() != ' ') o += ' ';
    return trim(o);
}

static bool kana(char32_t c) { return (c >= 0x3041 && c <= 0x30ff) || (c >= 0xff66 && c <= 0xff9f); }
static bool kanji(char32_t c) { return (c >= 0x3400 && c <= 0x9fff) || (c >= 0xf900 && c <= 0xfaff); }

// Optional helper for Japanese: reads {"lines": [...]} and writes it back romanised.
static bool romajiHelper(Lines& lines) {
#ifdef __linux__
    static const bool found = system("command -v caelestia-romaji >/dev/null 2>&1") == 0;
    if (!found) return false;
    Json rowsJ = Json::array();
    auto words = [](const std::vector<Syllable>& w) {
        Json a = Json::array();
        for (auto& s : w) { Json o; o.set("time", s.time * 1000); o.set("duration", s.dur * 1000); o.set("text", s.text); a.push(o); }
        return a;
    };
    for (auto& l : lines) {
        Json o; o.set("time", l.time * 1000); o.set("duration", l.dur * 1000); o.set("text", l.text); o.set("agent", l.end ? "end" : "start");
        o.set("syllabus", words(l.words));
        if (l.bg.empty()) o.set("bg", Json()); else { Json b; b.set("text", l.bg); b.set("syllabus", words(l.bgWords)); o.set("bg", b); }
        rowsJ.push(o);
    }
    Json in; in.set("lines", rowsJ);
    static std::atomic<int> turn{0}; // several songs or sources can be spelled out at once
    const fs::path tmp = cacheDir() / ("romaji-" + std::to_string(getpid()) + "-" + std::to_string(turn++) + ".json");
    if (!writeFile(tmp, in.dump())) return false;
    std::string out;
    if (FILE* p = popen(("nice -n 5 caelestia-romaji < '" + tmp.string() + "' 2>/dev/null").c_str(), "r")) {
        char b[8192]; size_t n;
        while ((n = fread(b, 1, sizeof b, p)) > 0) out.append(b, n);
        pclose(p);
    }
    std::error_code ec; fs::remove(tmp, ec);
    Json r = Json::parse(out);
    if (r["lines"].items.size() != lines.size()) return false;
    auto back = [](const Json& a) { std::vector<Syllable> w; for (auto& s : a.items) w.push_back({s["time"].num() / 1000, s["duration"].num() / 1000, s["text"].str()}); return w; };
    for (size_t i = 0; i < lines.size(); i++) {
        auto& j = r["lines"].items[i];
        lines[i].text = j["text"].str(lines[i].text);
        if (!lines[i].words.empty()) lines[i].words = back(j["syllabus"]);
        if (!lines[i].bg.empty()) { lines[i].bg = j["bg"]["text"].str(lines[i].bg); if (!lines[i].bgWords.empty()) lines[i].bgWords = back(j["bg"]["syllabus"]); }
    }
    return true;
#else
    (void)lines; return false;
#endif
}

// The system's own dictionary, on Windows and macOS. A word sung in several pieces becomes one that lasts as long.
static bool romajiSystem(Lines& lines) {
    size_t read = 0, missed = 0;
    auto small = [](std::string_view a) { return a == "は" ? "wa" : a == "へ" ? "e" : a == "を" ? "o" : ""; };
    auto convert = [&](std::string& text, std::vector<Syllable>& words) {
        std::string whole = text;
        if (!words.empty()) { whole.clear(); for (auto& w : words) whole += w.text; }
        const std::u32string u = toU32(whole);
        if (std::none_of(u.begin(), u.end(), [](char32_t c) { return kana(c) || kanji(c); })) return;
        const auto found = plat::japanese(whole);
        if (found.empty()) { missed++; return; }
        // Every character belongs to one piece; a word goes to the piece it starts in.
        std::vector<size_t> piece(u.size(), 0);
        if (!words.empty()) { size_t at = 0; for (size_t i = 0; i < words.size(); i++) for (size_t n = toU32(words[i].text).size(); n && at < u.size(); n--) piece[at++] = i; }
        std::vector<std::string> out(std::max<size_t>(1, words.size()));
        std::vector<size_t> last(out.size(), 0);
        for (size_t i = 0; i < last.size(); i++) last[i] = i;
        size_t at = 0, before = out.size(); bool twice = false;
        auto plain = [&](size_t to) { for (; at < to && at < u.size(); at++) { auto& o = out[piece[at]]; const std::string c = toU8(std::u32string(1, u[at] == U'　' ? U' ' : u[at] == U'、' ? U',' : u[at] == U'。' ? U'.' : u[at])); if (!o.empty() && o.back() == ' ' && (c == "," || c == "." || c == " ")) o.pop_back(); o += c; } };
        for (auto& r : found) {
            if (r.from < at || r.to > u.size()) continue;
            const std::u32string_view w(u.data() + r.from, r.to - r.from);
            const bool ja = std::any_of(w.begin(), w.end(), [](char32_t c) { return kana(c) || kanji(c); });
            plain(r.from);
            if (!ja) { plain(r.to); continue; }
            std::string latin = small(toU8(std::u32string(w)));
            if (latin.empty()) latin = r.latin;
            if (latin.empty()) { missed++; plain(r.to); continue; }
            read++;
            const size_t p = piece[r.from], q = piece[r.to - 1];
            // A word cut after a small tsu doubles the next consonant: nazo~tsu, ta is nazotta.
            const bool joined = twice && before < out.size();
            if (joined) { latin.insert(0, latin.rfind("ch", 0) == 0 ? "t" : latin.substr(0, 1)); if (auto& o = out[before]; !o.empty() && o.back() == ' ') o.pop_back(); }
            twice = false;
            if (latin.size() > 4 && latin.compare(latin.size() - 4, 4, "~tsu") == 0) { latin.resize(latin.size() - 4); twice = true; }
            before = p;
            if (!joined && !out[p].empty() && out[p].back() != ' ' && out[p].back() != '(' && out[p].back() != '"') out[p] += ' ';
            out[p] += latin + ' ';
            last[p] = std::max(last[p], q);
            at = r.to;
        }
        plain(u.size());
        if (words.empty()) { text = trim(out[0]); return; }
        for (size_t i = 0; i < words.size(); i++) if (last[i] > i) { auto& e = words[last[i]]; const bool alone = std::all_of(out.begin() + long(i) + 1, out.begin() + long(last[i]) + 1, [](auto& o) { return o.empty(); }); const double end = alone ? e.time + e.dur : e.time; words[i].dur = std::max(words[i].dur, end - words[i].time); }
        for (size_t i = 0; i < words.size(); i++) words[i].text = out[i];
        std::erase_if(words, [](auto& s) { return trim(s.text).empty(); });
        if (!words.empty()) while (!words.back().text.empty() && words.back().text.back() == ' ') words.back().text.pop_back();
        text = join(words);
    };
    Lines tried = lines;
    for (auto& l : tried) { convert(l.text, l.words); convert(l.bg, l.bgWords); }
    if (!read || missed * 5 > read) return false;
    lines = std::move(tried);
    return true;
}

Lines romanised(Lines lines, bool hindi) {
    bool hasKana = false, hasKanji = false;
    for (auto& l : lines) for (char32_t c : toU32(l.text + l.bg)) { hasKana |= kana(c); hasKanji |= kanji(c); }
    if (hasKana || hasKanji) {
        if (romajiHelper(lines) || (hasKana && romajiSystem(lines))) return lines;
        // Kanji readings need a dictionary. The original script is better than a wrong reading.
        if (hasKana && hasKanji) return lines;
    }
    std::string lang = hindi ? "hi" : "und";
    // Cyrillic letters are read differently from language to language; the whole song tells which one it is.
    std::u32string all; for (auto& l : lines) all += toU32(l.text + l.bg) + U' ';
    for (size_t i = 0; i < all.size(); i++) {
        const char32_t c = all[i], n = i + 1 < all.size() ? all[i + 1] : 0;
        if (std::u32string_view(U"іїєґІЇЄҐ").find(c) != std::u32string_view::npos) { lang = "uk"; break; }
        if (std::u32string_view(U"јљњћђџЈЉЊЋЂЏ").find(c) != std::u32string_view::npos) { lang = "sr"; break; }
        if (c == U'ъ' && std::u32string_view(U"еёюя").find(n) == std::u32string_view::npos) { lang = "bg"; break; }
    }
    auto convert = [&](std::string& text, std::vector<Syllable>& words) {
        bool foreign = false;
        for (char32_t c : toU32(text)) foreign |= c >= 0x370 && !(c >= 0x1e00 && c < 0x2e80);
        if (!foreign) return;
        // Arabic and Hebrew spell out few vowels; the original reads better unless asked for.
        if (S.abjad < 0.5f) for (char32_t c : toU32(text)) if ((c >= 0x590 && c < 0x900) || (c >= 0xfb1d && c < 0xff00 && !(c >= 0xfe00 && c < 0xfe70))) return;
        if (words.empty()) { text = utage::romanize(text, lang); return; }
        std::vector<std::string> seg;
        for (auto& w : words) seg.push_back(w.text);
        seg = utage::romanize_segments(seg, lang);
        for (size_t i = 0; i < words.size(); i++) words[i].text = seg[i];
        std::erase_if(words, [](auto& s) { return s.text.empty(); });
        text = join(words);
    };
    for (auto& l : lines) { convert(l.text, l.words); convert(l.bg, l.bgWords); }
    return lines;
}
}

// ---- the race ---------------------------------------------------------------

namespace {
struct Provider { const char *id, *name; float Settings::*on; };
const Provider kProviders[] = { // best first within the same precision
    {"lyricsplus", "LyricsPlus", &Settings::lyricsplus}, {"betterlyrics", "BetterLyrics", &Settings::betterlyrics},
    {"portato", "Portato", &Settings::portato}, {"bini", "BiniLyrics", &Settings::bini}, {"lrcmux", "LrcMux", &Settings::lrcmux},
    {"unison", "Unison", &Settings::unison}, {"kugou", "KuGou", &Settings::kugou}, {"lrclib", "LRCLIB", &Settings::lrclib},
    {"musixmatch", "Musixmatch", &Settings::musixmatch},
    {"youtube", "YouTube captions", &Settings::youtube}}; // only when the others have nothing
const char* kHosts[] = {"https://lyricsplus.prjktla.my.id", "https://lyricsplus.atomix.one", "https://lyricsplus.binimum.org",
    "https://lyricsplus.prjktla.workers.dev", "https://lyricsplus-seven.vercel.app", "https://lyrics-plus-backend.vercel.app"};
int rankOf(const std::string& id) { int i = 0; for (auto& p : kProviders) { if (id == p.id) return i; i++; } return id == "local" ? -200 : i; }
int rankFor(const std::string& id, bool words) { return (words ? 0 : 100) + rankOf(id) + (id == "youtube" ? 500 : 0); }
std::string nameOf(const std::string& id) { for (auto& p : kProviders) if (id == p.id) return p.name; return id == "local" ? "Your file" : id; }
std::string query(std::initializer_list<std::pair<const char*, std::string>> q) {
    std::string o;
    for (auto& [k, v] : q) { if (v.empty() || v == "0") continue; if (!o.empty()) o += '&'; o += k; o += '=' + net::escape(v); }
    return o;
}
void toSeconds(Lines& l) {
    auto w = [](std::vector<Syllable>& v) { for (auto& s : v) { s.time /= 1000; s.dur /= 1000; } };
    for (auto& x : l) { x.time /= 1000; x.dur /= 1000; w(x.words); w(x.bgWords); }
}
Json wordsJson(const std::vector<Syllable>& w) {
    Json a = Json::array();
    for (auto& s : w) { Json t = Json::array(); t.push(s.time); t.push(s.dur); t.push(s.text); a.push(t); }
    return a;
}
std::vector<Syllable> wordsFrom(const Json& a) { std::vector<Syllable> w; for (auto& t : a.items) w.push_back({t.at(0).num(), t.at(1).num(), t.at(2).str()}); return w; }
}

const LyricSource* LyricStore::current() const { for (auto& s : sources) if (s.id == selected) return &s; return nullptr; }

bool LyricStore::drifted(const LyricSource& s) const {
    if (s.wrong && (S.alignWords < 0.5f || s.tuned.empty())) return true;
    if (info.length <= 0) return false;
    if (s.length > 0) return std::fabs(s.length - info.length) > 15;
    // It does not say how long its version is, but the song is known, and this is a remix or a loop of it.
    if (s.id != "local" && s.id != "youtube" && album.length > 0 && info.length > album.length * 1.6) return true;
    return s.lastEnd > 0 && s.lastEnd - info.length > 15;
}

void LyricStore::clear() { album = {}; recognised = timed = watching = asked = plain = led = checked = false; sources.clear(); selected.clear(); lines.clear(); onScreen.clear(); pinned = false; shownAt = 0; queried = 0; showing++; revision++; }

void LyricStore::track(const TrackInfo& t) {
    TrackInfo n = t;
    n.title = lyr::searchTitle(t.title);
    n.artist = lyr::searchArtist(t.artist);
    const std::string low = lower(n.title);
    const std::string k = n.title.empty() || low == "a site is playing media" || low == "unknown title" ? "" : lower(squash(n.artist)) + " - " + lower(squash(n.title)) + " | " + lower(squash(t.album));
    if (k == key) {
        info.length = n.length;
        // Browsers often publish the real length late. Search again if it disproves what is shown.
        auto* c = current();
        if (!k.empty() && n.length > 0 && std::fabs(n.length - queried) > 15 && !pinned && (!c || drifted(*c)) && S.online) { begin(); }
        return;
    }
    key = k; info = n; titled = t.title;
    request++; pending.clear();
    clear();
    loading = !k.empty();
    if (!k.empty()) {
        // A file named after the song wins over everything else.
        const fs::path local = configDir() / "lyrics" / (n.artist + " - " + n.title + ".lrc");
        if (std::error_code ec; n.title.find('/') == n.title.npos && fs::exists(local, ec)) {
            LyricSource s{.id = "local", .name = nameOf("local"), .rank = -200, .lines = lyr::parseLrc(readFile(local))};
            toSeconds(s.lines);
            s.words = lyr::hasWords(s.lines);
            sources.push_back(std::move(s));
        }
        const bool hit = restore();
        if (!hit && S.online) begin();
        else { reconsider(); if (S.online) unanswered(request); }
    }
    if (changed) changed();
}

void LyricStore::refetch() {
    request++; pending.clear();
    std::error_code ec;
    fs::remove(cacheDir() / "lyrics" / (hex(hash64(key)) + ".json"), ec);
    std::erase_if(sources, [](auto& s) { return s.id != "local"; });
    pinned = false; selected.clear();
    if (!key.empty()) begin();
}

// Asked for the name of a video, services answer with whatever comes close. The song's own name is found first.
void LyricStore::begin() {
    album = {}; recognised = timed = asked = plain = led = checked = false;
    if (const auto r = match::read(named()); r.titles.size() < 2 && !r.channel) return fetch();
    const int req = ++request;
    pending.clear();
    queried = info.length;
    loading = lines.empty();
    recognised = watching = true;
    recognise(req, 0);
}

void LyricStore::get(int req, const std::string& id, const std::string& url, int timeout, std::function<Lines(const std::string&, double&)> parse) {
    net::get(url, timeout, [=, this](std::string body) -> MainFn {
        double len = 0;
        Lines l;
        if (!body.empty()) l = parse(body, len);
        toSeconds(l);
        return [=, this, l = std::move(l)]() mutable { settle(req, id, std::move(l), len); };
    }, {"Accept: application/json"});
}

void LyricStore::fetch() {
    const int req = ++request;
    queried = info.length; asked = true;
    startedAt = now();
    grace = false;
    loading = lines.empty();
    pending.clear();
    for (auto& p : kProviders) if (S.*p.on && std::string_view(p.id) != "youtube") pending.insert(p.id);
    if (pending.empty()) { loading = false; return; }
    const TrackInfo& t = album.title.empty() ? info : album;
    const std::string sec = std::to_string(int(std::round(t.length)));
    auto on = [&](const char* id) { return pending.count(id) > 0; };
    if (on("bini")) net::get("https://lyrics-api.binimum.org/?" + query({{"track", t.title}, {"artist", t.artist}, {"album", t.album}, {"duration", sec}}), 5000, [=, this](std::string b) -> MainFn {
        Json hit = Json::parse(b)["results"].at(0);
        const std::string url = hit["lyricsUrl"].str();
        double d = hit["duration"].num(hit["durationInMillis"].num() / 1000);
        if (d > 1000) d /= 1000;
        return [=, this] {
            if (url.rfind("https://", 0)) return settle(req, "bini", {}, 0);
            get(req, "bini", url, 6000, [d](const std::string& s, double& len) { auto l = lyr::parseTtml(s, &len); if (d > 0) len = d; return l; });
        };
    });
    if (on("betterlyrics")) get(req, "betterlyrics", "https://lyrics-api.boidu.dev/getLyrics?" + query({{"s", t.title}, {"a", t.artist}, {"d", sec}, {"al", t.album}}), 6000,
        [](const std::string& s, double& len) { return lyr::parseTtml(Json::parse(s)["ttml"].str(), &len); });
    if (on("portato")) get(req, "portato", "https://lyrics-api.boidu.dev/qq/getLyrics?" + query({{"s", t.title}, {"a", t.artist}, {"d", sec}, {"al", t.album}}), 5000, [](const std::string& s, double& len) {
        Json r = Json::parse(s);
        const Json& j = r["ttml"] ? r["ttml"] : r["lyrics"] ? r["lyrics"] : r["content"];
        if (j.type != Json::String) return lyr::parseKpoe(s, &len);
        if (contains(j.text, "<tt")) return lyr::parseTtml(j.text, &len);
        auto q = lyr::parseQrc(j.text);
        return q.empty() ? lyr::parseLrc(j.text) : q;
    });
    if (on("lyricsplus")) lyricsPlus(req, 0);
    if (on("lrcmux")) get(req, "lrcmux", "https://api.lrcmux.dev/compat/kpoe/v2/lyrics/get?" + query({{"title", t.title}, {"artist", t.artist}, {"duration", sec}}), 8000,
        [](const std::string& s, double& len) { return lyr::parseKpoe(s, &len); });
    if (on("unison")) get(req, "unison", "https://unison.boidu.dev/lyrics?" + query({{"song", t.title}, {"artist", t.artist}, {"album", t.album}, {"duration", sec}}), 6000, [](const std::string& s, double& len) -> Lines {
        Json r = Json::parse(s);
        const Json& d = r["data"];
        if (!r["success"].truth() || lower(d["syncType"].str()) == "plain") return {};
        return lower(d["format"].str()) == "ttml" ? lyr::parseTtml(d["lyrics"].str(), &len) : lyr::parseLrc(d["lyrics"].str());
    });
    if (on("lrclib")) get(req, "lrclib", "https://lrclib.net/api/get?" + query({{"track_name", t.title}, {"artist_name", t.artist}, {"album_name", t.album}, {"duration", sec}}), 7000, [](const std::string& s, double& len) {
        Json r = Json::parse(s); len = r["duration"].num(); return lyr::parseLrc(r["syncedLyrics"].str());
    });
    if (on("musixmatch")) get(req, "musixmatch", "https://lyrics.paxsenix.org/musixmatch/lyrics?" + query({{"type", "word"}, {"q", t.title + " " + t.artist}, {"t", t.title}, {"a", t.artist}, {"enchanted", "true"}, {"alt", "true"}, {"parse", "true"}, {"v", "2"}, {"d", sec}}), 8000, [t](const std::string& s, double& len) -> Lines {
        Json r = Json::parse(s);
        const Json& m = r["cachedMeta"] ? r["cachedMeta"] : r["metadata"] ? r["metadata"] : r["track"] ? r["track"] : r["data"]["track"];
        len = m["duration"].num();
        const auto a = lyr::normalise(m["title"].str()), b = lyr::normalise(t.title), c = lyr::normalise(m["artist"].str()), d = lyr::normalise(t.artist);
        if (!a.empty() && !b.empty() && !contains(a, b) && !contains(b, a)) return {};
        if (!c.empty() && !d.empty() && !contains(c, d) && !contains(d, c)) return {};
        if (t.length > 0 && len > 0 && std::fabs(len - t.length) > 15) return {};
        return lyr::parseMusixmatch(s);
    });
    if (on("kugou")) net::get("https://lyrics.kugou.com/search?" + query({{"ver", "1"}, {"man", "yes"}, {"client", "pc"}, {"keyword", t.artist + " - " + t.title}, {"duration", std::to_string(int(t.length * 1000))}}), 8000, [=, this](std::string b) -> MainFn {
        Json best; double bestD = 1e9;
        Json reply = Json::parse(b);
        for (auto& c : reply["candidates"].items) {
            const double d = t.length > 0 && c["duration"].num() > 0 ? std::fabs(c["duration"].num() - t.length * 1000) : 0;
            if (d <= 8000 && d < bestD) { best = c; bestD = d; }
        }
        const std::string id = best["id"].str(), ak = best["accesskey"].str();
        const double len = best["duration"].num() / 1000;
        return [=, this] {
            if (id.empty()) return settle(req, "kugou", {}, 0);
            get(req, "kugou", "https://lyrics.kugou.com/download?" + query({{"fmt", "lrc"}, {"charset", "utf8"}, {"client", "pc"}, {"ver", "1"}, {"id", id}, {"accesskey", ak}}), 6000,
                [len](const std::string& s, double& l) { l = len; return lyr::parseLrc(base64(Json::parse(s)["content"].str())); });
        };
    });
}

void LyricStore::lyricsPlus(int req, size_t host) { // volunteer mirrors; walk them until one answers
    if (req != request) return;
    if (host >= std::size(kHosts)) return settle(req, "lyricsplus", {}, 0);
    const TrackInfo& t = album.title.empty() ? info : album;
    net::get(std::string(kHosts[host]) + "/v2/lyrics/get?" + query({{"title", t.title}, {"artist", t.artist}, {"duration", std::to_string(int(std::round(t.length)))}, {"album", t.album}}), 4500, [=, this](std::string b) -> MainFn {
        double len = 0;
        Lines l = lyr::parseKpoe(b, &len);
        toSeconds(l);
        return [=, this, l = std::move(l)]() mutable { if (l.empty()) lyricsPlus(req, host + 1); else settle(req, "lyricsplus", std::move(l), len); };
    });
}

void LyricStore::settle(int req, const std::string& id, Lines l, double length) {
    if (req != request) return;
    pending.erase(id);
    if (lyr::hasTiming(l)) {
        LyricSource s;
        s.id = id; s.name = nameOf(id); s.words = lyr::hasWords(l); s.length = length;
        s.lastEnd = l.back().time + l.back().dur;
        s.rank = rankFor(id, s.words);
        s.lines = std::move(l);
        std::erase_if(sources, [&](auto& o) { return o.id == id; });
        sources.push_back(std::move(s));
        std::stable_sort(sources.begin(), sources.end(), [](auto& a, auto& b) { return a.rank < b.rank; });
    }
    inspect();
    reconsider();
    if (pending.empty()) { loading = false; if (!sources.empty()) save(); tune(); unanswered(req); }
    if (changed) changed();
}

// ---- songs the services do not know under that name or length ----------------
void LyricStore::unanswered(int req) {
    if (req != request || key.empty()) return;
    // Services file a song under its singer; the writer's name beside it hides most of them.
    if (!pinned && asked && !led && sources.size() < 4) {
        led = true;
        TrackInfo t = album.title.empty() ? info : album;
        if (const std::string first = match::lead(t.artist); !first.empty() && !match::read(t).channel) { if (album.title.empty()) plain = true; t.artist = first; album = t; return fetch(); }
    }
    // Nothing under the song's own name: the name the player gives may still be known.
    if (!pinned && sources.empty() && !album.title.empty() && !plain) { plain = true; album = {}; return fetch(); }
    const bool good = std::any_of(sources.begin(), sources.end(), [&](auto& s) { return !drifted(s); });
    // Some services answer without saying how long their version is, so nobody knows yet whether it fits.
    const LyricSource* c = current();
    const bool blind = c && c->length <= 0 && c->id != "local" && c->id != "youtube";
    if (!pinned && (!good || blind) && !recognised) { recognised = watching = true; if (!good) loading = true; return recognise(req, 0); }
    watching = false;
    // A few seconds more or less than the album version are usually a scene without music.
    auto off = [&](const LyricSource& s) { const double l = s.length > 0 ? s.length : album.length; return s.id != "local" && s.id != "youtube" && l > 0 && std::fabs(l - info.length) > 3; };
    // A timing the reader set by hand is left alone, or it would be moved twice.
    if (byHand()) return;
    if (!timed && info.length > 0 && info.length < 1200 && (!good ? sources.empty() ? S.youtube > 0.5f : true : c && off(*c))) { timed = true; watchVideo(req); }
    // The right length says little about when the words are sung.
    else if (!timed && !checked && good && c && S.online && info.length > 0 && info.length < 1200 && (info.album.empty() || !yt::idOf(info.url).empty() || match::read(named()).channel)) { timed = true; watchVideo(req, true); }
}
void LyricStore::recognise(int req, size_t round) {
    const match::Reading want = match::read(named(), round);
    auto known = [=, this](const TrackInfo& found) {
        const bool same = std::fabs(found.length - info.length) <= 3 && std::any_of(sources.begin(), sources.end(), [&](auto& s) { return !drifted(s); });
        album = found;
        if (same) unanswered(req); else fetch();
    };
    // Not in any shop. YouTube Music lists more, and knows the song's own length.
    if (round >= match::rounds(want)) return knownWidely(named(), [=, this](TrackInfo found) -> MainFn {
        found.title = lyr::searchTitle(found.title);
        return [=, this] {
            if (req != request) return;
            if (!found.title.empty()) return known(found);
            if (!asked) return fetch();
            loading = false; unanswered(req); if (changed) changed();
        };
    });
    match::search(want, round, [=, this](std::string b) -> MainFn {
        TrackInfo found; int top = 0;
        const Json reply = Json::parse(b);
        for (auto& r : reply["results"].items) {
            const double length = r["trackTimeMillis"].num() / 1000;
            const int score = match::fit(want, r["trackName"].str(), r["artistName"].str(), r["collectionName"].str(), length);
            if (score > top) { top = score; found = {lyr::searchTitle(r["trackName"].str()), r["artistName"].str(), r["collectionName"].str(), "", length}; }
        }
        return [=, this, silent = b.empty()] {
            if (req != request) return;
            if (silent && !asked) { recognised = false; return fetch(); } // no reply at all: do not keep the reader waiting, ask again afterwards
            if (!top) return recognise(req, round + 1);
            known(found);
        };
    });
}
void LyricStore::watchVideo(int req, bool fits) {
    loading = lines.empty(); watching = true;
    yt::look(named(), [=, this](yt::Video v) {
        if (req != request) return;
        net::work([=, this, all = sources, length = info.length, studio = album.length, name = titled]() mutable -> MainFn {
            bool any = false; std::vector<std::string> moved;
            for (auto& s : all) {
                const double own = s.length > 0 ? s.length : studio;
                if (fits) {
                    if (s.id == "local" || s.id == "youtube" || (s.length > 0 && std::fabs(s.length - length) > 3) || !yt::correct(s.lines, own > 0 ? own : length, v, length)) continue;
                    s.length = length; s.lastEnd = s.lines.back().time + s.lines.back().dur; s.fitted = any = true; moved.push_back(s.id);
                    continue;
                }
                if (s.id == "local" || s.id == "youtube" || own <= 0 || own < length * 0.5 || std::fabs(own - length) <= 3 || !yt::align(s.lines, own, v, length, name)) continue;
                s.length = length; s.lastEnd = s.lines.back().time + s.lines.back().dur; s.fitted = any = true; moved.push_back(s.id);
            }
            return [=, this, all = std::move(all)]() mutable {
                if (req != request) return;
                watching = loading = false;
                const bool noted = fits && v.answered && !checked;
                if (noted) checked = true;
                if (byHand()) return; // set meanwhile
                if (any) { sources = std::move(all); inspect(); tune(); }
                if (S.youtube > 0.5f && v.own && !v.captions.empty() && v.captions[0].size() >= 4 && sources.empty()) {
                    LyricSource s{.id = "youtube", .name = nameOf("youtube"), .length = info.length, .lastEnd = v.captions[0].back().time, .rank = rankFor("youtube", false), .lines = v.captions[0]};
                    for (auto& l : s.lines) l.words.clear();
                    std::erase_if(sources, [](auto& o) { return o.id == "youtube"; });
                    sources.push_back(std::move(s)); any = true;
                }
                if (any) {
                    if (auto* c = current(); c && std::find(moved.begin(), moved.end(), c->id) != moved.end()) show(*c);
                    reconsider(); save();
                } else if (noted) save();
                if (changed) changed();
            };
        });
    });
}

size_t LyricStore::skipOf(const LyricSource& s) const { return S.skipCredits > 0.5f ? s.skip : 0; }
void LyricStore::inspect() {
    const TrackInfo& t = album.title.empty() ? info : album; // credits name the song, not the video
    lyr::inspect(sources, t.title, t.artist);
    // A later answer can reveal one more line that nobody sings.
    if (auto* c = current(); c && skipOf(*c) != shownSkip) show(*c);
}

// Show the best result once nothing better can still arrive, or after a short
// wait; swap later only when it is clearly worth interrupting the reader.
void LyricStore::reconsider() {
    if (pinned) return;
    const LyricSource* best = nullptr;
    for (auto& s : sources) if (!drifted(s) && (!best || s.rank < best->rank)) best = &s;
    if (!best) { if (pending.empty()) loading = false; return; }
    auto* cur = current();
    if (cur && cur->id == best->id) { loading = false; return; }
    if (!cur) {
        bool blocked = false;
        for (auto& p : pending) blocked |= rankOf(p) < best->rank;
        if (!blocked || grace) show(*best);
        return;
    }
    if (drifted(*cur) || (best->rank < cur->rank && ((best->words && !cur->words) || now() - shownAt < 4.5))) show(*best);
}
void lyricTick(LyricStore& s) {
    if (s.grace || s.pending.empty() || now() - s.startedAt < 1.5) return;
    s.grace = true;
    s.reconsider();
}

void LyricStore::show(const LyricSource& src) {
    selected = src.id;
    if (!shownAt) shownAt = now();
    loading = false;
    shownSkip = skipOf(src);
    const int turn = ++showing; // only a later choice or another song replaces this one; a search that goes on does not
    const Lines& from = S.alignWords > 0.5f && !src.tuned.empty() ? src.tuned : src.lines;
    Lines sung(from.begin() + long(shownSkip), from.end());
    if (!S.romanise) { lines = std::move(sung); onScreen = src.id; revision++; if (changed) changed(); return; }
    // Transliteration loads ICU rules, so it stays off the render thread.
    net::work([=, this, id = src.id, l = std::move(sung), hindi = S.hindi != 0]() mutable -> MainFn {
        l = lyr::romanised(std::move(l), hindi);
        return [=, this, l = std::move(l)]() mutable {
            if (turn != showing) return;
            lines = std::move(l); onScreen = id; revision++;
            if (changed) changed();
        };
    });
}
void LyricStore::select(const std::string& id, bool byUser) {
    for (auto& s : sources) if (s.id == id) { pinned = byUser; show(s); save(); return; }
}
void LyricStore::automatic() { pinned = false; selected.clear(); shownAt = 0; reconsider(); save(); }
void LyricStore::reload() { if (auto* c = current()) show(*c); }
void LyricStore::retimed() {
    const LyricSource* c = current();
    if (c && !drifted(*c)) show(*c);
    reconsider();
}
// Compares every source with every other, so it runs once they have all answered, off the main thread.
void LyricStore::tune() {
    if (sources.size() < 3 || std::none_of(sources.begin(), sources.end(), [](auto& s) { return s.words; })) return;
    tuning++;
    net::work([=, this, req = request, all = sources]() mutable -> MainFn {
        lyr::tune(all);
        return [=, this, all = std::move(all)]() mutable {
            tuning--;
            if (req != request) return;
            bool shown = false;
            for (auto& s : sources) for (auto& t : all) {
                // Lines that changed in the meantime are compared again by whoever changed them.
                if (s.id != t.id || s.lines.size() != t.lines.size() || s.lines.front().time != t.lines.front().time || (s.tuned.empty() && t.tuned.empty())) continue;
                s.tuned = std::move(t.tuned); shown = shown || s.id == selected;
            }
            if (S.alignWords < 0.5f) return;
            if (auto* c = current(); c && shown) show(*c);
            reconsider();
        };
    });
}

void LyricStore::save() {
    if (key.empty()) return;
    Json j;
    j.set("version", 6); j.set("key", key); if (checked) j.set("checked", true); j.set("selected", pinned ? selected : "");
    if (!album.title.empty()) { Json a; a.set("title", album.title); a.set("artist", album.artist); a.set("album", album.album); a.set("length", album.length); j.set("song", a); }
    Json list = Json::array();
    for (auto& s : sources) {
        if (s.id == "local") continue;
        Json o; o.set("id", s.id); o.set("length", s.length); if (s.fitted) o.set("fitted", true);
        Json rowsJ = Json::array();
        for (auto& l : s.lines) {
            Json r; r.set("t", l.time); r.set("d", l.dur); r.set("x", l.text);
            if (l.end) r.set("e", true);
            if (!l.words.empty()) r.set("w", wordsJson(l.words));
            if (!l.bg.empty()) { r.set("b", l.bg); if (!l.bgWords.empty()) r.set("bw", wordsJson(l.bgWords)); }
            rowsJ.push(r);
        }
        o.set("lines", rowsJ);
        list.push(o);
    }
    j.set("sources", list);
    net::work([path = cacheDir() / "lyrics" / (hex(hash64(key)) + ".json"), j = std::move(j)]() -> MainFn { writeFile(path, j.dump()); return {}; });
}
std::vector<LyricSource> sourcesFrom(const Json& j) {
    std::vector<LyricSource> sources;
    for (auto& o : j["sources"].items) {
        LyricSource s;
        s.id = o["id"].str(); s.name = nameOf(s.id); s.length = o["length"].num();
        // Before 0.1.3 only the length told that the lines had been moved.
        const double album = j["song"]["length"].num(); s.fitted = o["fitted"].truth() || (album > 0 && s.length > 0 && std::fabs(s.length - album) > 3);
        for (auto& r : o["lines"].items) {
            LyricLine l;
            l.time = r["t"].num(); l.dur = r["d"].num(); l.text = r["x"].str(); l.end = r["e"].truth();
            l.words = wordsFrom(r["w"]); l.bg = r["b"].str(); l.bgWords = wordsFrom(r["bw"]);
            s.lines.push_back(std::move(l));
        }
        if (s.lines.empty()) continue;
        s.words = lyr::hasWords(s.lines);
        s.lastEnd = s.lines.back().time + s.lines.back().dur;
        s.rank = rankFor(s.id, s.words);
        sources.push_back(std::move(s));
    }
    return sources;
}
bool LyricStore::restore() {
    const fs::path path = cacheDir() / "lyrics" / (hex(hash64(key)) + ".json");
    Json j = Json::parse(readFile(path));
    if (j["key"].str() != key) return false;
    // Before version 2 a video's lyrics were asked for under the video's name, and could be another version's.
    if (j["version"].num() < 2 && S.online && j["selected"].str().empty() && (match::read(named()).titles.size() > 1 || match::read(named()).channel)) return false;
    // Captions were the last resort. The song may be found by now.
    if (j["version"].num() < 5 && S.online && j["selected"].str().empty() && j["sources"].items.size() == 1 && j["sources"].items[0]["id"].str() == "youtube") return false;
    if (const Json a = j["song"]; !a["title"].str().empty()) { album = {a["title"].str(), a["artist"].str(), a["album"].str(), "", a["length"].num()}; recognised = true; }
    std::error_code ec;
    fs::last_write_time(path, fs::file_time_type::clock::now(), ec); // keep recent songs in the cache
    for (auto& s : sourcesFrom(j)) sources.push_back(std::move(s));
    if (sources.empty() || (sources.size() == 1 && sources[0].id == "local")) { album = {}; recognised = false; return false; }
    checked = j["checked"].truth() && j["version"].num() >= 6; // earlier, captions in several languages were passed over
    inspect();
    tune();
    const std::string want = j["selected"].str();
    for (auto& s : sources) if (!want.empty() && s.id == want) { pinned = true; show(s); break; }
    return true;
}

// utage --tune saved.json …: what the aligner does to real songs, as they are and after spoiling one source.
void tuneReport(int n, char** files) {
    auto miss = [](const Lines& a, const Lines& b) { std::vector<double> d; for (size_t i = 0; i < a.size(); i++) d.push_back(std::fabs(a[i].time - b[i].time)); std::sort(d.begin(), d.end()); return std::pair{d[d.size() / 2], d[d.size() * 9 / 10]}; };
    for (int f = 0; f < n; f++) {
        const Json j = Json::parse(readFile(files[f]));
        auto all = sourcesFrom(j); if (all.empty()) continue;
        lyr::inspect(all, j["song"]["title"].str(), j["song"]["artist"].str());
        printf("%s: %zu sources\n", j["key"].str().substr(0, 60).c_str(), all.size());
        const double t0 = now(); lyr::tune(all); const double took = now() - t0;
        for (auto& s : all) if (!s.tuned.empty()) { auto [m, x] = miss(s.tuned, s.lines); printf("  moved %s%s: middle %.2f s, tenth worst %.2f s, first line %.2f -> %.2f\n", s.id.c_str(), s.wrong ? " (was rejected)" : "", m, x, s.lines[s.skip].time, s.tuned[s.skip].time); if (n < 4) for (size_t i = s.skip; i < std::min(s.lines.size(), s.skip + 60); i += 3) printf("      %7.2f -> %7.2f  %s\n", s.lines[i].time, s.tuned[i].time, s.lines[i].text.c_str()); }
        for (auto& s : all) if (s.words && s.wrong && s.tuned.empty()) printf("  rejected and not repaired: %s (%zu lines)\n", s.id.c_str(), s.lines.size());
        const std::vector<LyricSource> good = all;
        for (size_t k = 0; k < good.size(); k++) if (good[k].words && good[k].tuned.empty() && !good[k].wrong) for (int kind = 0; kind < 4; kind++) {
            auto bad = good; auto& s = bad[k]; unsigned seed = 7;
            for (auto& l : s.lines) {
                seed = seed * 1103515245u + 12345u;
                const double d = kind == 0 ? 1.4 : kind == 1 ? l.time * 0.012 : kind == 2 ? (l.time < 90 ? 0.8 : -2.2) : (double(seed >> 16 & 1023) / 1023 - 0.5) * 5;
                l.time += d; for (auto* v : {&l.words, &l.bgWords}) for (auto& w : *v) w.time += d;
            }
            lyr::tune(bad);
            auto [m, x] = miss(s.lines, good[k].lines);
            static const char* names[] = {"shift", "drift", "step", "random"};
            if (s.tuned.empty()) printf("  spoiled %s %s: left alone (off by %.2f)\n", s.id.c_str(), names[kind], m);
            else { auto [m2, x2] = miss(s.tuned, good[k].lines); printf("  spoiled %s %s: middle %.2f -> %.2f, tenth worst %.2f -> %.2f\n", s.id.c_str(), names[kind], m, m2, x, x2); }
        }
        printf("  %.0f ms\n", took * 1000);
    }
}

void drain();
// utage --captions "title" "artist" seconds saved.json: real lyrics against the video's captions, as they are and spoiled.
void captionReport(const char* title, const char* artist, double length, const char* file) {
    const auto all = sourcesFrom(Json::parse(readFile(file)));
    TrackInfo t; t.title = title; t.artist = artist; t.length = length;
    yt::Video v; bool back = false;
    yt::look(t, [&](yt::Video got) { v = std::move(got); back = true; });
    for (const double until = now() + 40; !back && now() < until;) { drain(); std::this_thread::sleep_for(std::chrono::milliseconds(10)); }
    printf("%s: video %s, own captions %d of %zu\n", title, v.id.c_str(), int(v.own), v.captions.size());
    if (v.captions.empty()) return;
    for (auto& s : all) {
        if (s.id == "youtube" || s.lines.size() < 6 || (s.length > 0 && std::fabs(s.length - length) > 3)) continue;
        std::string out = "  " + s.id + (s.words ? " words" : " lines") + ": ";
        const double t0 = now();
        Lines good = s.lines; const bool touched = yt::correct(good, length, v, length);
        if (touched) { std::vector<double> d; for (size_t i = 0; i < std::min(good.size(), s.lines.size()); i++) d.push_back(good[i].time - s.lines[i].time); std::sort(d.begin(), d.end()); char b[80]; snprintf(b, sizeof b, "CHANGED (middle %+.1f s, %zu -> %zu lines)", d[d.size() / 2], s.lines.size(), good.size()); out += b; }
        else out += "untouched";
        const Lines truth = good;
        for (int kind = 0; kind < 5; kind++) {
            Lines bad = truth; const double mid = truth[truth.size() / 2].time;
            for (auto& l : bad) {
                const double was = l.time, to = kind == 0 ? was + 3 : kind == 1 ? was * 1.03 : kind == 2 ? was + (was < mid ? 0 : -4) : kind == 3 ? (was < mid ? was + length - mid : was - mid) : was + 0.6;
                const double k = kind == 1 ? 1.03 : 1;
                for (auto* w : {&l.words, &l.bgWords}) for (auto& x : *w) { x.time = to + (x.time - was) * k; x.dur *= k; }
                l.time = to; l.dur *= k;
            }
            std::stable_sort(bad.begin(), bad.end(), [](auto& a, auto& b) { return a.time < b.time; });
            const bool did = yt::correct(bad, length, v, length);
            std::vector<double> d; // each repaired line against the nearest true line with its words
            for (auto& l : bad) { double near = 99; for (auto& g : truth) if (g.text == l.text) near = std::min(near, std::fabs(g.time - l.time)); d.push_back(near); }
            std::sort(d.begin(), d.end());
            static const char* names[] = {"3 s late", "3% slow", "jump", "halves swapped", "0.6 s late"};
            char b[90]; if (did) snprintf(b, sizeof b, " | %s: %.2f/%.2f (%zu%%)", names[kind], d[d.size() / 2], d[d.size() * 9 / 10], bad.size() * 100 / truth.size()); else snprintf(b, sizeof b, " | %s: left", names[kind]);
            out += b;
        }
        // Captions that hear wrongly must never move lyrics that are right.
        int harmed[4]{};
        for (int kind = 0; kind < 4; kind++) for (unsigned seed = 1; seed <= 5; seed++) {
            yt::Video w = v; unsigned r = seed * 7919;
            auto next = [&] { r = r * 1103515245u + 12345u; return double(r >> 16 & 1023) / 1023; };
            for (auto& all : w.captions) for (auto& c : all) {
                if (kind == 0 || kind == 3) { std::string o; std::istringstream in(c.text); for (std::string x; in >> x;) { o += next() < (kind == 3 ? 0.4 : 0.6) ? "mumble" : x; o += ' '; } c.text = o; c.words.clear(); }
                const double d = kind == 1 ? (next() - 0.5) * 8 : kind == 2 ? (next() < 0.3 ? 5 : 0) : kind == 3 ? (next() - 0.5) * 5 : 0;
                c.time += d; for (auto& x : c.words) x.time += d;
            }
            for (auto& c : w.captions) std::stable_sort(c.begin(), c.end(), [](auto& a, auto& b) { return a.time < b.time; });
            Lines l = truth; harmed[kind] += yt::correct(l, length, w, length);
        }
        out += " | bad captions: " + std::to_string(harmed[0]) + std::to_string(harmed[1]) + std::to_string(harmed[2]) + std::to_string(harmed[3]) + " of 5 each";
        printf("%s  [%.0f ms]\n", out.c_str(), (now() - t0) * 1000);
    }
}
