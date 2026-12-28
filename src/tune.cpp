// Word-by-word lyrics are the nicest to read and sometimes the worst timed. When the other services agree with
// each other on when lines start, a source that is off is moved, line by line, to where they say it belongs.
#include "lyrics.hpp"
#include "util.hpp"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>
#include <sstream>
#include <tuple>

namespace lyr {
namespace {
struct Token { std::string text; double at; size_t line; bool first, exact; }; // exact: its moment is known, not guessed
double middle(std::vector<double> v) { std::nth_element(v.begin(), v.begin() + long(v.size() / 2), v.end()); return v[v.size() / 2]; }
bool latin(const Lines& l) { size_t a = 0, b = 0; for (auto& x : l) for (unsigned char c : x.text) (c < 0x80 ? a : b) += c >= 0x80 || isalpha(c); return a * 3 > b; }
// Services spell the same sung word differently once it is in Latin letters: pehle, pahle, pehley.
std::string bones(const std::string& w) {
    std::string o;
    for (char c : w) if (!strchr("aeiouyhw", c) && (o.empty() || o.back() != c)) o += c == 'v' ? 'b' : c == 'z' ? 'j' : c;
    return o.empty() ? w.substr(0, 1) : o;
}
std::vector<Token> tokens(const Lines& lines, size_t skip, bool rough) {
    std::vector<Token> out;
    for (size_t i = skip; i < lines.size(); i++) {
        auto& l = lines[i];
        bool first = true;
        auto add = [&](const std::string& text, double at, bool exact) {
            std::istringstream in(normalise(text));
            for (std::string s; in >> s; first = exact = false) out.push_back({rough ? bones(s) : s, at, i, first, exact});
        };
        if (l.words.empty()) add(l.text, l.time, true);
        else { // syllables of one word come as pieces; a space tells them apart
            std::string word; double at = 0;
            for (auto& w : l.words) {
                if (word.empty()) at = w.time;
                word += w.text;
                if (!word.empty() && word.back() == ' ') { add(word, at, true); word.clear(); }
            }
            if (!word.empty()) add(word, at, true);
        }
    }
    return out;
}
// For each line of a: how much later b starts it, and the other way round. Only moments both sources state are compared.
using Offsets = std::map<size_t, double>;
std::pair<Offsets, Offsets> compare(const std::vector<Token>& a, const std::vector<Token>& b) {
    std::pair<Offsets, Offsets> off;
    if (a.size() < 12 || b.size() < 12 || a.size() > 1500 || b.size() > 1500) return off;
    const size_t w = b.size() + 1;
    std::vector<uint16_t> best((a.size() + 1) * w);
    for (size_t i = a.size(); i--;) for (size_t j = b.size(); j--;)
        best[i * w + j] = a[i].text == b[j].text ? uint16_t(best[(i + 1) * w + j + 1] + 1) : std::max(best[(i + 1) * w + j], best[i * w + j + 1]);
    if (best[0] * 2 < std::min(a.size(), b.size())) return off; // other words, another song
    std::map<size_t, size_t> count[2], hit[2]; Offsets start[2];
    for (auto& t : a) count[0][t.line]++;
    for (auto& t : b) count[1][t.line]++;
    for (size_t i = 0, j = 0; i < a.size() && j < b.size();)
        if (a[i].text == b[j].text) {
            hit[0][a[i].line]++; hit[1][b[j].line]++;
            if (a[i].first && b[j].exact) start[0][a[i].line] = b[j].at - a[i].at;
            if (b[j].first && a[i].exact) start[1][b[j].line] = a[i].at - b[j].at;
            i++; j++;
        }
        else if (best[(i + 1) * w + j] >= best[i * w + j + 1]) i++; else j++;
    for (int k = 0; k < 2; k++) for (auto& [line, d] : start[k]) if (hit[k][line] * 3 >= count[k][line] * 2) (k ? off.second : off.first)[line] = d;
    return off;
}
void place(LyricLine& l, double by, double k) { // moved, and spoken faster or slower from its start
    const double from = l.time;
    auto to = [&](double t) { return from + by + (t - from) * k; };
    for (auto* v : {&l.words, &l.bgWords}) for (auto& w : *v) { w.time = to(w.time); w.dur *= k; }
    l.time += by; l.dur *= k;
}
}

void tune(std::vector<LyricSource>& sources) {
    std::vector<size_t> who;
    for (size_t i = 0; i < sources.size(); i++) { sources[i].tuned.clear(); if (sources[i].id != "youtube" && sources[i].id != "local" && sources[i].lines.size() >= sources[i].skip + 8) who.push_back(i); }
    const size_t n = who.size();
    if (n < 3) return; // two that disagree prove nothing
    size_t inLatin = 0; for (size_t i : who) inLatin += latin(sources[i].lines);
    const bool mixed = inLatin && inLatin < n;
    std::vector<std::vector<Token>> words;
    for (size_t i : who) words.push_back(tokens(mixed ? romanised(sources[i].lines, true) : sources[i].lines, sources[i].skip, mixed));
    std::vector<std::vector<std::map<size_t, double>>> off(n, std::vector<std::map<size_t, double>>(n));
    std::vector<std::vector<double>> apart(n, std::vector<double>(n, 1e9));
    for (size_t a = 0; a < n; a++) for (size_t b = a + 1; b < n; b++) std::tie(off[a][b], off[b][a]) = compare(words[a], words[b]);
    for (size_t a = 0; a < n; a++) for (size_t b = 0; b < n; b++) if (a != b) {
        std::vector<double> d; for (auto& [l, x] : off[a][b]) d.push_back(std::fabs(x));
        if (d.size() >= 6) apart[a][b] = middle(d);
    }
    // Copies of one another are one witness, not two.
    std::vector<size_t> origin(n);
    for (size_t a = 0; a < n; a++) { origin[a] = a; for (size_t b = 0; b < a; b++) if (std::min(apart[a][b], apart[b][a]) < 0.012) { origin[a] = origin[b]; break; } }
    auto near = [&](size_t a, size_t b) { return std::min(apart[a][b], apart[b][a]) < 0.4; };
    auto witnesses = [&](const std::vector<size_t>& group) { std::vector<size_t> o; for (size_t g : group) if (std::find(o.begin(), o.end(), origin[g]) == o.end()) o.push_back(origin[g]); return o.size(); };
    std::vector<size_t> trusted, backing(n);
    for (size_t a = 0; a < n; a++) { std::vector<size_t> g{a}; for (size_t b = 0; b < n; b++) if (b != a && std::all_of(g.begin(), g.end(), [&](size_t x) { return near(x, b); })) g.push_back(b); backing[a] = witnesses(g); if (backing[a] > witnesses(trusted)) trusted = g; }
    if (witnesses(trusted) < 2) return;
    for (size_t a = 0; a < n; a++) {
        LyricSource& s = sources[who[a]];
        if (!s.words || std::find(trusted.begin(), trusted.end(), a) != trusted.end() || backing[a] >= witnesses(trusted)) continue; // as many say it is right
        // Where the trusted ones put each line; they have to agree about it.
        struct Known { size_t line; double by; };
        std::vector<Known> known;
        for (size_t l = s.skip; l < s.lines.size(); l++) {
            std::map<size_t, std::vector<double>> votes;
            for (size_t t : trusted) if (auto f = off[a][t].find(l); f != off[a][t].end()) votes[origin[t]].push_back(f->second);
            std::vector<double> v; for (auto& [o, x] : votes) v.push_back(middle(x));
            if (v.size() < 2) continue;
            std::sort(v.begin(), v.end());
            const double m = v.size() % 2 ? v[v.size() / 2] : (v[v.size() / 2 - 1] + v[v.size() / 2]) / 2;
            size_t agree = 0; for (double x : v) agree += std::fabs(x - m) < 0.4;
            if (agree >= 2) known.push_back({l, m});
        }
        const size_t sung = s.lines.size() - s.skip;
        if (known.size() < 6 || known.size() * 2 < sung) continue;
        // A source that leaves out part of the song stays out, however well the rest can be placed.
        std::vector<double> covers;
        for (size_t t : trusted) covers.push_back(double(off[t][a].size()) / double(sources[who[t]].lines.size() - sources[who[t]].skip));
        if (middle(covers) < 0.7) continue;
        size_t far = 0; for (auto& k : known) far += std::fabs(k.by) > 0.35;
        if (far * 6 < known.size()) continue; // nobody would notice
        // Off by a constant, in steps or slowly drifting can be put right. Lines scattered at random are a
        // bad recording of the song, and moving them would only hide that.
        std::vector<double> jump; for (size_t i = 1; i < known.size(); i++) jump.push_back(std::fabs(known[i].by - known[i - 1].by));
        if (middle(jump) > 0.45) continue;
        // A line follows its neighbours, which evens out the wobble of hand-made timings.
        std::vector<Known> even;
        for (size_t i = 0; i < known.size(); i++) {
            std::vector<double> v;
            for (size_t k = i < 2 ? 0 : i - 2; k < std::min(known.size(), i + 3); k++) if (std::fabs(known[k].by - known[i].by) < 0.5) v.push_back(known[k].by);
            double sum = 0; for (double x : v) sum += x;
            even.push_back({known[i].line, sum / double(v.size())});
        }
        Lines moved = s.lines;
        size_t e = 0;
        for (size_t l = 0; l < moved.size(); l++) {
            while (e < even.size() && even[e].line < l) e++;
            double by;
            if (e == even.size()) by = even.back().by;
            else if (even[e].line == l || !e) by = even[e].by;
            else { // nobody else has this line: between two that moved alike it moves in between, else with the closer one
                const Known &p = even[e - 1], &q = even[e];
                const double span = s.lines[q.line].time - s.lines[p.line].time, u = span > 0 ? (s.lines[l].time - s.lines[p.line].time) / span : 0;
                by = std::fabs(p.by - q.by) < 1 ? p.by + (q.by - p.by) * u : u < 0.5 ? p.by : q.by;
            }
            place(moved[l], by, 1);
        }
        bool sane = true;
        for (size_t l = 0; l + 1 < moved.size(); l++) {
            const double was = s.lines[l + 1].time - s.lines[l].time, is = moved[l + 1].time - moved[l].time;
            if (is < -0.05 && was >= 0) { sane = false; break; }
            // A line that ended before the next one began still does.
            const double end = moved[l].dur, room = is - 0.02;
            if (s.lines[l].dur <= was + 0.02 && end > room && room > 0.2) place(moved[l], 0, std::max(0.6, room / end));
        }
        if (!sane || moved.front().time < -2) continue;
        for (auto& l : moved) if (l.time < 0) place(l, -l.time, 1);
        std::vector<double> begins; for (size_t t : trusted) begins.push_back(sources[who[t]].lines[sources[who[t]].skip].time);
        if (std::fabs(moved[s.skip].time - middle(begins)) > 8) continue;
        s.tuned = std::move(moved);
    }
}
}
