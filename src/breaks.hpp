// What fills an instrumental break. Shared by the lyrics and the settings pictures.
#pragma once
#include "text.hpp"
enum class Break : int { Dots, Bars, Line, Orbit, Notes, Countdown, None };
struct BreakLook {
    Break kind = Break::Dots;
    float x = 0, cy = 0, em = 40;     // left edge, vertical centre, size
    float progress = 0, seconds = 0;  // through the break, and left of it
    float seen = 1;                   // 0..1, linear; `leaving` says which way it runs
    bool leaving = false;
    float alpha = 1, move = 1, glow = 1;
    double t = 0;
};
float breakWidth(Break k, float em);
void drawBreak(Gfx& gfx, Text& text, const BreakLook& b);
