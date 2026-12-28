#include "settings.hpp"
#include "updates.hpp"
#include <set>
#include "json.hpp"

Settings S;

const std::vector<const char*>& settingPages() {
    static const std::vector<const char*> p{"Layout", "Player", "Lyrics", "Background", "Motion", "Idle", "Sources", "System"};
    return p;
}

const std::vector<Setting>& settingTable() {
    using K = Setting;
    static const std::vector<Setting> table = [] {
        std::vector<Setting> t;
        const char* page = "";
        const char* group = "";
        auto toggle = [&](const char* key, const char* label, const char* help, float& v) { t.push_back({K::Toggle, page, group, key, label, help, &v, 0, 1, 1, "", {}, v}); };
        auto slide = [&](const char* key, const char* label, const char* help, float& v, float lo, float hi, float step, const char* unit) { t.push_back({K::Slider, page, group, key, label, help, &v, lo, hi, step, unit, {}, v}); };
        auto pick = [&](const char* key, const char* label, const char* help, float& v, std::vector<const char*> o) { t.push_back({K::Choice, page, group, key, label, help, &v, 0, float(o.size() - 1), 1, "", o, v}); };

        page = "Layout"; group = "Arrangement";
        pick("layout", "Show", "", S.layout, {"Cover and lyrics", "Lyrics only", "Cover only"});
        pick("side", "Player side", "", S.side, {"Left", "Right"});
        pick("title_align", "Title", "", S.titleAlign, {"Centred", "Left"});
        group = "Cover";
        slide("cover_size", "Cover size", "", S.coverSize, 60, 125, 1, "%");
        slide("cover_radius", "Cover corners", "", S.coverRadius, 0, 50, 0.5f, "%");
        toggle("record", "Spinning record", "The cover becomes a disc that turns while music plays", S.record);
        toggle("breathe", "Shrink when paused", "The cover settles back while nothing plays", S.breathe);
        toggle("motion_cover", "Animated covers", "Plays moving album art when it is available", S.motionCover);

        page = "Player"; group = "Glass";
        pick("box", "Box", "", S.box, {"Clear glass", "Frosted", "Solid", "No box"});
        slide("player_width", "Width", "", S.playerWidth, 80, 130, 1, "%");
        slide("box_radius", "Corners", "", S.boxRadius, 0, 90, 1, "px");
        slide("refraction", "Refraction", "How far the edge bends light", S.refraction, 0, 100, 1, "%");
        slide("frost", "Frost", "", S.frost, 0, 100, 1, "%");
        slide("rim", "Edge light", "", S.rim, 0, 100, 1, "%");
        slide("tint", "Brightness", "", S.tint, 0, 40, 1, "%");
        toggle("follow", "Light follows the pointer", "", S.follow);
        group = "Progress bar";
        pick("bar_style", "Style", "", S.barStyle, {"Line", "Wave", "Segments"});
        slide("bar_height", "Thickness", "", S.barHeight, 2, 16, 1, "px");
        slide("bar_hover", "Thickness on hover", "", S.barHover, 4, 28, 1, "px");
        slide("bar_glow", "Glow", "", S.barGlow, 0, 100, 1, "%");
        toggle("times", "Show times", "", S.times);
        pick("time_right", "Right-hand time", "", S.timeRight, {"Remaining", "Total"});
        group = "Buttons";
        toggle("show_modes", "Shuffle and repeat", "", S.showModes);
        toggle("show_player", "Player picker", "", S.showPlayer);
        toggle("show_volume", "Volume", "", S.showVolume);
        slide("hide_after", "Hide controls after", "", S.hideAfter, 1, 15, 0.5f, "s");
        toggle("hide_cursor", "Hide the pointer too", "", S.hideCursor);

        page = "Lyrics"; group = "Text";
        t.push_back({K::FontPick, page, group, "font", "Typeface", "", nullptr, 0, 1, 1, "", {}, 0});
        slide("lyric_size", "Size", "", S.lyricSize, 50, 170, 1, "%");
        slide("lyric_weight", "Weight", "", S.lyricWeight, 200, 900, 10, "");
        slide("lyric_round", "Roundness", "Built-in typeface only", S.lyricRound, 0, 100, 1, "%");
        slide("line_gap", "Space between lines", "", S.lineGap, 10, 140, 1, "%");
        pick("lyric_align", "Alignment", "", S.lyricAlign, {"By singer", "Left", "Centre", "Right"});
        slide("anchor", "Height of the sung line", "", S.anchor, 20, 70, 1, "%");
        slide("others", "Other lines", "Lines waiting their turn", S.others, 10, 90, 1, "%");
        group = "Singing";
        toggle("word_timing", "Follow each word", "Off lights a whole line at once", S.wordTiming);
        slide("waiting", "Unsung words", "", S.waiting, 10, 80, 1, "%");
        slide("bounce", "Bounce", "", S.bounce, 0, 250, 5, "%");
        slide("glow", "Glow", "", S.glow, 0, 200, 5, "%");
        pick("glow_on", "Glow on", "", S.glowOn, {"Held notes", "Every word"});
        slide("exit_blur", "Blur on sung lines", "", S.exitBlur, 0, 200, 5, "%");
        pick("scroll", "Line change", "", S.scroll, {"Smooth", "Cascade"});
        group = "Instrumental breaks";
        pick("break_style", "Animation", "", S.breakStyle, {"Dots", "Bars", "Line", "Orbit", "Notes", "Countdown", "None"});
        slide("break_size", "Size", "", S.breakSize, 50, 180, 5, "%");
        slide("break_move", "Movement", "", S.breakMove, 0, 200, 5, "%");
        group = "Language";
        toggle("romanise", "Show in Latin letters", "Hindi, Korean, Japanese, Chinese, Russian, Thai and more", S.romanise);
        toggle("abjad", "Arabic and Hebrew too", "Vowels are not written in these scripts, so results are rough", S.abjad);
        toggle("hindi", "Prefer Hindi spelling rules", "For lyrics written in Devanagari", S.hindi);

        page = "Background"; group = "Flow";
        pick("backdrop", "Style", "", S.backdrop, {"Album flow", "One colour", "See-through"});
        slide("flow", "Speed", "", S.flow, 0, 400, 5, "%");
        slide("see_through", "See-through", "How much of your desktop shows", S.seeThrough, 10, 90, 1, "%");
        slide("see_blur", "Desktop blur", "For the see-through style", S.seeBlur, 0, 100, 1, "%");
        toggle("live_colour", "Follow animated covers", "Experimental. Colours change with the moving cover", S.liveColour);
        group = "Colour";
        slide("saturation", "Strength", "", S.saturation, 0, 250, 5, "%");
        slide("brightness", "Brightness", "", S.brightness, 30, 130, 1, "%");
        slide("vignette", "Darker corners", "", S.vignette, 0, 90, 1, "%");

        page = "Motion"; group = "Opening and closing";
        pick("opening", "Opening", "Shuffle picks a different one each time", S.opening, {"Dissolve", "Bloom", "Tide", "Curtain", "Ink", "Iris", "Shutters", "Shuffle"});
        pick("closing", "Closing", "Same leaves the way it came", S.closing, {"Same", "Dissolve", "Bloom", "Tide", "Curtain", "Ink", "Iris", "Shutters"});
        slide("open_ms", "Time to open", "Closing takes a little over half of this", S.openMs, 300, 2000, 50, " ms");
        slide("motion_speed", "Speed of all motion", "", S.motionSpeed, 50, 200, 5, "%");
        toggle("reduce_motion", "Reduce motion", "Keeps the lyrics in time and removes the travel", S.reduce);
        group = "Smoothness";
        pick("fps", "Frame rate", "Display runs at your screen's full refresh rate", S.fps, {"Display", "60 fps", "30 fps"});
        pick("bg_fps", "When paused", "", S.bgFps, {"30 fps", "Display", "Still"});

        page = "Idle"; group = "When nothing is playing";
        pick("idle", "Scene", "", S.idle, {"Glass clock", "Plain clock", "Colour only"});
        toggle("clock12", "12-hour clock", "", S.clock12);
        toggle("show_date", "Show the date", "", S.showDate);

        page = "Sources"; group = "Online lookups";
        toggle("online", "Find lyrics online", "Sends the title, artist, album and length to the services below", S.online);
        toggle("skip_credits", "Skip titles and credits", "Hides lines before the singing, such as Lyrics by or Produced by", S.skipCredits);
        toggle("align_words", "Fix word timing", "When word-by-word lyrics are off, lines them up with the services that agree", S.alignWords);
        toggle("art_online", "Find better covers online", "Asks Apple, YouTube Music and Deezer for a sharper cover", S.artOnline);
        pick("art_quality", "Cover quality", "Auto matches the sharpest display you have used. Best covers are 2 to 5 MB each", S.artQuality, {"Auto", "1400", "2000", "Best"});
        group = "Lyrics services";
        toggle("lyricsplus", "LyricsPlus", "Word by word", S.lyricsplus);
        toggle("betterlyrics", "BetterLyrics", "Word by word", S.betterlyrics);
        toggle("portato", "Portato", "Word by word, from QQ Music", S.portato);
        toggle("bini", "BiniLyrics", "Word by word", S.bini);
        toggle("lrcmux", "LrcMux", "Word by word", S.lrcmux);
        toggle("unison", "Unison", "Community lyrics", S.unison);
        toggle("musixmatch", "Musixmatch", "Word by word", S.musixmatch);
        toggle("kugou", "KuGou", "Line by line", S.kugou);
        toggle("lrclib", "LRCLIB", "Line by line", S.lrclib);
        toggle("youtube", "YouTube captions", "Last resort, when nobody else has the lyrics", S.youtube);

        page = "System"; group = "Window";
        t.push_back({K::HotkeyPick, page, group, "hotkey", "Shortcut", "Opens and closes the player from anywhere", nullptr, 0, 1, 1, "", {}, 0});
        toggle("autostart", "Start with your computer", "Waits quietly so the shortcut always works", S.autostart);
        pick("screen", "Open on", "", S.screen, {"Screen in use", "First screen", "Second screen"});
        slide("keep_ready", "Stay ready for", "After closing. Reopens at once, uses more memory", S.keepReady, 0, 600, 10, "s");
        group = "Updates";
        toggle("auto_update", "Automatic updates", "Looks once a day and installs while Utage is not in use", S.autoUpdate);
        t.push_back({K::Action, page, group, "update", "Check for updates", "", nullptr, 0, 1, 1, "", {}, 0});
        t.push_back({K::Action, page, group, "releases", "What changed", "Opens the list of versions on GitHub", nullptr, 0, 1, 1, "", {}, 0});
        group = "Storage";
        slide("cache_mb", "Storage limit", "Oldest lyrics and covers go first", S.cacheMb, 50, 2000, 50, "MB");
        t.push_back({K::Action, page, group, "clear_cache", "Clear saved files", "Lyrics and covers are fetched again when needed", nullptr, 0, 1, 1, "", {}, 0});
        t.push_back({K::Action, page, group, "reset_all", "Reset every setting", "", nullptr, 0, 1, 1, "", {}, 0});
        static const std::set<std::string> extra{"title_align", "cover_radius", "breathe", "box_radius", "refraction", "frost", "rim", "tint", "follow", "bar_height", "bar_hover", "bar_glow", "time_right",
            "hide_after", "hide_cursor", "lyric_round", "line_gap", "anchor", "others", "waiting", "glow_on", "exit_blur", "scroll", "break_size", "break_move", "abjad", "hindi", "live_colour", "vignette",
            "motion_speed", "bg_fps", "art_quality", "cache_mb", "keep_ready",
            "lyricsplus", "betterlyrics", "portato", "bini", "lrcmux", "unison", "musixmatch", "kugou", "lrclib", "youtube"};
        for (auto& s : t) s.more = extra.count(s.key) > 0;
        return t;
    }();
    return table;
}
bool settingApplies(const Setting& s) {
    const std::string k = s.key, p = s.page, g = s.group;
    if (k == "auto_update") return updates::possible();
    if (k == "side") return S.layout == 0;
    if (k == "refraction" || k == "frost" || k == "follow") return S.box < 1.5f;
    if (k == "box_radius" || k == "rim" || k == "tint") return S.box < 2.5f;
    if (k == "time_right") return S.times > 0.5f;
    if (k == "lyric_round") return S.font.empty();
    if (k == "waiting") return S.wordTiming > 0.5f;
    if (k == "glow_on") return S.glow > 0;
    if (k == "break_size" || k == "break_move") return S.breakStyle != 6;
    if (k == "abjad" || k == "hindi") return S.romanise > 0.5f;
    if (k == "see_through" || k == "see_blur") return S.backdrop > 1.5f;
    if (k == "flow") return S.backdrop != 1;
    if (k == "live_colour") return S.backdrop != 1 && S.motionCover > 0.5f;
    if (k == "clock12" || k == "show_date") return S.idle != 2;
    if (k == "art_quality") return S.artOnline > 0.5f;
    if (g == "Lyrics services") return S.online > 0.5f;
    return true;
}

