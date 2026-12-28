// The lyric column: Caelestia's karaoke motion on the Utage renderer.
#pragma once
#include "lyrics.hpp"
#include "text.hpp"

class LyricView {
public:
    LyricView(Gfx& g, Text& t) : gfx(g), text(t) {}
    std::function<void(double)> seek;
    float cover = 0;                         // height hidden at the bottom by other controls
    void setLines(const Lines& l);
    float travel() const { return columnY() + (boxes.empty() ? 0 : boxes[size_t(std::clamp(focus, 0, int(boxes.size()) - 1))].lag.x); }
    void peekBreak() { if (Clock::t > peekUntil) peekFrom = Clock::t; peekUntil = peekFrom + 4.2 * (std::floor((Clock::t - peekFrom) / 4.2) + 2) - 0.05; }
    void arrive();                           // play the entrance again
    void invalidate() { stale = true; }      // fonts or sizes changed
    void update(Rect pane, double position, bool active, bool instant);
    void draw(float alpha);
    bool wheel(float dy);
    void hover(float x, float y) { mx = x; my = y; }
    bool click(float x, float y);
    bool hoveringLine() const { return hovered >= 0; }
    bool ready() const { return !boxes.empty() && laid == boxes.size(); }
    bool animating() const { return busy; }
    float fontSize() const { return style.size; }

private:
    struct Segment { double time, dur, flow; float m0, m1, begin, end; int count; };
    struct Cluster { int first, last; float begin, end; double t0 = 0, t1 = 0; };
    struct Word {
        std::vector<Glyph> glyphs;
        std::vector<Cluster> clusters;
        std::vector<Segment> segs;
        float x = 0, base = 0, width = 0, ink = 0;
        bool rtl = false, joined = false, stretched = false, spaceAfter = false;
        float slow = 0;
        double start = 0, flowEnd = 0;
        // live state
        double stable = -1, previous = -1;
        float glow = 0, glowV = 0;
    };
    struct Block { std::vector<Word> words; float height = 0; bool timed = false; };
    struct Box {
        Block main, back;
        float y = 0, height = 0, textH = 0;
        bool right = false;
        double latched = -1;
        Anim shown{0.44f}, karaoke{0}, blur{0}, dotsA{0}, hover{0};
        Glide scale{0.965f}, lag, dotsH;
        bool wasCurrent = false, wasDots = false;
    };
    Gfx& gfx; Text& text;
    Lines lines;
    std::vector<Box> boxes;
    size_t laid = 0;
    bool stale = true, fresh = true, busy = false, active = false;
    Style style, small;
    Rect pane;
    float usedScale = 0;
    double position = -1;
    int current = -1, interlude = -1, focus = 0, hovered = -1;
    float interludeProgress = -1, dotsLatched = 0, breakLeft = 0;
    double peekFrom = -10, peekUntil = -10;
    Glide column; Anim appear{0};
    Anim leap{1}; double leapAt = -1; float leapWay = 0; // a long jump: out, across unseen, and in again
    bool warm(int from, int to, double budget);           // draws letters into memory ahead of time; true when all are there
    float pace = 8.5f;                       // how briskly lines travel
    bool browsing = false;
    Glide browse;                            // where the reader scrolled to
    double browseUntil = 0;
    int pinned = -1; double pinnedUntil = 0; // a clicked line stays put until the player arrives
    int lineAt(float x, float y) const;
    void endBrowse();
    float mx = -1e6f, my = -1e6f;

    void layout(size_t i);
    Block build(const std::string& s, const std::vector<Syllable>& syl, const Style& st, float maxW, int align, bool end);
    void place();
    float columnY() const;
    void drawBlock(Block& b, const Box& box, const Style& st, float x, float y, float alpha, float dim, float kar, double pos, float blur, float scale, float lineH, bool live);
    static float progress(const Word& w);
    static float progressAt(const Word& w, double t);
};
