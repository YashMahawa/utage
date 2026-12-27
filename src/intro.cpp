// Finds what is not sung: title and credit lines before the first words, and sources
// that answered with another song. Labels give most of it away; the other sources settle the rest.
#include "lyrics.hpp"
#include "util.hpp"
#include <algorithm>
#include <set>

namespace lyr {
namespace {
std::string flat(const std::string& s) { // letters and digits only, single spaces
    std::string o;
    for (char32_t c : toU32(lower(s))) {
        const bool letter = c < 0x80 ? isalnum(int(c)) != 0 : !((c >= 0x2000 && c < 0x2070) || (c >= 0x3000 && c < 0x3040) || (c >= 0xFF00 && c < 0xFF10) || (c >= 0xFF1A && c < 0xFF21) || c == 0xA0);
        if (c == '\'' || c == 0x2019) continue;
        if (letter) { char b[4]; int n = 0; if (c < 0x80) b[n++] = char(c); else if (c < 0x800) { b[n++] = char(0xC0 | c >> 6); b[n++] = char(0x80 | (c & 63)); } else if (c < 0x10000) { b[n++] = char(0xE0 | c >> 12); b[n++] = char(0x80 | (c >> 6 & 63)); b[n++] = char(0x80 | (c & 63)); } else { b[n++] = char(0xF0 | c >> 18); b[n++] = char(0x80 | (c >> 12 & 63)); b[n++] = char(0x80 | (c >> 6 & 63)); b[n++] = char(0x80 | (c & 63)); } o.append(b, size_t(n)); }
        else if (!o.empty() && o.back() != ' ') o += ' ';
    }
    return trim(o);
}
std::vector<std::string> split(const std::string& s) {
    std::vector<std::string> w; std::string cur;
    for (char c : s) if (c == ' ') { if (!cur.empty()) w.push_back(cur); cur.clear(); } else cur += c;
    if (!cur.empty()) w.push_back(cur);
    return w;
}
const char* kRoles[] = {"lyric", "lyrics", "lyricist", "lyricists", "music", "composed", "composer", "composers", "written", "writer", "writers", "songwriter", "songwriters", "produced", "producer", "producers", "production",
    "arranged", "arranger", "arrangement", "published", "publisher", "publishers", "mixed", "mixing", "mix", "mastered", "mastering", "engineered", "engineer", "engineers", "recorded", "recording", "vocal", "vocals", "guitar", "guitars",
    "bass", "drums", "piano", "keyboards", "strings", "programmed", "programming", "performed", "copyright", "isrc", "op", "sp", "label"};
const char* kMarks[] = {"词", "詞", "曲", "编", "編", "制作", "製作", "混音", "母带", "母帶", "监制", "監製", "出品", "发行", "發行", "录音", "錄音", "吉他", "贝斯", "鼓", "键盘", "和声", "和聲", "演唱", "原唱", "歌手", "配唱", "版权", "版權", "작사", "작곡", "편곡", "노래"};
bool role(const std::string& w) { for (auto r : kRoles) if (w == r) return true; return false; }
size_t colon(const std::string& s, size_t& width) {
    const size_t a = s.find(':'), b = s.find("：");
    width = b < a ? 3 : 1;
    return std::min(a, b);
}
// "Lyrics by: …", "作词：…", "Produced by …"
bool labelled(const std::string& t) {
    size_t n = 1; const size_t p = colon(t, n);
    if (p != t.npos && p < 60) {
        const std::string head = t.substr(0, p);
        for (auto m : kMarks) if (head.size() <= 30 && contains(head, m)) return true;
        const auto w = split(flat(head));
        if (w.size() >= 2 && w.size() <= 6 && w.back() == "by") return true;
        if (!w.empty() && w.size() <= 6) for (auto& x : w) if (role(x)) return true;
    }
    const auto w = split(flat(t));
    return w.size() >= 3 && w.size() <= 14 && w[1] == "by" && role(w[0]);
}
bool titled(const std::string& t, const std::string& title, const std::string& artist) {
    const std::string name = normalise(title), who = normalise(artist);
    if (name.empty()) return false;
    for (const char* dash : {" - ", " – ", " — ", "-"}) {
        const size_t p = t.find(dash);
        if (p == t.npos || !p) continue;
        const std::string a = normalise(t.substr(0, p)), b = normalise(t.substr(p + strlen(dash)));
        if (a.empty() || b.empty()) continue;
        auto artistIn = [&](const std::string& s) { for (auto& w : split(who)) if (w.size() > 2 || who.size() <= 3) for (auto& x : split(s)) if (x == w) return true; return false; };
        auto titleIn = [&](const std::string& s) { return s == name || (s.size() > 3 && name.rfind(s, 0) == 0) || (name.size() > 3 && s.rfind(name, 0) == 0); };
        if ((titleIn(a) && artistIn(b)) || (titleIn(b) && artistIn(a))) return true;
    }
    // The bare title with a bracketed note, as in "Song (Demo)", is a heading; without one it may be sung.
    const bool note = contains(t, "(") || contains(t, "（") || contains(t, "《");
    const std::string whole = flat(t), base = flat(title.substr(0, title.find_first_of("([")));
    return note && !base.empty() && whole.rfind(base, 0) == 0 && split(whole).size() <= split(base).size() + 3 && (contains(whole, "demo") || contains(whole, "live") || contains(whole, "remix") || contains(whole, "version") || contains(t, "《"));
}
// "Lady Gaga/Bruno Mars/Andrew Watt": people, divided by slashes.
bool people(const std::string& t, const std::string& artist) {
    size_t parts = 1, named = 0, from = 0;
    const auto who = split(normalise(artist));
    for (size_t i = 0; i <= t.size(); i++) {
        if (i < t.size() && t[i] != '/') continue;
        const std::string raw = trim(t.substr(from, i - from));
        const auto w = split(flat(raw));
        if (w.empty() || w.size() > 5 || (static_cast<unsigned char>(raw[0]) < 0x80 && islower(raw[0]))) return false;
        for (auto& x : w) if (x.size() > 2 && std::find(who.begin(), who.end(), x) != who.end()) { named++; break; }
        if (i < t.size()) parts++;
        from = i + 1;
    }
    return parts >= 3 || (parts == 2 && named);
}
// A heading that names another recording of the song than the one playing.
bool otherTake(const std::string& heading, const std::string& title) {
    const std::string h = " " + flat(heading) + " ", t = " " + flat(title) + " ";
    for (auto w : {" live ", " remix ", " demo ", " acoustic ", " cover ", " karaoke ", " instrumental ", " sped up ", " slowed ", " nightcore "}) if (contains(h, w) && !contains(t, w)) return true;
    for (auto w : {"现场", "現場", "翻唱", "伴奏", "ライブ", "라이브"}) if (contains(heading, w) && !contains(title, w)) return true;
    return false;
}
// Do two sources sing the same lines at the same moments? 1 yes, 0 no, -1 too little in common.
using Opening = std::pair<double, std::string>; // when a line starts, and its first three words
std::vector<Opening> openings(const Lines& l, size_t from) {
    std::vector<Opening> o;
    for (size_t i = from; i < l.size(); i++) if (const auto w = split(flat(l[i].text)); w.size() >= 3) o.push_back({l[i].time, w[0] + " " + w[1] + " " + w[2]});
    return o;
}
int together(const std::vector<Opening>& a, const std::vector<Opening>& b) {
    std::vector<double> gaps;
    for (auto& x : a) {
        double nearest = 1e9;
        for (auto& y : b) if (x.second == y.second) nearest = std::min(nearest, std::fabs(x.first - y.first)); // lines may be cut at different places, but start alike
        if (nearest < 1e8) gaps.push_back(nearest);
    }
    if (gaps.size() < 4) return -1;
    std::nth_element(gaps.begin(), gaps.begin() + long(gaps.size() / 2), gaps.end());
    return gaps[gaps.size() / 2] < 2.5;
}
// Most of the line's words turn up together in one or two neighbouring lines there.
bool sungIn(const std::string& line, const Lines& other, size_t from) {
    const auto want = split(flat(line));
    if (want.empty()) return true;
    for (size_t i = from; i < other.size(); i++) {
        std::string near = flat(other[i].text + " " + other[i].bg);
        if (i + 1 < other.size()) near += " " + flat(other[i + 1].text);
        const auto w = split(near); const std::set<std::string> have(w.begin(), w.end());
        size_t hit = 0; for (auto& x : want) hit += have.count(x);
        if (hit * 10 >= want.size() * 6) return true;
        if (want.size() == 1 && want[0].size() > 6 && contains(near, want[0])) return true; // scripts without spaces
    }
    return false;
}
std::set<std::string> vocabulary(const Lines& l, size_t from) {
    std::set<std::string> v;
    for (size_t i = from; i < l.size(); i++) for (auto& w : split(flat(l[i].text))) if (w.size() > 3) v.insert(w);
    return v;
}
bool latin(const std::set<std::string>& v) { size_t n = 0; for (auto& w : v) n += static_cast<unsigned char>(w[0]) < 0x80; return n * 2 > v.size(); }
}

void inspect(std::vector<LyricSource>& sources, const std::string& title, const std::string& artist) {
    for (auto& s : sources) {
        s.skip = 0; s.wrong = false;
        if (s.id == "local") continue; // the person's own file is right by definition
        while (s.skip < s.lines.size() && (labelled(s.lines[s.skip].text) || titled(s.lines[s.skip].text, title, artist))) s.skip++;
        if (s.skip == s.lines.size()) { s.wrong = true; s.skip = 0; } // nothing but credits
    }
    // Writers' names without a label: other sources list the same names in their credits.
    std::string credits;
    for (auto& s : sources) for (size_t i = 0; i < s.skip; i++) credits += " " + flat(s.lines[i].text) + " ";
    // What the labels miss, and only with proof that nobody else sings it. Sung ad-libs stay.
    for (auto& s : sources) while (!s.wrong && s.id != "local" && s.skip + 1 < s.lines.size()) {
        const std::string& t = s.lines[s.skip].text;
        bool cut = labelled(t) || titled(t, title, artist);
        if (!cut) {
            size_t others = 0, sung = 0, width = 1;
            for (auto& o : sources) if (&o != &s && !o.wrong && o.id != "local" && !o.lines.empty()) { others++; sung += sungIn(t, o.lines, o.skip); }
            const size_t p = colon(t, width);
            const std::string after = p == t.npos ? "" : trim(t.substr(p + width));
            const bool note = p != t.npos && !after.empty() && after[0] != '"' && after.rfind("“", 0) && s.skip > 0;    // "Commissioning country: …"
            const bool writer = people(t, artist) || (split(flat(t)).size() >= 2 && contains(credits, " " + flat(t) + " "));                    // the same names stand in another source's credits
            size_t w2 = 1; const std::string before = s.skip ? s.lines[s.skip - 1].text : "";
            const bool wrapped = s.skip > 0 && labelled(before) && colon(before, w2) == before.npos && s.lines[s.skip].time - s.lines[s.skip - 1].time < 1.5 && split(flat(t)).size() <= 4; // "Lyrics by Ava / Adam Levine"
            cut = (others < 2 && people(t, artist)) || (others >= 2 && ((!sung && (note || writer)) || (wrapped && sung * 4 <= others)));
        }
        if (!cut) break;
        s.skip++;
    }
    // Another recording: named in the heading, or timed unlike sources that agree with each other.
    const size_t n = sources.size();
    std::vector<int> marked(n), with(n), against(n);
    size_t plain = 0;
    for (size_t i = 0; i < n; i++) {
        for (size_t k = 0; k < std::min<size_t>(sources[i].skip, 2); k++) marked[i] |= titled(sources[i].lines[k].text, title, artist) && otherTake(sources[i].lines[k].text, title);
        plain += !marked[i] && !sources[i].wrong;
    }
    for (size_t i = 0; i < n; i++) if (marked[i] && plain && sources[i].id != "local") sources[i].wrong = true;
    std::vector<std::vector<Opening>> starts;
    for (auto& s : sources) starts.push_back(openings(s.lines, s.skip));
    std::vector<std::vector<int>> agree(n, std::vector<int>(n, -1));
    for (size_t i = 0; i < n; i++) for (size_t j = i + 1; j < n; j++) if (!sources[i].wrong && !sources[j].wrong) {
        agree[i][j] = agree[j][i] = together(starts[i], starts[j]);
        if (agree[i][j] >= 0) for (size_t k : {i, j}) (agree[i][j] ? with : against)[k]++;
    }
    const int most = n ? *std::max_element(with.begin(), with.end()) : 0;
    for (size_t i = 0; i < n; i++) if (sources[i].id != "local" && most >= 2 && with[i] * 2 < most && against[i] >= 2) sources[i].wrong = true;
    // Another song altogether: it shares few words while the rest agree with each other.
    if (sources.size() < 4) return;
    std::vector<std::set<std::string>> words;
    for (auto& s : sources) words.push_back(vocabulary(s.lines, s.skip));
    auto alike = [&](size_t a, size_t b) {
        size_t hit = 0; const auto &x = words[a].size() < words[b].size() ? words[a] : words[b], &y = words[a].size() < words[b].size() ? words[b] : words[a];
        for (auto& w : x) hit += y.count(w);
        return x.empty() ? 1.f : float(hit) / float(x.size());
    };
    std::vector<int> friends(sources.size());
    for (size_t a = 0; a < sources.size(); a++) for (size_t b = 0; b < sources.size(); b++) friends[a] += a != b && alike(a, b) > 0.6f;
    const size_t best = size_t(std::max_element(friends.begin(), friends.end()) - friends.begin());
    if (friends[best] < 2) return;
    for (size_t a = 0; a < sources.size(); a++)
        sources[a].wrong |= sources[a].id != "local" && words[a].size() >= 12 && friends[a] * 2 < friends[best] && alike(a, best) < 0.4f && latin(words[a]) == latin(words[best]);
}
}