static std::vector<Preset>& designs() {
    static std::vector<Preset> p{
        {"Encore", "Bold type and fast colour", {}},
        {"Signature", "Glass player beside the words", {{"break_style", 2}, {"lyric_size", 118}, {"lyric_weight", 520}, {"others", 32}, {"glow", 100}}},
        {"Stage", "Only the words, large and centred", {{"break_style", 5}, {"layout", 1}, {"lyric_size", 138}, {"lyric_weight", 600}, {"lyric_align", 2}, {"anchor", 45}, {"glow", 90}, {"vignette", 48}, {"saturation", 175}, {"opening", 3}}},
        {"Vinyl", "A spinning record and open space", {{"record", 1}, {"cover_size", 108}, {"box", 3}, {"lyric_size", 116}, {"lyric_weight", 500}, {"others", 34}, {"flow", 70}, {"saturation", 185}, {"brightness", 88}, {"vignette", 45}, {"break_style", 3}, {"opening", 5}}},
        {"Night", "Deep colour, words lit like neon", {{"brightness", 46}, {"flow", 50}, {"saturation", 235}, {"vignette", 62}, {"glow", 90}, {"glow_on", 1}, {"lyric_size", 118}, {"lyric_weight", 330}, {"others", 30}, {"waiting", 28}, {"bounce", 60}, {"tint", 4}, {"rim", 90}, {"bar_glow", 100}, {"break_style", 4}, {"opening", 4}}},
    };
    return p;
}
const std::vector<Preset>& presets() { return designs(); }

