// The immersive view. The settings window draws a second, smaller one.
#pragma once
#include "app.hpp"
#include "lyricview.hpp"
#include <map>

struct Hot { // one interactive thing: pointer state plus springs
    Rect r;
    bool over = false, down = false, on = true;
    Spring hover, press;
};

class VideoClip;

constexpr float kCover = 610;            // cover side on a 1920 x 1080 screen
class Scene {
public:
    Scene(Gfx& g, Text& t, bool preview);
    ~Scene();
    std::function<void()> exit, settings;
    bool preview;
    bool pointerHidden = false, wantsHand = false;

    bool showIdle = false;               // settings preview of the idle scene
    void setDemo(bool on);
    void open(); void reopen();                         // starts the entrance
    void close();
    bool closed() const;                 // exit finished
    void fluidAgain(float w, float h) { look.vignette = 0; gfx.fluid(look, w, h, 10); } // same colours, another shape
    void draw(float w, float h);         // logical size
    void move(float x, float y);
    void leave() { move(-1e6f, -1e6f); }
    void button(bool down);
    void wheel(float dx, float dy);
    bool key(int sdlKey, bool alt);      // true when used
    void activity();
    bool still() const;                  // only the slow backdrop is moving
    void adopt(const Scene& o, double at); // share another scene's pictures, hold one moment
    void loseGpu();                      // textures must be uploaded again
    void invalidate() { lyricView.invalidate(); }

private:
    FluidLook look;
    Gfx& gfx; Text& text;
    LyricView lyricView;
    std::map<std::string, Hot> hots;
    float W = 1920, H = 1080, U = 1, mx = -1e6f, my = -1e6f;
    bool pressed = false, active = false;
    std::string grabbed;
    Spring platter; float spin = 0;
    int way = 1; bool softWay = false;        // the transition in progress
    double wayAt = -1; bool wayLeaves = false;
    int chooseWay(int option);
    float wayProgress();
    Anim enter{0}, chrome{1}, idleA{0}, meta{1}, playing{0};
    double lastMove = 0, swapAt = -1, titleAt = 0;
    int seenTrack = -1, seenLyrics = -1, seenArt = -1;
    std::string title, artist, nextTitle, nextArtist;
    // cover and colours
    int coverSlot = 0, thumbSlot = 0;
    Anim coverMix{1}, thumbMix{0}, coverIn{1}, breathe{1}, coverAlpha{0};
    bool haveCover = false, haveThumb = false, thumbWaiting = false;
    Thumb nextThumb;
    double fluidT; Anim flowSpeed{1.6f};
    double lastDraw = 0;
    // progress bar
    Spring barThick, barThumb, bubbleX, bubble, fill, stretch;
    float drag = -1; bool fillReady = false;
    float volumeDrag = -1; double volumeSent = 0;
    float glowPulse = 0;
    // transport
    Spring morph{1}, skipNext, skipPrev; double nextAt = -9, prevAt = -9;
    Spring deckLight, deckLift; float lightX = 0, lightY = 0;
    // menus
    std::string menu; Spring menuA; std::string menuShown; Spring menuRow; float menuScroll = 0; Rect menuRect;
    // idle clock
    std::string clockText, clockOld; Anim clockSwap{1};
    std::shared_ptr<bool> alive = std::make_shared<bool>(true);
    std::shared_ptr<Cover> shownArt; double coverDue = -1, coverLost = -10;
    void openClip(const std::string& path);
    std::shared_ptr<VideoClip> clip; std::string clipPath, clipAsked; double thumbAt = 0; bool clipLive = false;

    bool demo = false; double demoStart = 0; mutable Player demoPlayer, lastPlayer; double lastPos = 0; Lines demoLines;
    double volumeWant = 0, volumeAt = -10; Spring volumeLift; float refreshTurn = 1;
    void nudgeVolume(double by);
public:
    bool moving() const { return clipLive; }
    bool opaque() const { return active && enter.at() >= 0.999f && (S.backdrop < 1.5f || gfx.hasDesktop); }
    static void setDesktop(std::vector<uint8_t> rgba, int w, int h); // kept in memory only, for the see-through style
    static bool hasDesktop();
    void showWay(int way, bool leaving);     // preview: play one transition out and back in
    float lyricOffset() const { return lyricView.travel(); }
    int swaps = 0;                           // cover changes drawn so far, for the status report
    void showBreak() { lyricView.peekBreak(); }
private:
    Player& pl() const; bool isIdle() const; double pos() const; void togglePlay();
    Hot& hot(const std::string& id, Rect r, bool enabled = true);
    void sync();
    void backdrop(float in);
    void coverArt(Rect r, float alpha);
    void deck(Rect r, float alpha);
    void progressBar(Rect r, float alpha);
    void transport(Rect r, float alpha, bool compact = false);
    void topBar(float alpha);
    void drawMenu();
    void idleScene(float alpha);
    void act(const std::string& id);
    void openMenu(const std::string& name);
    void menuPanel(const Rect& to, float a);
    void lyricMenu(const Rect& r, float a);
    void playerMenu(const Rect& r, float a);
    void ruler(const Rect& r, float a);
    void equaliser(float cx, float cy, float size, float alpha, bool on);
    void running(const std::string& s, const Style& st, float x, float y, float w, float align, Vec4 c);
    void dock(Rect r, float alpha);
    void skeleton(Rect pane, float alpha);
    Rect menuFrom, cluster, playerPill; Spring blob, blobA, centre, autoKnob, rulerX; float rulerGrab = 0, rulerStart = 0, menuH = 0; double wordlessAt = -1;
    double freeze = -1; int coverTrack = -1, coverDir = 0; bool centreReady = false; Spring dockA;
    float barValue(float x, const Rect& r) const { return clampf((x - r.x) / std::max(1.f, r.w), 0, 1); }
    Rect barRect, volumeRect;
};
