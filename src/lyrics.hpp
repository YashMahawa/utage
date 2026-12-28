#pragma once
#include <algorithm>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <vector>

struct Syllable { double time = 0, dur = 0; std::string text; };
struct LyricLine {
    double time = 0, dur = 0;          // seconds once loaded
    std::string text;
    std::vector<Syllable> words;
    bool end = false;                  // the answering singer
    std::string bg;
    std::vector<Syllable> bgWords;
};
using Lines = std::vector<LyricLine>;

struct LyricSource {
    std::string id, name;
    bool words = false;
    double length = 0, lastEnd = 0;
    int rank = 0;
    size_t skip = 0;                   // title and credit lines before the singing
    bool fitted = false;               // moved to where the video's captions hear it
    bool wrong = false;                // another song, judging by the other sources
    Lines lines;                       // original script, seconds
    Lines tuned;                       // the same words moved to where the other sources agree they are sung
};
struct TrackInfo { std::string title, artist, album, url; double length = 0; };

namespace lyr {
// Parsers take provider text and return lines in milliseconds.
Lines parseTtml(const std::string& s, double* length = nullptr);
Lines parseLrc(const std::string& s);
Lines parseQrc(const std::string& s);
Lines parseKpoe(const std::string& json, double* length = nullptr);
Lines parseMusixmatch(const std::string& json);
bool hasWords(const Lines& l);
bool hasTiming(const Lines& l);
std::string searchTitle(std::string s);
std::string searchArtist(std::string s);
std::string normalise(const std::string& s);
Lines romanised(Lines lines, bool hindi);
std::string bones(const std::string& word); // a word without what spellings disagree about
void inspect(std::vector<LyricSource>& sources, const std::string& title, const std::string& artist);
void tune(std::vector<LyricSource>& sources); // fills tuned where word timings are off and can be put right; slow, off the main thread
}

// Races every enabled service and keeps the best answer for the current track.
class LyricStore {
public:
    std::vector<LyricSource> sources;  // best first
    std::string selected, key;
    bool pinned = false, loading = false;
    Lines lines;                       // what is on screen
    int revision = 0;
    std::function<void()> changed;
    std::string onScreen;              // the source `lines` came from
    std::function<bool(const LyricSource&)> held; // the reader set its timing by hand, on top of what it is now

    void track(const TrackInfo& t);
    void select(const std::string& id, bool byUser);
    void automatic();
    void reload();                     // same track, new language settings
    void retimed();                    // "Fix word timing" was switched
    void refetch();
    const LyricSource* current() const;
    bool settled() const { return pending.empty() && !loading && !watching && !tuning; }
    std::string knownAs() const { return album.title.empty() ? "" : album.title + " / " + album.artist; }

private:
    TrackInfo info, album;             // as the player names it, and as the catalogue does once it is recognised
    bool recognised = false, timed = false, watching = false, checked = false; // checked: compared with the video's captions, now or before
    bool asked = false, plain = false, led = false; // led: asked under the first artist alone; the services were asked at all; asked under the player's own name after the catalogue's
    std::string titled;                // the title untouched: its brackets tell where the song's name ends
    TrackInfo named() const { TrackInfo t = info; t.title = titled; return t; }
    int request = 0, tuning = 0, showing = 0;
    std::set<std::string> pending;
    size_t shownSkip = 0;
    double shownAt = 0, startedAt = 0, queried = 0;
    bool grace = false;
    void fetch();
    void get(int req, const std::string& id, const std::string& url, int timeout, std::function<Lines(const std::string&, double&)> parse);
    void settle(int req, const std::string& id, Lines lines, double length);
    void lyricsPlus(int req, size_t host);
    void begin();                      // a new search, by the song's own name when the title is a video's
    void unanswered(int req);          // every service has replied: try harder if nothing fits
    void recognise(int req, size_t round);
    void watchVideo(int req, bool fits = false); // follow the cuts of a music video; fits: only make sure
    void reconsider();
    bool byHand() const { return held && std::any_of(sources.begin(), sources.end(), held); }
    bool drifted(const LyricSource& s) const;
    void show(const LyricSource& s);
    size_t skipOf(const LyricSource& s) const;
    void tune();
    void inspect();                    // compares the sources with each other
    void save();
    bool restore();
    void clear();
    friend void lyricTick(LyricStore&);
};
void lyricTick(LyricStore& s);         // lets the grace period expire
void tuneReport(int n, char** files);
void captionReport(const char* title, const char* artist, double length, const char* file);