// Encore is what a fresh start looks like. The other designs begin from a calmer base.
static float presetValue(const Preset& p, const Setting& s) {
    static const std::map<std::string, float> calm{{"lyric_weight", 400}, {"lyric_size", 100}, {"bounce", 100}, {"glow", 90}, {"flow", 100}, {"saturation", 155}, {"bar_style", 0}, {"scroll", 0}};
    if (auto it = p.values.find(s.key); it != p.values.end()) return it->second;
    if (!p.own && &p != &presets().front()) if (auto it = calm.find(s.key); it != calm.end()) return it->second;
    return s.def;
}
// Presets only touch how things look, never sources, storage or language.
static bool presetKey(const Setting& s) {
    std::string p = s.page, k = s.key;
    return s.value && p != "Sources" && p != "System" && p != "Idle" && k != "romanise" && k != "hindi" && k != "abjad" && k != "reduce_motion" && k != "fps" && k != "bg_fps"
        && k != "side" && k != "hide_after" && k != "hide_cursor" && k != "show_player" && k != "show_volume" && k != "show_modes" && k != "motion_cover" && k != "live_colour";
}
void applyPreset(const Preset& p) {
    for (auto& s : settingTable()) {
        if (!presetKey(s)) continue;
        *s.value = presetValue(p, s);
    }
    S.design = p.own ? p.name : "";
    if (p.own) S.font = p.font;
}

