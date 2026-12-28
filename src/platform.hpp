// The few things every system does its own way.
#pragma once
#include <cstdint>
#include <vector>
#include <functional>
#include <string>
struct SDL_Window;

namespace plat {
// ---- one running copy, driven by commands ----
bool send(const std::string& command, std::string& reply);                    // false: nobody is running
inline std::function<std::string(const std::string&)> command;                   // the same commands, for menus
bool listen(std::function<std::string(const std::string&)> onCommand);         // the handler runs on the main thread
void stopListening();
// ---- windows ----
bool needsEvents();                                                            // shortcuts arrive through the window system
bool restarts();                                                               // freshBackground() works here
void waitEvents(double seconds);                                                // sleep until the window system or wakeEvents() has something
void wakeEvents();                                                              // from any thread
void afterVideo();
void presence(bool window);                                                    // show in the Dock or taskbar only with a window
void dress(SDL_Window* w, float r, float g, float b);                          // the settings window's title bar, in its own colour
void beforeVideo();                                                            // hints, before SDL video starts
SDL_Window* openOverlay(int screenChoice);                                     // full screen, above everything
void closeOverlay(SDL_Window* w);
void focusOverlay(SDL_Window* w);
// Small pictures of what the screens show, taken before the player covers them. Empty where the system does not allow it.
struct Snapshot { uint32_t display = 0; int w = 0, h = 0; std::vector<uint8_t> px; };
std::vector<Snapshot> snapshots();
void otherGl();                                                                  // before trying OpenGL ES: make a driver findable
void beforeFrame(SDL_Window* w);                                                 // with its context current
void veil(SDL_Window* w);                                                        // unseen until its first picture is ready
void afterFrame(SDL_Window* w);
void setOpaque(SDL_Window* w, bool solid);                                      // solid: the desktop below need not be drawn
// ---- global shortcut ----
enum class Hotkey { Active, Taken, Manual };                                   // Manual: bind the command in the desktop
Hotkey setHotkey(const std::string& combo, std::function<void()> pressed);
void pumpHotkeys();
struct Combo { bool ctrl = false, alt = false, shift = false, super = false; std::string key; };
inline Combo parseCombo(std::string s) {
    Combo c;
    for (size_t p; (p = s.find('+')) != s.npos && p && p + 1 < s.size(); s.erase(0, p + 1)) {
        const std::string m = s.substr(0, p);
        (m == "Ctrl" ? c.ctrl : m == "Alt" ? c.alt : m == "Shift" ? c.shift : c.super) = true;
    }
    c.key = s;
    return c;
}
// The names printed on this system's keys.
inline std::string comboLabel(const std::string& s) {
#if defined(__APPLE__) || defined(_WIN32)
    const Combo c = parseCombo(s);
#ifdef __APPLE__
    return std::string(c.ctrl ? "Control+" : "") + (c.alt ? "Option+" : "") + (c.shift ? "Shift+" : "") + (c.super ? "Cmd+" : "") + c.key;
#else
    return std::string(c.super ? "Win+" : "") + (c.ctrl ? "Ctrl+" : "") + (c.alt ? "Alt+" : "") + (c.shift ? "Shift+" : "") + c.key;
#endif
#else
    return s;
#endif
}
// ---- Japanese ----
struct Reading { size_t from = 0, to = 0; std::string latin; };                 // a word of the text, in characters, and how it is read
std::vector<Reading> japanese(const std::string& text);                         // empty where the system has no dictionary
// ---- life cycle ----
bool startAtLogin();
void setStartAtLogin(bool on);
bool iconShown();                             // macOS: the menu bar item is really there
bool displayLost();                                                            // the desktop ended the connection; nothing can be drawn any more
bool freshBackground();                                                        // return all graphics memory to the system
bool reduceMotion();
void trimMemory();                                                              // freed memory goes back to the system
size_t residentMemory();
}
