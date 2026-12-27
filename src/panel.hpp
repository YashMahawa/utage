// The settings window: a live preview, presets, and every option.
#pragma once
#include "scene.hpp"
#include <set>
#include "settings.hpp"

class Panel {
public:
    Panel(Gfx& g, Text& t);
    std::function<void()> openPlayer, hotkeyChanged, close;
    std::string hotkeyNote;
    bool wantsHand = false, wantsText = false;
    void draw(float w, float h);
    void move(float x, float y);
    void button(bool down, int clicks = 1);
    void wheel(float dy);
    bool key(int k, bool ctrl, bool alt, bool shift, bool super, const char* name);
    void typed(const char* text);
    void loseGpu();
    Scene& scene() { return preview; }
    void go(const std::string& page);
    bool recording() const { return record; }

private:
    Gfx& gfx; Text& text;
    Scene preview;
    Target target;
    std::map<std::string, Hot> hots;
    std::map<std::string, Spring> values;
    float W = 1240, H = 800, mx = -1e6f, my = -1e6f;
    bool pressed = false;
    std::string grabbed;
    Rect grabRect; const Setting* dragging = nullptr;
    int page = 0; Anim pageIn{1}; Spring navY{0}, intro{0};
    float scroll = 0, content = 0, view = 0; Spring scrollS;
    struct Shot { Target t; bool stale = true; };
    std::vector<Shot> thumbs; int thumbArt = -99, thumbTrack = -99; double thumbWait = 0; size_t thumbLook = 0;
    bool fontOpen = false; Spring fontA; std::string fontFilter; float fontScroll = 0; std::vector<std::string> fonts; Rect fontRect;
    int renaming = -1, dropping = -1, stripShow = 0; std::string draft; bool draftFresh = false; double dropAt = -9;
    float stripTo = 0; Spring stripX{0};
    std::string query; bool searching = false; std::set<std::string> unfolded;
    bool record = false; double confirmReset = -9, cleared = -9;
    Rect previewRect, settingsRect, inspector;
    double openedAt = 0;

    Hot& hot(const std::string& id, Rect r, bool on = true);
    std::string helpFor(const Setting& s) const;
    float rowHeight(const Setting& s, float w);
    void row(const Setting& s, Rect r, float a);
    void nav(float w);
    void presetStrip(Rect r);
    Style fitted(std::string_view s, Style t, float width); // a little smaller when a name is long
    void endRename(bool keep);
    void renderThumb(size_t i, int w, int h);
    void picture(const Setting& s, int option, Rect r, float a, float on);
    void track(Rect r, float v, float mark, Hot& h, float a);
    void fontList();
    void act(const std::string& id);
    void changed(const Setting& s);
    std::string format(const Setting& s, float v);
};
