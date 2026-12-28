// Every customisable value lives here once: storage, limits and the text the
// settings window shows are all generated from the same table.
#pragma once
#include "util.hpp"
#include <map>

struct Settings {
    // Layout
    float layout = 0;        // both, lyrics only, cover only
    float side = 0;          // player left, right
    float coverSize = 100, coverRadius = 4.6f, playerWidth = 100;
    float titleAlign = 0;    // centre, left
    float breathe = 1, record = 0;
    // Player box
    float box = 0;           // clear glass, frosted, solid, no box
    float boxRadius = 32, refraction = 60, frost = 35, rim = 70, tint = 12;
    float follow = 1;        // light follows the pointer
    // Progress bar
    float barStyle = 1;      // line, wave, segments
    float barHeight = 7, barHover = 13, barGlow = 60;
    float timeRight = 0;     // remaining, total
    float times = 1;
    // Lyrics
    float lyricSize = 124, lyricWeight = 760, lyricRound = 30, lineGap = 56;
    float lyricAlign = 0;    // singer, left, centre, right
    float anchor = 43, wordTiming = 1, waiting = 36, others = 44;
    float bounce = 115, glow = 100, exitBlur = 100, scroll = 1, glowOn = 0;
    float breakStyle = 1, breakSize = 100, breakMove = 100;
    float romanise = 1, hindi = 1, abjad = 0, skipCredits = 1, alignWords = 1, offset = 0;
    std::string font;
    // Background
    float backdrop = 0;      // album flow, one colour, see-through
    float flow = 190, saturation = 200, brightness = 100, vignette = 32, seeThrough = 60, seeBlur = 45, liveColour = 1, motionCover = 1;
    // Controls
    float hideAfter = 3, showPlayer = 1, showVolume = 1, showModes = 1, hideCursor = 1;
    // Motion
    float opening = 1;       // dissolve, bloom, tide, curtain, ink, iris, shutters, shuffle
    float closing = 0;       // 0 as it opened, else opening + 1
    float openMs = 950;
    float motionSpeed = 100, reduce = 0, fps = 0, bgFps = 0;
    // Idle
    float idle = 0;          // glass clock, plain clock, colour only
    float clock12 = 0, showDate = 1;
    // Sources and storage
    float online = 1, artOnline = 1, artQuality = 0;
    float bini = 1, lyricsplus = 1, betterlyrics = 1, portato = 1, lrcmux = 1, unison = 1, kugou = 1, lrclib = 1, musixmatch = 1, youtube = 1;
    float cacheMb = 300, keepReady = 30, screen = 0, autostart = 0, autoUpdate = 1;
    std::string hotkey = "Alt+K";
    std::string design;      // the person's own design in use; changes are kept in it
    std::string player;      // pinned player, empty = automatic
};
extern Settings S;

struct Setting {
    enum Kind { Toggle, Slider, Choice, Info, Action, FontPick, HotkeyPick } kind;
    const char* page;
    const char* group;
    const char* key;
    const char* label;
    const char* help;
    float* value = nullptr;
    float lo = 0, hi = 1, step = 1;
    const char* unit = "";
    std::vector<const char*> options;
    float def = 0;
    bool more = false;       // waits behind "More options"
};
bool settingApplies(const Setting& s); // false while another choice makes it meaningless
const std::vector<Setting>& settingTable();
const std::vector<const char*>& settingPages();

struct Preset { std::string name, text; std::map<std::string, float> values; bool own = false; std::string font; };
const std::vector<Preset>& presets();                   // the built-in designs, then the person's own
size_t createDesign();                                  // copies what is on screen into a new design and selects it
bool keepDesign();                                      // carries changes into the selected own design; true if any
void renameDesign(size_t i, const std::string& name);
void removeDesign(size_t i);

void loadSettings();
void saveSettings();         // debounced by the caller
void resetPage(const std::string& page);
void applyPreset(const Preset& p);
bool presetActive(const Preset& p);
