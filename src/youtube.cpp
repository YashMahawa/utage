#include "youtube.hpp"
#include "json.hpp"
#include "match.hpp"
#include "net.hpp"
#include "updates.hpp"
#include "util.hpp"
#include <SDL3/SDL_process.h>
#include <SDL3/SDL_stdinc.h>
#include <SDL3/SDL_timer.h>
#include <algorithm>
#include <functional>
#include <map>
#include <cmath>

namespace yt {
std::string idOf(const std::string& url) {
    size_t p = url.find("youtu.be/");
    if (p != url.npos) p += 9;
    else if (contains(url, "youtube.com") && ((p = url.find("?v=")) != url.npos || (p = url.find("&v=")) != url.npos)) p += 3;
    else return {};
    std::string id = url.substr(p, 11);
    for (char c : id) if (!isalnum((unsigned char)c) && c != '-' && c != '_') return {};
    return id.size() == 11 ? id : "";
}

// ---- which video ------------------------------------------------------------
static std::string pick(const std::string& body, const TrackInfo& t) {
    const Json reply = Json::parse(body);
    const std::string want = lyr::normalise(lyr::searchTitle(match::untagged(t.title)));
    const std::string channel = lyr::normalise(lyr::searchArtist(t.artist));
    std::string best; double top = 0;
    for (auto& section : reply["contents"]["twoColumnSearchResultsRenderer"]["primaryContents"]["sectionListRenderer"]["contents"].items)
        for (auto& row : section["itemSectionRenderer"]["contents"].items) {
            const Json& v = row["videoRenderer"];
            const std::string id = v["videoId"].str(), title = lyr::normalise(lyr::searchTitle(match::untagged(v["title"]["runs"].at(0)["text"].str())));
            double length = 0;
            for (char c : v["lengthText"]["simpleText"].str() + ":") { static int part; if (c == ':') { length = length * 60 + part; part = 0; } else if (isdigit((unsigned char)c)) part = part * 10 + (c - '0'); }
            // The length names the exact upload: the same song is there many times.
            if (id.size() != 11 || title.empty() || std::fabs(length - t.length) > 1.6) continue;
            const int alike = title == want ? 3 : contains(title, want) || contains(want, title) ? 2 : 0;
            // Popular songs are uploaded again and again under one name, cut a little differently: the channel that plays knows best.
            const std::string by = lyr::normalise(lyr::searchArtist(v["ownerText"]["runs"].at(0)["text"].str()));
            const double score = !alike ? 0 : alike + 2 * (!by.empty() && by == channel) - std::fabs(length - t.length) / 10;
            if (score > top) { top = score; best = id; }
        }
    return best;
}

// ---- captions ---------------------------------------------------------------
Lines parseCaptions(const std::string& body) {
    const Json reply = Json::parse(body);
    Lines out; size_t shout = 0, letters = 0;
    for (auto& e : reply["events"].items) {
        if (e["aAppend"].truth()) continue;
        const double at = e["tStartMs"].num() / 1000;
        std::string text; std::vector<Syllable> words;
        for (auto& s : e["segs"].items) {
            std::string w = s["utf8"].str();
            for (char& c : w) if (c == '\n') c = ' ';
            text += w;
            if (!trim(w).empty()) words.push_back({at + s["tOffsetMs"].num() / 1000, 0, w});
        }
        // [Music], (applause), notes and speaker marks are not sung.
        std::string clean; int depth = 0;
        for (size_t i = 0; i < text.size();) {
            const size_t from = i; const char32_t c = nextCode(text, i);
            if (c == '[' || c == '(') depth++;
            else if (c == ']' || c == ')') depth = std::max(0, depth - 1);
            else if (!depth && c != 0x266A && c != 0x266B && c != '>') clean.append(text, from, i - from);
        }
        clean = squash(clean);
        if (clean.empty() || clean == "-") continue;
        for (char c : clean) if (isalpha((unsigned char)c)) { letters++; shout += isupper((unsigned char)c) != 0; }
        LyricLine l; l.time = at; l.dur = e["dDurationMs"].num() / 1000; l.text = clean;
        if (words.size() > 1 && clean == squash(text)) l.words = words;
        if (!out.empty()) { auto& p = out.back(); if (p.text == l.text && l.time - p.time - p.dur < 0.1) { p.dur = l.time + l.dur - p.time; continue; } p.dur = std::min(p.dur, l.time - p.time); }
        out.push_back(std::move(l));
    }
    if (letters && shout * 10 > letters * 8) for (auto& l : out) { // a whole song in capitals
        l.text = lower(l.text); if (l.text[0] >= 'a' && l.text[0] <= 'z') l.text[0] -= 32;
        for (size_t i = 0; i + 1 < l.text.size(); i++) if (l.text[i] == 'i' && (i == 0 || l.text[i - 1] == ' ') && (l.text[i + 1] == ' ' || l.text[i + 1] == '\'')) l.text[i] = 'I';
        l.words.clear();
    }
    // Times of single words are only needed to line songs up; shown by line, captions look calm.
    return out;
}
static std::string helper() { // yt-dlp, if this computer has it
#ifdef _WIN32
    const char* name = "yt-dlp.exe"; const char mark = ';';
#else
    const char* name = "yt-dlp"; const char mark = ':';
#endif
    std::string dirs = SDL_getenv("PATH") ? SDL_getenv("PATH") : "";
#ifndef _WIN32 // apps started from the desktop get a short list
    dirs += ":/opt/homebrew/bin:/usr/local/bin";
    if (const char* home = SDL_getenv("HOME")) dirs += std::string(":") + home + "/.local/bin";
#endif
    std::istringstream in(dirs); std::error_code ec;
    for (std::string d; std::getline(in, d, mark);) if (!d.empty() && fs::exists(fs::path(d) / name, ec)) return (fs::path(d) / name).string();
    return {};
}
static std::string run(const std::vector<std::string>& args, double limit) {
    std::vector<const char*> a; for (auto& s : args) a.push_back(s.c_str()); a.push_back(nullptr);
    const SDL_PropertiesID p = SDL_CreateProperties();
    SDL_SetPointerProperty(p, SDL_PROP_PROCESS_CREATE_ARGS_POINTER, a.data());
    SDL_SetNumberProperty(p, SDL_PROP_PROCESS_CREATE_STDOUT_NUMBER, SDL_PROCESS_STDIO_APP);
    SDL_SetNumberProperty(p, SDL_PROP_PROCESS_CREATE_STDERR_NUMBER, SDL_PROCESS_STDIO_NULL);
#ifdef _WIN32
    SDL_SetBooleanProperty(p, SDL_PROP_PROCESS_CREATE_BACKGROUND_BOOLEAN, true); // no console window
#endif
    SDL_Process* child = SDL_CreateProcessWithProperties(p);
    SDL_DestroyProperties(p);
    if (!child) return {};
    std::string out; char b[16384];
    SDL_IOStream* io = SDL_GetProcessOutput(child);
    const double until = now() + limit;
    bool whole = false;
    while (io && now() < until && !net::stopping() && out.size() < (64u << 20)) {
        const size_t n = SDL_ReadIO(io, b, sizeof b);
        if (n) { out.append(b, n); continue; }
        if (SDL_GetIOStatus(io) != SDL_IO_STATUS_NOT_READY) { whole = true; break; }
        SDL_Delay(15);
    }
    if (!whole) SDL_KillProcess(child, true);
    SDL_DestroyProcess(child);
    return whole ? out : "";
}
// The song in its own language first: written captions, then the ones YouTube hears. When nothing says which
// language that is, a few are taken, and the words of the song decide.
struct Tracks { std::vector<std::string> urls; bool own = false; };
static Tracks captionUrls(const Json& v) {
    auto url = [](const Json& list) { for (auto& f : list.items) if (f["ext"].str() == "json3") return f["url"].str(); return std::string(); };
    const auto &written = v["subtitles"].fields, &heard = v["automatic_captions"].fields;
    std::string own = v["language"].str().substr(0, 2);
    const std::string first = v["shown_first"].str();
    for (auto& [k, f] : heard) if (own.empty() && k.ends_with("-orig")) own = k.substr(0, 2);
    for (auto& [k, f] : written) if (own.empty() && k.ends_with("-Latn")) own = k.substr(0, 2); // spelled out for people who cannot read it
    Tracks t;
    auto add = [&](const Json& f) { if (const auto u = url(f); !u.rfind("https://", 0) && t.urls.size() < 4 && std::find(t.urls.begin(), t.urls.end(), u) == t.urls.end()) t.urls.push_back(u); };
    if (!own.empty()) for (auto& [k, f] : written) if (k.rfind(own, 0) == 0) add(f);
    if (!own.empty() && t.urls.empty()) for (auto& [k, f] : heard) if (k == own + "-orig" || k == own) add(f);
    t.own = !t.urls.empty();
    if (t.own) return t;
    for (auto& [k, f] : written) if (k == first) add(f);
    for (const char* lang : {"en", "hi", "pa", "es", "ko", "ja"}) for (auto& [k, f] : written) if (k.rfind(lang, 0) == 0) add(f);
    for (auto& [k, f] : written) if (k != "live_chat") add(f);
    t.own = written.size() - written.count("live_chat") == 1;
    return t;
}

// Now and then YouTube does not answer; once more is enough.
static void ask(const std::string& what, const std::string& body, const char* has, std::function<MainFn(std::string)> done, bool again = true) {
    net::post("https://www.youtube.com/youtubei/v1/" + what + "?prettyPrint=false", body, 8000, [=](std::string b) -> MainFn {
        if (again && !Json::parse(b).has(has)) return [=] { ask(what, body, has, done, false); };
        return done(b);
    });
}
// YouTube's own list, in the shape yt-dlp gives it.
static Json listed(const std::string& body) {
    const Json reply = Json::parse(body);
    Json written, heard, out;
    const Json& list = reply["captions"]["playerCaptionsTracklistRenderer"];
    const Json& pick = list["audioTracks"].at(0)["defaultCaptionTrackIndex"];
    int index = -1;
    for (auto& t : list["captionTracks"].items) {
        index++;
        std::string url = t["baseUrl"].str(), lang = t["languageCode"].str();
        if (url.rfind("https://www.youtube.com/", 0) || lang.empty()) continue;
        if (const size_t at = url.find("&fmt="); at != std::string::npos) url.erase(at, url.find('&', at + 1) - at);
        Json f, one = Json::array(); f.set("ext", std::string("json3")); f.set("url", url + "&fmt=json3"); one.push(f);
        if (t["kind"].str() == "asr") { heard.set(lang + "-orig", one); continue; }
        if (written.has(lang)) lang += "-" + std::to_string(written.fields.size()); // two in one language
        written.set(lang, one);
        if (pick && int(pick.num()) == index) out.set("shown_first", lang);
    }
    out.set("subtitles", written); out.set("automatic_captions", heard);
    return out;
}

static void inspect(const std::string& id, std::function<void(Video)> done) {
    struct Both { Video v; int left = 2; };
    auto both = std::make_shared<Both>(); both->v.id = id;
    auto part = [both, done] { if (!--both->left) done(both->v); };
    // SponsorBlock: people mark where a video is not music. Only the start of a fingerprint of the video is sent.
    net::get("https://sponsor.ajay.app/api/skipSegments/" + updates::sha256(id).substr(0, 4) + "?category=music_offtopic", 6000, [=](std::string b) -> MainFn {
        std::vector<std::pair<double, double>> quiet;
        const Json reply = Json::parse(b);
        for (auto& v : reply.items) if (v["videoID"].str() == id) for (auto& s : v["segments"].items)
            if (const double from = s["segment"].at(0).num(), to = s["segment"].at(1).num(); to - from > 0.5) quiet.push_back({from, to});
        std::sort(quiet.begin(), quiet.end());
        for (size_t i = 1; i < quiet.size();) if (quiet[i].first <= quiet[i - 1].second) { quiet[i - 1].second = std::max(quiet[i - 1].second, quiet[i].second); quiet.erase(quiet.begin() + long(i)); } else i++;
        return [=] { both->v.quiet = quiet; part(); };
    });
    auto fetch = [=](const Tracks& t) {
        both->v.own = t.own; both->v.captions.resize(t.urls.size()); both->left += int(t.urls.size());
        for (size_t i = 0; i < t.urls.size(); i++) net::get(t.urls[i], 9000, [=](std::string b) -> MainFn { return [=, l = parseCaptions(b)] { both->v.captions[i] = l; part(); }; });
        part();
    };
    // YouTube lists a video's captions itself. Should that ever stop working, yt-dlp knows the way, if it is there.
    Json client, context, body;
    client.set("clientName", std::string("ANDROID")); client.set("clientVersion", std::string("20.10.38")); client.set("androidSdkVersion", 30.0); client.set("hl", std::string("en"));
    context.set("client", client); body.set("context", context); body.set("videoId", id);
    ask("player", body.dump(), "playabilityStatus", [=](std::string b) -> MainFn {
        return [=, t = captionUrls(listed(b)), replied = Json::parse(b).has("playabilityStatus")] {
            both->v.answered = replied;
            if (!t.urls.empty()) return fetch(t);
            net::work([=]() -> MainFn {
                Tracks found;
                if (const auto tool = helper(); !tool.empty())
                    found = captionUrls(Json::parse(run({tool, "--ignore-config", "--no-warnings", "--socket-timeout", "8", "--no-check-formats", "--ignore-no-formats-error", "--skip-download", "--extractor-args", "youtube:skip=hls,dash", "--dump-single-json", "https://www.youtube.com/watch?v=" + id}, 25)));
                return [=] { fetch(found); };
            });
        };
    });
}
void look(const TrackInfo& t, std::function<void(Video)> done) {
    if (const auto id = idOf(t.url); !id.empty()) return inspect(id, done);
    if (t.length <= 0) return done({});
    Json client, context, body;
    client.set("clientName", std::string("WEB")); client.set("clientVersion", std::string("2.20261201.00.00")); client.set("hl", std::string("en"));
    context.set("client", client); body.set("context", context); body.set("query", squash(t.title + " " + (contains(lower(t.title), lower(t.artist)) ? "" : t.artist)));
    ask("search", body.dump(), "contents", [=](std::string b) -> MainFn {
        const std::string id = pick(b, t);
        return [=, replied = !b.empty()] { if (id.empty()) { Video none; none.answered = replied; done(none); } else inspect(id, done); };
    });
}

// ---- lining up --------------------------------------------------------------
namespace {
struct Word { std::string text; double at; size_t line; };
bool unspaced(char32_t c) { return (c >= 0x3041 && c <= 0x30ff) || (c >= 0x3400 && c <= 0x9fff) || (c >= 0xf900 && c <= 0xfaff); }
bool unspaced(const std::string& s) { for (size_t i = 0; i < s.size();) if (unspaced(nextCode(s, i))) return true; return false; }
bool unspaced(const Lines& l) { return size_t(std::count_if(l.begin(), l.end(), [](auto& x) { return unspaced(x.text); })) * 3 > l.size(); }
std::vector<Word> wordsOf(const Lines& lines) {
    std::vector<Word> out;
    for (size_t i = 0; i < lines.size(); i++) {
        auto& l = lines[i];
        if (unspaced(l.text)) { // Japanese and Chinese are not written in words: each sign counts
            auto signs = [&](const std::string& text, double at, double dur) {
                std::vector<std::string> w;
                for (size_t k = 0; k < text.size();) { const size_t from = k; const char32_t c = nextCode(text, k); if (unspaced(c) || (c < 128 && isalnum(int(c)))) w.push_back(lower(text.substr(from, k - from))); }
                for (size_t k = 0; k < w.size(); k++) out.push_back({w[k], at + dur * double(k) / double(w.size()), i});
            };
            if (l.words.empty()) signs(l.text, l.time, l.dur > 0 ? l.dur : 3); else for (auto& x : l.words) signs(x.text, x.time, x.dur);
            continue;
        }
        std::vector<std::string> w; std::istringstream in(lyr::normalise(l.text));
        for (std::string s; in >> s;) w.push_back(s);
        const double dur = std::min(l.dur > 0 ? l.dur : 3.0, 0.6 * double(w.size()));
        for (size_t k = 0; k < w.size(); k++) out.push_back({w[k], l.words.size() == w.size() ? l.words[k].time : l.time + dur * double(k) / double(w.size()), i});
    }
    return out;
}
double middle(std::vector<double> v) { std::sort(v.begin(), v.end()); return v[v.size() / 2]; }
constexpr double kCut = -1e9;
void move(LyricLine& l, double d) { l.time += d; for (auto& w : l.words) w.time += d; for (auto& w : l.bgWords) w.time += d; }

void stretch(LyricLine& l, double k, double b) { l.time = l.time * k + b; l.dur *= k; for (auto* v : {&l.words, &l.bgWords}) for (auto& w : *v) { w.time = w.time * k + b; w.dur *= k; } }

// The longest run of words both share, in order, says how far each line has to move.
bool byCaptions(Lines& lines, const Lines& captions) {
    const auto a = wordsOf(lines), b = wordsOf(captions);
    if (a.size() < 12 || b.size() < 12 || a.size() > 3000 || b.size() > 3000) return false;
    const size_t w = b.size() + 1;
    std::vector<uint16_t> best((a.size() + 1) * w);
    for (size_t i = a.size(); i--;) for (size_t j = b.size(); j--;)
        best[i * w + j] = a[i].text == b[j].text ? uint16_t(best[(i + 1) * w + j + 1] + 1) : std::max(best[(i + 1) * w + j], best[i * w + j + 1]);
    std::vector<std::vector<double>> off(lines.size());
    for (size_t i = 0, j = 0; i < a.size() && j < b.size();)
        if (a[i].text == b[j].text) { off[a[i].line].push_back(b[j].at - a[i].at); i++; j++; }
        else if (best[(i + 1) * w + j] >= best[i * w + j + 1]) i++; else j++;
    struct Known { size_t line; double by; };
    std::vector<Known> known; std::vector<size_t> count(lines.size());
    for (auto& x : a) count[x.line]++;
    for (size_t i = 0; i < lines.size(); i++) if (off[i].size() >= 2 && off[i].size() * 2 >= count[i]) known.push_back({i, middle(off[i])});
    if (known.size() < 4 || known.size() * 5 < std::min(lines.size(), captions.size()) * 2) return false;
    // Captions are placed by hand and wobble. Lines that moved about as far moved together; one that
    // disagrees with both sides is a word matched in the wrong place.
    std::vector<Known> steady;
    for (size_t i = 0; i < known.size(); i++) {
        std::vector<double> near;
        for (size_t k = i < 2 ? 0 : i - 2; k < std::min(known.size(), i + 3); k++) near.push_back(known[k].by);
        size_t agree = 0; for (double d : near) agree += std::fabs(d - known[i].by) < 1.5;
        if (agree >= 2) steady.push_back(known[i]);
    }
    if (steady.empty()) return false;
    // A slowed or sped-up version moves away steadily instead of in jumps.
    std::vector<double> slopes;
    for (size_t i = 0; i < steady.size(); i++) for (size_t k = i + 1; k < steady.size(); k++)
        if (const double d = lines[steady[k].line].time - lines[steady[i].line].time; d > 20) slopes.push_back((steady[k].by - steady[i].by) / d);
    if (slopes.size() > 10) if (const double a = middle(slopes); std::fabs(a) > 0.012 && a > -0.4 && a < 0.7) {
        std::vector<double> rest, miss;
        for (auto& k : steady) rest.push_back(k.by - a * lines[k.line].time);
        const double b = middle(rest);
        for (double r : rest) miss.push_back(std::fabs(r - b));
        if (middle(miss) < 0.6) { for (auto& l : lines) stretch(l, 1 + a, b); return true; }
    }
    std::vector<double> by(lines.size(), 0); std::vector<bool> set(lines.size());
    for (size_t i = 0; i < steady.size();) {
        size_t e = i + 1; std::vector<double> group{steady[i].by};
        while (e < steady.size() && std::fabs(steady[e].by - middle(group)) < 1.5) group.push_back(steady[e++].by);
        const double d = middle(group);
        for (size_t l = steady[i].line; l <= steady[e - 1].line; l++) { by[l] = d; set[l] = true; }
        i = e;
    }
    double last = by[steady[0].line];
    for (size_t i = 0; i < lines.size(); i++) {
        if (set[i]) last = by[i];
        else { // nobody sings it here, and the next part comes earlier than it should: the video leaves it out
            size_t n = i; while (n < lines.size() && !set[n]) n++;
            const double here = lines[i].time + last;
            const bool shown = std::any_of(captions.begin(), captions.end(), [&](auto& c) { return std::fabs(c.time - here) < 1; });
            if (n < lines.size() && i > steady[0].line && by[n] < last - 2 && !(shown && here + 1 < lines[n].time + by[n])) { lines[i].time = kCut; continue; }
        }
        move(lines[i], last);
    }
    return true;
}
// How far each line is from where the captions hear it, for the lines that are recognised.
std::vector<double> gaps(const Lines& lines, const Lines& captions) {
    const bool signs = unspaced(lines) && unspaced(captions);
    auto spell = [&](const Lines& l) { if (signs) return wordsOf(l); auto w = wordsOf(lyr::romanised(l, true)); for (auto& x : w) x.text = lyr::bones(x.text); return w; };
    const auto a = spell(lines), b = spell(captions);
    if (a.empty() || b.empty() || a.size() > 3000 || b.size() > 3000) return {};
    const size_t w = b.size() + 1;
    std::vector<uint16_t> best((a.size() + 1) * w);
    for (size_t i = a.size(); i--;) for (size_t j = b.size(); j--;)
        best[i * w + j] = a[i].text == b[j].text ? uint16_t(best[(i + 1) * w + j + 1] + 1) : std::max(best[(i + 1) * w + j], best[i * w + j + 1]);
    std::vector<std::vector<double>> off(lines.size()); std::vector<size_t> count(lines.size());
    for (auto& x : a) count[x.line]++;
    for (size_t i = 0, j = 0; i < a.size() && j < b.size();)
        if (a[i].text == b[j].text) { off[a[i].line].push_back(b[j].at - a[i].at); i++; j++; }
        else if (best[(i + 1) * w + j] >= best[i * w + j + 1]) i++; else j++;
    std::vector<double> out;
    for (size_t i = 0; i < lines.size(); i++) if (off[i].size() >= 2 && off[i].size() * 2 >= count[i]) out.push_back(middle(off[i]));
    return out;
}
// A video that is cut differently moves whole verses by the same amount, or everything at one speed. Captions that
// heard wrongly scatter.
bool orderly(const std::vector<double>& by) {
    if (by.size() < 6) return false;
    std::vector<double> slopes;
    for (size_t i = 0; i < by.size(); i++) for (size_t k = i + 1; k < by.size(); k++) slopes.push_back((by[k] - by[i]) / double(k - i));
    auto tidy = [&](double slope) {
        size_t in = 0, runs = 0;
        for (size_t i = 0; i < by.size();) {
            std::vector<double> run{by[i]}; size_t e = i + 1;
            while (e < by.size() && std::fabs(by[e] - slope * double(e - i) - middle(run)) < 1) { run.push_back(by[e] - slope * double(e - i)); e++; }
            if (run.size() >= 4) { in += run.size(); runs++; }
            i = e;
        }
        return in * 10 >= by.size() * 8 && runs <= 5;
    };
    return tidy(0) || tidy(middle(slopes));
}
struct Miss { size_t known = 0; double by = 0, far = 0; }; // the middle distance, and the share of lines that are far away
Miss missed(const Lines& lines, const Lines& captions) {
    Miss m; auto g = gaps(lines, captions); m.known = g.size();
    if (g.empty()) return m;
    for (auto& d : g) { d = std::fabs(d); m.far += d > 1.2; }
    m.far /= double(g.size()); m.by = middle(g);
    return m;
}
// The captions in the song's own language. When YouTube does not say which those are, the ones with its words.
const Lines* sungIn(const Lines& lines, const Video& v) {
    if (v.captions.empty()) return nullptr;
    if (v.own) return &v.captions[0];
    const Lines* best = nullptr; size_t top = 0;
    for (auto& c : v.captions) if (const size_t n = c.empty() ? 0 : gaps(lines, c).size(); n > top && n >= std::max<size_t>(6, std::min(lines.size(), c.size()) / 3)) { top = n; best = &c; }
    return best;
}
// How much of what is heard has a line on screen while it is sung.
double covered(const Lines& lines, const Lines& captions) {
    size_t all = 0, hit = 0;
    for (auto& w : wordsOf(captions)) {
        all++;
        hit += std::any_of(lines.begin(), lines.end(), [&](auto& l) { return w.at > l.time - 1.5 && w.at < l.time + std::max(2.0, l.dur) + 1.5; });
    }
    return all ? double(hit) / double(all) : 0;
}
// A remix plays the parts of a song in its own order, and some of them twice. Each stretch of the captions looks for
// the lines it sounds like, wherever they stand in the song, and brings them along at its own speed.
bool byPieces(Lines& lines, const Lines& captions) {
    const bool signs = unspaced(lines) && unspaced(captions);
    auto spell = [&](const Lines& l) { if (signs) return wordsOf(l); auto w = wordsOf(lyr::romanised(l, true)); for (auto& x : w) x.text = lyr::bones(x.text); return w; };
    const auto a = spell(lines), b = spell(captions);
    if (a.size() < 24 || b.size() < 24 || a.size() > 1500 || b.size() > 1500) return false;
    struct Piece { size_t first, last; double k, start; };
    std::vector<Piece> pieces;
    std::function<void(size_t, size_t)> find = [&](size_t from, size_t to) {
        if (to - from < 10) return;
        const size_t w = to - from + 1;
        std::vector<int16_t> score((a.size() + 1) * w);
        int top = 0; size_t ei = 0, ej = 0;
        for (size_t i = 1; i <= a.size(); i++) for (size_t j = 1; j < w; j++) {
            const int s = std::max({0, score[(i - 1) * w + j - 1] + (a[i - 1].text == b[from + j - 1].text ? 3 : -2), score[(i - 1) * w + j] - 1, score[i * w + j - 1] - 1});
            score[i * w + j] = int16_t(s);
            if (s > top) { top = s; ei = i; ej = j; }
        }
        std::vector<std::pair<size_t, size_t>> pairs; size_t i = ei, j = ej;
        while (i && j && score[i * w + j] > 0) {
            const int s = score[i * w + j]; const bool same = a[i - 1].text == b[from + j - 1].text;
            if (s == score[(i - 1) * w + j - 1] + (same ? 3 : -2)) { if (same) pairs.push_back({i - 1, from + j - 1}); i--; j--; }
            else if (s == score[(i - 1) * w + j] - 1) i--; else j--;
        }
        if (pairs.size() < 10) return;
        std::reverse(pairs.begin(), pairs.end());
        // One speed and one start for the whole piece.
        std::vector<double> slope, rest, miss;
        for (size_t p = 0; p < pairs.size(); p++) for (size_t q = p + 1; q < pairs.size(); q++) if (const double d = a[pairs[q].first].at - a[pairs[p].first].at; d > 8) slope.push_back((b[pairs[q].second].at - b[pairs[p].second].at) / d);
        const double k = slope.size() < 10 ? 1 : middle(slope);
        for (auto& [x, y] : pairs) rest.push_back(b[y].at - k * a[x].at);
        const double start = middle(rest);
        for (double r : rest) miss.push_back(std::fabs(r - start));
        if (k > 0.6 && k < 1.7 && middle(miss) < 1.2) {
            std::map<size_t, size_t> count; for (auto& x : a) count[x.line]++;
            std::map<size_t, size_t> hit; for (auto& [x, y] : pairs) hit[a[x].line]++;
            const size_t first = a[pairs.front().first].line, last = a[pairs.back().first].line;
            const size_t lead = hit[first] * 3 < count[first], tail = hit[last] * 3 < count[last]; // the piece only brushes it
            if (first + lead + tail <= last) pieces.push_back({first + lead, last - tail, k, start});
        }
        const size_t lo = pairs.front().second, hi = pairs.back().second;
        find(from, lo); find(hi + 1, to);
    };
    find(0, b.size());
    std::sort(pieces.begin(), pieces.end(), [&](auto& x, auto& y) { return lines[x.first].time * x.k + x.start < lines[y.first].time * y.k + y.start; });
    // The lines around a piece were misheard, or are sung too freely to be recognised. They belong to it as long as
    // somebody is heard while they would be sung.
    auto begins = [&](const Piece& p, size_t l) { return lines[l].time * p.k + p.start; };
    auto sung = [&](const Piece& p, size_t l) { const double t = begins(p, l); return std::any_of(b.begin(), b.end(), [&](auto& w) { return w.at > t - 0.7 && w.at < t + std::clamp(lines[l].dur * p.k, 1.0, 6.0) + 0.7; }); };
    for (size_t i = 0; i < pieces.size(); i++) {
        auto& p = pieces[i];
        const double from = i ? begins(pieces[i - 1], pieces[i - 1].last) + 1 : -0.6, to = i + 1 < pieces.size() ? begins(pieces[i + 1], pieces[i + 1].first) - 1 : 1e9;
        size_t heardLines = 0, best = p.first;
        for (size_t l = p.first, n = 1; l-- > 0 && begins(p, l) >= from; n++) { heardLines += sung(p, l); if (sung(p, l) && heardLines * 2 >= n) best = l; }
        p.first = best; best = p.last; heardLines = 0;
        for (size_t l = p.last + 1, n = 1; l < lines.size() && begins(p, l) <= to; l++, n++) { heardLines += sung(p, l); if (sung(p, l) && heardLines * 2 >= n) best = l; }
        p.last = best;
    }
    Lines out;
    for (auto& p : pieces) for (size_t l = p.first; l <= p.last; l++) { LyricLine line = lines[l]; stretch(line, p.k, p.start); out.push_back(line); }
    if (out.size() < 8) return false;
    std::stable_sort(out.begin(), out.end(), [](auto& x, auto& y) { return x.time < y.time; });
    lines = std::move(out);
    return true;
}
// Translated captions share no words with the song, but they still appear when each line is sung.
bool byMoments(Lines& lines, const Lines& captions, double videoLength) {
    if (lines.size() < 10 || captions.size() < 10) return false;
    auto hits = [&](double d, double* off) {
        size_t n = 0; double sum = 0;
        for (auto& c : captions) {
            double near = 9; for (auto& l : lines) if (const double e = c.time - l.time - d; std::fabs(e) < std::fabs(near)) near = e;
            if (std::fabs(near) < 0.7) { n++; sum += near; }
        }
        if (off) *off = n ? sum / double(n) : 0;
        return n;
    };
    double best = 0; size_t top = hits(0, nullptr);
    for (size_t c = 0; c < std::min<size_t>(8, captions.size()); c++) for (auto& l : lines)
        if (const double d = captions[c].time - l.time; std::fabs(d) < videoLength / 2) if (const size_t n = hits(d, nullptr); n > top) { top = n; best = d; }
    if (top < 8 || top * 10 < captions.size() * 7) return false;
    double fine = 0; hits(best, &fine);
    for (auto& l : lines) move(l, best + fine);
    return true;
}
}
bool align(Lines& lines, double length, const Video& v, double videoLength, const std::string& name) {
    if (lines.empty()) return false;
    Lines moved = lines;
    bool ok = false;
    for (auto& c : v.captions) if (!ok) ok = byCaptions(moved, c);
    if (!ok && !v.captions.empty()) { // the same words in another script
        const Lines was = lyr::romanised(lines, true);
        for (auto& c : v.captions) if (Lines a = was; !ok && a.size() == lines.size() && byCaptions(a, lyr::romanised(c, true))) { for (size_t i = 0; i < a.size(); i++) if (a[i].time == kCut) moved[i].time = kCut; else move(moved[i], a[i].time - was[i].time); ok = true; }
    }
    // Only for what the plain way cannot do: it found nothing, or much of the singing is left without lines.
    if (const Lines* own = sungIn(lines, v)) {
        Lines plain = moved; std::erase_if(plain, [](auto& l) { return l.time == kCut; });
        const double had = ok ? covered(plain, *own) : 0;
        if (Lines p = lines; had < 0.7 && byPieces(p, *own))
            if (const double now = covered(p, *own); now > 0.6 && now > had + 0.2) { moved = std::move(p); ok = true; }
    }
    for (auto& c : v.captions) if (!ok) ok = byMoments(moved, c, videoLength);
    if (!ok && !v.quiet.empty() && length > 0) {
        double silent = 0; for (auto& [from, to] : v.quiet) silent += to - from;
        const double left = videoLength - silent - length; // what nobody marked
        if (left < -5 || left > 25) return false;
        for (auto& l : moved) { double d = 0; for (auto& [from, to] : v.quiet) if (from <= l.time + d + 0.3) d += to - from; move(l, d); }
        ok = true;
    }
    if (!ok && length > 0) { // nothing to listen to, but the name says how the speed changed
        const std::string n = lower(name); const double k = videoLength / length;
        const bool slow = contains(n, "slowed") || contains(n, "reverb"), fast = contains(n, "sped up") || contains(n, "nightcore") || contains(n, "speed up");
        if ((slow && k > 1.02 && k < 1.5) || (fast && k < 0.98 && k > 0.6)) { for (auto& l : moved) stretch(l, k, 0); ok = true; }
    }
    if (!ok) return false;
    std::erase_if(moved, [](auto& l) { return l.time < -0.6; }); // left out, or sung before the video begins
    for (auto& l : moved) if (l.time < 0) move(l, -l.time);
    if (moved.empty()) return false;
    for (size_t i = 1; i < moved.size(); i++) if (moved[i].time < moved[i - 1].time - 0.05) return false;
    while (!moved.empty() && moved.back().time > videoLength) moved.pop_back(); // the video fades out early
    if (moved.size() * 3 < lines.size()) return false;
    for (size_t i = 0; i + 1 < moved.size(); i++) if (moved[i].words.empty() && moved[i].dur > 0) moved[i].dur = std::min(moved[i].dur, std::max(0.2, moved[i + 1].time - moved[i].time));
    lines = std::move(moved);
    return true;
}
bool correct(Lines& lines, double length, const Video& v, double videoLength) {
    const Lines* own = lines.size() < 6 ? nullptr : sungIn(lines, v);
    if (!own) return false;
    const Lines heard = *own;
    Video only = v; only.captions = {heard}; only.own = true; // translations have no say
    const size_t enough = std::max<size_t>(6, std::min(lines.size(), heard.size()) / 3);
    const Miss was = missed(lines, heard); const double had = covered(lines, heard);
    const bool off = was.known >= enough && (was.by > 1.2 || was.far > 0.35), scattered = was.known < enough && had < 0.6;
    if (!off && !scattered) return false;
    Lines best; double top = 0;
    auto weigh = [&](Lines& l, size_t need) {
        std::erase_if(l, [&](auto& x) { return x.time < -0.6 || x.time > videoLength; });
        for (auto& x : l) if (x.time < 0) move(x, -x.time);
        if (l.size() < 6) return;
        const Miss is = missed(l, heard);
        // Captions mishear. Whatever is not plainly better stays as it was.
        if (is.known < std::max(enough, need) || is.by > 0.7 || is.far > 0.15 || is.far > was.far * 0.5 || covered(l, heard) < had - 0.03) return;
        if (const double score = double(is.known) * (1 - is.far); score > top * 1.05) { top = score; best = l; }
    };
    if (off && orderly(gaps(lines, heard))) if (Lines l = lines; align(l, length, only, videoLength, "")) weigh(l, l.size() < lines.size() * 9 / 10 ? l.size() * 2 / 3 : 0);
    if (Lines l = lines; byPieces(l, heard)) weigh(l, l.size() / 2);
    if (best.empty()) return false;
    for (size_t i = 0; i + 1 < best.size(); i++) if (best[i].words.empty() && best[i].dur > 0) best[i].dur = std::min(best[i].dur, std::max(0.2, best[i + 1].time - best[i].time));
    lines = std::move(best);
    return true;
}
}
