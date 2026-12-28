// Finds, caches and decodes covers. The renderer only ever sees finished pixels.
#pragma once
#include "lyrics.hpp"
#include "net.hpp"
#include "util.hpp"
#include <array>
#include <memory>

struct Image { int w = 0, h = 0; std::vector<uint8_t> px; bool wide = false; }; // RGBA, straight
constexpr int kThumb = 72;
using Thumb = std::vector<uint8_t>;                          // kThumb² RGBA, blurred

struct Cover {
    std::shared_ptr<Image> image;
    Thumb thumb;
    Vec4 accent{0.95f, 0.42f, 0.36f, 1};
    std::string path;
    bool card = false;                                       // only a tiny picture was available
};

class ArtStore {
public:
    std::string key;
    std::shared_ptr<Cover> cover;      // null while looking
    bool looking = false;
    std::string video;                 // local clip for an animated cover
    int revision = 0;
    std::function<void()> changed;
    void track(const TrackInfo& t, const std::string& playerArt);
    void setPixels(int px);            // on-screen cover size in device pixels
    void setLargest(int px);           // cover size on the sharpest connected display
    void recheck();                    // the wanted quality changed
    void release();                    // drop decoded pixels while hidden
    void tick();
    bool settled() const { return !searching && !asking && !looking && !held; }
private:
    TrackInfo info;
    std::string playerArt, file;
    int request = 0, pixels = 560, askedPixels = 560, largest = 0;
    double askedAt = 0;
    int tier();                        // download size that stays sharp on every display
    double since = 0;
    bool searching = false;
    bool sure = false;                 // a sharp cover is loading; the player's small one must not replace it
    std::string older;                 // saved before covers were matched by eye; better than nothing
    int tries = 0;
    struct Find { std::string small, url; int score = 0; };
    void choose(int req, std::vector<Find> found);
    void fetchCover(int req, const std::string& url);
    bool asking = false;               // the animated version is still being looked up
    std::shared_ptr<Cover> held;       // a still cover waiting for that answer
    void present();
    void remember(const char* field, const class Json& value);
    void later(); int motionTries = 0; double motionAt = 0;
    void forget(const char* field);
    void setVideo(int req, const std::string& path);
    void useFile(int req, const std::string& path, bool keep);
    void fallback(int req);
    void search(int req, size_t round = 0);
    void searchWide(int req);          // YouTube Music
    void searchMore(int req);
    void motion(int req, const std::string& known);
    void motionOnline(int req, size_t round = 0);
    void motionPage(int req, std::vector<std::string> pages, size_t i);
    void motionClip(int req, const std::string& list);
    void decode(int req);
};

Thumb blurThumb(const uint8_t* rgba, int w, int h, int stride);
Vec4 accentOf(const Thumb& t);
std::shared_ptr<Image> decodeImage(const std::string& bytes, int maxSide);
void knownWidely(const TrackInfo& t, std::function<MainFn(TrackInfo)> done); // the song as YouTube Music lists it, or an empty title
void coverReport(const TrackInfo& t, const std::string& body, size_t round);
Thumb lastThumb();                     // colours of the last song, or the built-in set
void trimCache(bool all);