// ---- the person's own designs ----
static fs::path designFile() { return configDir() / "designs.json"; }
static void saveDesigns() {
    Json all = Json::array();
    for (auto& p : designs()) if (p.own) {
        Json v = Json::object(); for (auto& [k, x] : p.values) v.set(k, double(std::round(x * 100) / 100));
        Json o = Json::object(); o.set("name", p.name); o.set("values", v); if (!p.font.empty()) o.set("font", p.font);
        all.push(o);
    }
    writeFile(designFile(), all.dump() + "\n");
}
static std::string freeName(std::string want, const Preset* self = nullptr) {
    auto taken = [&](const std::string& n) { for (auto& p : designs()) if (&p != self && lower(p.name) == lower(n)) return true; return false; };
    if (!taken(want)) return want;
    for (int i = 2;; i++) if (std::string n = want + " " + std::to_string(i); !taken(n)) return n;
}
static bool capture(Preset& p) {
    bool moved = p.font != S.font;
    p.font = S.font;
    for (auto& s : settingTable()) if (presetKey(s)) if (auto [it, fresh] = p.values.try_emplace(s.key, *s.value); fresh || std::fabs(it->second - *s.value) > 0.001f) { it->second = *s.value; moved = true; }
    return moved;
}
size_t createDesign() {
    keepDesign();
    Preset p; p.own = true; p.name = freeName("My design");
    capture(p);
    designs().push_back(p);
    S.design = p.name;
    saveDesigns();
    return designs().size() - 1;
}
bool keepDesign() {
    if (S.design.empty()) return false;
    for (auto& p : designs()) if (p.own && p.name == S.design) return capture(p);
    S.design.clear();
    return false;
}
void renameDesign(size_t i, const std::string& name) {
    if (i >= designs().size() || !designs()[i].own || trim(name).empty()) return;
    Preset& p = designs()[i];
    const bool used = S.design == p.name;
    p.name = freeName(trim(name), &p);
    if (used) S.design = p.name;
    saveDesigns();
}
void removeDesign(size_t i) {
    if (i >= designs().size() || !designs()[i].own) return;
    if (S.design == designs()[i].name) S.design.clear();
    designs().erase(designs().begin() + long(i));
    saveDesigns();
}
bool presetActive(const Preset& p) {
    if (p.own || !S.design.empty()) return p.own && S.design == p.name;
    for (auto& s : settingTable()) {
        if (!presetKey(s)) continue;
        if (std::fabs(*s.value - presetValue(p, s)) > 0.01f) return false;
    }
    return true;
}
void resetPage(const std::string& page) {
    if (page.empty()) { keepDesign(); S.design.clear(); } // own designs survive a full reset
    for (auto& s : settingTable()) if (s.value && (page.empty() || page == s.page)) *s.value = s.def;
    if (page.empty() || page == "Lyrics") S.font.clear();
}

