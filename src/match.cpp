#include "match.hpp"
#include "net.hpp"
#include "util.hpp"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <memory>
#include <SDL3/SDL_locale.h>
#include <SDL3/SDL_stdinc.h>

namespace match {
// What a player calls a song, read every way it can be meant. Music apps name title and artist; a video
// is "Artist - Song | Film | Label (Official Video)" on the channel of a label.
static std::vector<std::string> cut(const std::string& s, std::initializer_list<const char*> marks) {
    std::vector<std::string> out; size_t from = 0;
    for (;;) {
        size_t at = s.npos, skip = 0;
        for (const char* m : marks) if (const size_t p = s.find(m, from); p < at) { at = p; skip = strlen(m); }
        if (auto t = trim(s.substr(from, at == s.npos ? s.npos : at - from)); !t.empty()) out.push_back(t);
        if (at == s.npos) return out;
        from = at + skip;
    }
}
static std::vector<std::string> names(const std::string& artist) { return cut(artist, {", ", " & ", " and ", " And ", " feat. ", " feat ", " ft. ", " Feat. ", " x ", " X ", " with ", ";", " / "}); }
static bool words(const std::string& all, const std::string& some) { return !some.empty() && contains(" " + all + " ", " " + some + " "); }
// "ANIMAL OFFICIAL PLAYLIST | RANBIR KAPOOR | T-Series" uploaded the song; nobody of that name sings it.
static bool uploader(const std::string& artist) {
    if (contains(artist, "|")) return true;
    std::string a = artist; for (char& c : a) if (strchr("()[]:", c)) c = ' '; // "(Official Playlist)" counts too
    a = lyr::normalise(a);
    for (const char* w : {"official", "playlist", "music", "records", "series", "entertainment", "films", "movies", "songs", "lyrics", "lyrical", "lofi", "lo fi", "label", "labels", "channel", "studios", "productions"}) if (words(a, w)) return true;
    return false;
}
// "… | Official Video | @Badshah @Samay Raina #hiphop": people may have several names, so a tag runs to the next mark.
std::string untagged(const std::string& title) {
    std::string s = title;
    for (size_t from = 1, a; (a = s.find_first_of("@#", from)) != s.npos;) {
        if (s[a - 1] != ' ' || a + 1 >= s.size() || s[a + 1] == ' ' || isdigit(static_cast<unsigned char>(s[a + 1]))) { from = a + 1; continue; } // C# and #1 are names
        const size_t b = s[a] == '#' ? s.find_first_of(" |", a) : s.find_first_of("|([", a);
        s.erase(a, b == s.npos ? b : b - a); from = std::max<size_t>(1, a);
    }
    s = trim(s); while (!s.empty() && (s.back() == '|' || s.back() == ' ')) s.pop_back();
    return s.empty() ? title : s;
}
// "ANIMAL:Pehle Bhi Main(Full Video) | …" is a film and its song. Outside the names of videos such a colon belongs to the word.
static std::string spaced(std::string s) {
    const std::string low = lower(s);
    if (!contains(s, "|") && !contains(low, "video") && !contains(low, "audio") && !contains(low, "lyric")) return s;
    for (size_t p = 0; (p = s.find(':', p)) != s.npos; p++) {
        size_t n = 0; while (n < p && s[p - n - 1] != ' ' && !isdigit(static_cast<unsigned char>(s[p - n - 1])) && s[p - n - 1] != '|') n++;
        if (n > 2 && p + 1 < s.size() && s[p + 1] != ' ' && s[p + 1] != '/' && !isdigit(static_cast<unsigned char>(s[p + 1]))) s.insert(p + 1, " ");
    }
    return s;
}
// The words around a song in the name of a video.
static std::string bare(std::string s) {
    for (size_t a; (a = s.find_first_of("([")) != s.npos;) { const size_t b = s.find(s[a] == '(' ? ')' : ']', a); s = trim(s.substr(0, a)) + (b == s.npos ? "" : " " + trim(s.substr(b + 1))); }
    static const char* tails[] = {"official", "video", "music", "lyric", "lyrics", "lyrical", "audio", "full", "song", "hd", "uhd", "hdr", "hq", "4k", "8k", "5k", "2k", "1080p", "1440p", "2160p", "4320p", "720p", "60fps", "ultra", "remastered", "version", "new", "latest", "lofi", "lo-fi", "slowed", "slowed+reverb", "reverb", "reverbed", "+", "&", "sped-up", "nightcore", "remix", "8d", "flip", "mashup", "jukebox", "bass", "boosted", "karaoke", "status", "visualizer", "visualiser", "mv", "m/v"};
    for (bool again = true; again;) {
        again = false; s = trim(s);
        const size_t sp = s.rfind(' ');
        if (sp == s.npos) break;
        const std::string last = lower(s.substr(sp + 1));
        for (auto t : tails) if (last == t) { s.resize(sp); again = true; break; }
    }
    if (lower(s).ends_with(" sped up")) s.resize(s.size() - 8);
    if (s.size() > 2 && (s.front() == '"' || s.front() == '\'') && s.back() == s.front()) s = s.substr(1, s.size() - 2);
    if (const size_t f = lower(s).find(" ft. "); f != s.npos) s.resize(f);
    if (const size_t f = lower(s).find(" feat"); f != s.npos) s.resize(f);
    return trim(s);
}
// Shops to ask after the American one: the reader's own, then those with the most songs found nowhere else.
static const std::vector<std::string>& shops() {
    static const std::vector<std::string> list = [] {
        std::vector<std::string> l;
        auto add = [&](const std::string& c) { if (c.size() == 2 && c != "us" && std::find(l.begin(), l.end(), c) == l.end()) l.push_back(c); };
        int n = 0;
        if (SDL_Locale** all = SDL_GetPreferredLocales(&n)) { for (int i = 0; i < n && l.empty(); i++) if (all[i]->country) add(lower(all[i]->country)); SDL_free(all); }
        add("in"); add("jp");
        return l;
    }();
    return list;
}
Reading read(const TrackInfo& given, size_t round) {
    Reading r;
    TrackInfo t = given; t.title = spaced(untagged(t.title));
    const std::string title = lyr::searchTitle(t.title), artist = lyr::searchArtist(t.artist);
    r.exact = lower(trim(t.title)); r.length = t.length; r.album = lyr::normalise(t.album); r.artist = lyr::normalise(artist);
    r.all = lyr::normalise(t.artist + " " + artist) + " " + lyr::normalise(title) + " " + r.album;
    auto add = [](std::vector<std::string>& v, const std::string& x) { if (!x.empty() && std::find(v.begin(), v.end(), x) == v.end()) v.push_back(x); };
    add(r.titles, lyr::normalise(title));
    r.channel = uploader(artist);
    const auto who = names(artist);
    const bool pipes = contains(artist, "|"); // a list of names only confuses a search
    add(r.queries, pipes ? title : artist + " " + title);
    if (r.channel) {
        add(r.queries, title);
        // "Yeh Jawaani Hai Deewani (Official Playlist): Ranbir Kapoor, …" starts with the film.
        if (const size_t p = artist.find_first_of("(|:"); p != artist.npos && p > 2) if (const auto film = bare(artist.substr(0, p)); film.size() > 2) add(r.queries, title + " " + film);
    }
    else if (who.size() > 1) add(r.queries, who[0] + " " + title); // "A, B, C & D" often finds nothing where "A" alone does
    const std::initializer_list<const char*> marks = {" - ", " – ", " — ", " | ", " // ", " ॥ ", " ‖ ", "|", ": "};
    auto parts = cut(title, marks);
    std::vector<std::string> heads; // "LOVER (Official Music Video) Intense" is LOVER
    for (auto& p : cut(t.title, marks)) if (const size_t b = p.find_first_of("(["); b != p.npos && b > 1) if (auto h = bare(p.substr(0, b)); h != bare(p)) heads.push_back(h);
    for (auto& p : parts) p = bare(p);
    // Somebody 'Song' Official MV
    for (auto [open, close] : {std::pair{"「", "」"}, {"『", "』"}, {"“", "”"}, {" ‘", "’ "}, {" \"", "\" "}, {" '", "' "}}) {
        const std::string all = " " + title + " "; const size_t a = all.find(open), b = a == all.npos ? a : all.find(close, a + strlen(open));
        if (b == all.npos) continue;
        const std::string inside = trim(all.substr(a + strlen(open), b - a - strlen(open))), before = trim(all.substr(0, a));
        if (inside.empty() || before.empty()) continue;
        parts.insert(parts.begin(), {lyr::normalise(before), inside}); break;
    }
    for (auto& p : parts) if (p.size() > 1) add(r.titles, lyr::normalise(p));
    for (auto& h : heads) { add(r.titles, lyr::normalise(h)); add(r.queries, artist + " " + h); }
    // "RAFTAAR X BADSHAH - BAAWE" on Raftaar's channel: all of the first part are singers.
    const auto singers = parts.size() > 1 ? names(parts[0]) : std::vector<std::string>();
    const bool sung = singers.size() > 1 && !r.artist.empty() && std::any_of(singers.begin(), singers.end(), [&](auto& n) { return lyr::normalise(n) == r.artist; });
    if (sung) r.queries.insert(r.queries.begin() + 1, artist + " " + parts[1]);
    if (parts.size() > 1) { add(r.queries, parts[0] + " " + parts[1]); add(r.queries, parts[0] + " " + (who.empty() ? "" : who[0])); add(r.queries, parts[0]); }
    else if (!parts.empty() && parts[0] != title) add(r.queries, artist + " " + parts[0]);
    auto ask = [&](const std::string& q, const std::string& shop) { r.asks.push_back((shop.empty() ? "" : "country=" + shop + "&") + "term=" + net::escape(q)); };
    for (auto& q : r.queries) ask(q, "");
    r.plainest = sung ? artist + " " + parts[1] : parts.size() > 1 ? parts[0] + " " + parts[1] : r.channel ? title : r.queries[who.size() > 1 ? 1 : 0];
    for (auto& s : shops()) ask(r.plainest, s);
    r.loose = round >= r.asks.size(); // decided here: callbacks copy the reading before the search starts
    for (size_t i = 0; i < std::min<size_t>(3, r.queries.size()); i++) ask(r.queries[i], "");
    return r;
}
// How well a catalogue entry fits, or 0. A wrong cover is worse than a small one: the title has to be
// one of the readings and someone who made the song has to be named. The length only ranks, because
// videos and other uploads run a little, or a lot, longer than the album's version.
int fit(const Reading& r, const std::string& track, const std::string& by, const std::string& on, double length) {
    const std::string t = lyr::normalise(lyr::searchTitle(track)), a = lyr::normalise(by), al = lyr::normalise(on);
    auto at = std::find(r.titles.begin(), r.titles.end(), t);
    if (t.empty() || a.empty()) return 0;
    // Uploads shorten names or run them together; two words in common and the right artist are enough.
    const bool loose = at == r.titles.end();
    if (loose && r.loose && r.length > 0) at = std::find_if(r.titles.begin(), r.titles.end(), [&](auto& x) { return (contains(x, " ") && words(t, x)) || (contains(t, " ") && words(x, t)); });
    // Paaro is also Paro, when the same singer sings it.
    auto plain = [](const std::string& s) { std::string o; for (char c : s) if (o.empty() || o.back() != c) o += c; return o; };
    const bool alike = at == r.titles.end() && t.size() > 3;
    if (alike) at = std::find_if(r.titles.begin(), r.titles.end(), [&](auto& x) { return plain(x) == plain(t); });
    if (at == r.titles.end()) return 0;
    // The song's own name does not count as naming its artist.
    std::string rest = " " + r.all + " ";
    if (const size_t p = rest.find(" " + t + " "); p != rest.npos) rest.erase(p, t.size() + 1);
    bool known = !r.artist.empty() && (contains(a, r.artist) || contains(r.artist, a));
    // AR Rahman is A.R. Rahman.
    auto tight = [](std::string s) { std::erase(s, ' '); return s; };
    const std::string close = tight(rest);
    for (auto& n : names(by)) { const auto one = lyr::normalise(n); known = known || words(rest, one) || (one.size() > 6 && one.find(' ') <= 2 && contains(close, tight(one))); }
    // An uploader does not name the singer. Then the film or album named beside the song has to do, or a
    // title that is not a common word and names nobody else, and what is short or common only together with the same length.
    const double apart = r.length > 0 && length > 0 ? std::fabs(length - r.length) : 1e9;
    const bool vouched = !known && r.channel && !loose && ((al.size() > 2 && words(rest, al) && ((al.size() > 7 && contains(al, " ")) || apart < 8)) // a film's full name is no coincidence, and its videos are often cut short
             || (r.titles.size() == 1 && apart < (contains(t, " ") ? 3.5 : t.size() > 5 ? 1.8 : 0)));
    if (!known && !vouched) return 0;
    int score = 40 - 12 * alike - 10 * (loose && !alike) - 12 * vouched + (vouched && al.size() > 2 && words(rest, al) ? 6 : 0) + (a == r.artist ? 5 : 0) + (lower(trim(track)) == r.exact ? 12 : 0) - 3 * int(at - r.titles.begin())
        + (!r.album.empty() && al == r.album ? 10 : !r.album.empty() && !al.empty() && (contains(al, r.album) || contains(r.album, al)) ? 5 : 0);
    const std::string low = lower(track + " " + on);
    for (const char* other : {" mix", "version", "versión", "edit", "live", "remix", "acoustic", "karaoke", "instrumental", "slowed", "sped up", "tribute", "cover", "lofi", "lo-fi", "8-bit", "lullaby", "encore", "reprise", "unplugged", "flute"})
        if (contains(low, other) && !contains(r.exact, other) && !contains(r.album, other)) { score -= 12; break; }
    if (r.length > 0 && length > 0) { const double d = std::fabs(length - r.length); score += d < 4 ? 4 : d < 12 ? 2 : -std::min(8, int(d / 12)); if (r.titles.size() > 1 && r.length > length * 2) score -= 20; } // a remix is made from the full song, not from its short version
    return std::max(1, score);
}
size_t rounds(const Reading& r) { return r.asks.size(); }
std::string lead(const std::string& artist) { const auto all = names(artist); return all.size() > 1 ? all[0] : ""; }
void search(const Reading& r, size_t round, BodyFn fn) {
    struct Reply { std::string query, body; bool done = false; std::vector<BodyFn> waiting; };
    static std::vector<std::shared_ptr<Reply>> recent;
    const std::string& query = r.asks[round];
    auto give = [](BodyFn fn, const std::string& body) { net::work([fn = std::move(fn), body]() -> MainFn { return fn(body); }); };
    for (auto& p : recent) if (p->query == query) { if (p->done) give(std::move(fn), p->body); else p->waiting.push_back(std::move(fn)); return; }
    auto p = std::make_shared<Reply>(); p->query = query; p->waiting.push_back(std::move(fn));
    recent.push_back(p);
    if (recent.size() > 24) recent.erase(recent.begin());
    net::get("https://itunes.apple.com/search?entity=song&limit=25&" + query, 6000, [=](std::string body) -> MainFn {
        return [=] {
            p->done = true; p->body = body;
            for (auto& w : p->waiting) give(std::move(w), body);
            p->waiting.clear();
            if (body.empty()) std::erase(recent, p); // no answer is not an answer
        };
    });
}
}
