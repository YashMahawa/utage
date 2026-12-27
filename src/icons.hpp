// Stroke icons on a 24-unit grid, rasterised into the glyph atlas at exact device size.
#pragma once
#include "gfx.hpp"
#include "text.hpp"
namespace icon {
enum Id { Close, Down, Lyrics, Shuffle, Repeat, RepeatOne, Check, Minus, Plus, Refresh, Volume0, Volume1, Volume2, Expand, Search, Gear, PageLayout, PagePlayer, PageBackground, PageMotion, PageIdle, PageSources, Pause };
void draw(Text& t, Id id, float cx, float cy, float size, Vec4 c, float stroke = 1.8f, float grow = 1, float turn = 0);
}