void loadSettings() {
    settingTable(); // captures the defaults before anything is read
    Json j = Json::parse(readFile(configDir() / "settings.json"));
    for (auto& s : settingTable())
        if (s.value && j.has(s.key)) *s.value = clampf(float(j[s.key].num(s.def)), s.lo, s.hi);
    S.font = j["font"].str();
    S.player = j["player"].str();
    S.design = j["design"].str();
    std::erase_if(designs(), [](auto& p) { return p.own; });
    for (auto& o : Json::parse(readFile(designFile())).items) {
        Preset p; p.own = true; p.name = freeName(o["name"].str("My design")); p.font = o["font"].str();
        for (auto& s : settingTable()) if (presetKey(s) && o["values"].has(s.key)) p.values[s.key] = clampf(float(o["values"][s.key].num(s.def)), s.lo, s.hi);
        designs().push_back(p);
    }
    if (j.has("hotkey")) S.hotkey = j["hotkey"].str();
}
void saveSettings() {
    if (!S.design.empty()) { keepDesign(); saveDesigns(); }
    Json j = Json::object();
    for (auto& s : settingTable())
        if (s.value && std::fabs(*s.value - s.def) > 1e-4f) j.set(s.key, double(std::round(*s.value * 100) / 100));
    if (!S.font.empty()) j.set("font", S.font);
    if (S.hotkey != "Alt+K") j.set("hotkey", S.hotkey);
    if (!S.player.empty()) j.set("player", S.player);
    if (!S.design.empty()) j.set("design", S.design);
    writeFile(configDir() / "settings.json", j.dump() + "\n");
}
