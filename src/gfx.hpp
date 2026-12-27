// The renderer: one instanced batch, one shader, two small background passes.
#pragma once
#include "util.hpp"
#include <SDL3/SDL_opengl.h>
#undef small // windows.h and its little surprises
#undef near
#undef far
#include <array>

struct Inst {
    float rect[4], uv[4], a[4], b[4], p[4], q[4];
};
enum Shape : int { ShGlyph = 0, ShRect = 1, ShCover = 2, ShGlass = 3, ShTriangle = 4, ShPlay = 5, ShGlassGlyph = 6, ShWave = 7, ShImage = 8, ShShimmer = 9 };

struct Target { GLuint fbo = 0, tex = 0; int w = 0, h = 0; };

struct Reveal { int mode = 0; float p = 1; float cx = 0.25f, cy = 0.4f; };
struct GlassLook { float refraction = 0.6f, frost = 0.35f, rim = 0.7f, tint = 0.12f; };
struct FluidLook {
    float time = 0, mix = 0, saturation = 1.55f, brightness = 1.02f, vignette = 0.32f, alpha = 1, zoom = 1;
    int style = 0;
    float see = 0;                    // how much of the desktop picture shows
    Vec4 flat;
};

class Gfx {
public:
    // Logical-to-device transform of whatever is being drawn.
    float scale = 1, ox = 0, oy = 0, opacity = 1;
    int calls = 0, instances = 0;
    GlassLook glass;
    Reveal reveal;

    bool init();
    void shutdown();
    void begin(int w, int h, float dpr);      // a frame on the window
    void end();
    void desktop(const std::vector<uint8_t>& rgba, int w, int h); // blurred picture of the desktop; empty forgets it
    bool hasDesktop = false;
    float gpuMs = 0;                  // smoothed graphics time per frame, 0 when unknown
    void drop(Target& t);
    void beginTarget(Target& t, int w, int h); // redirect to a texture
    void endTarget();
    int vw() const { return w_; }
    int vh() const { return h_; }

    void thumb(int slot, const uint8_t* rgba, int n);
    void coverTexture(int slot, const uint8_t* rgba, int w, int h);
    void coverFrame(int slot, const uint8_t* rgba, int w, int h);
    void fluid(const FluidLook& f, float logicalW, float logicalH, float downscale);
    void present(const FluidLook& f);
    // Snapshot of what is already drawn, blurred, for glass above content.
    void captureBackdrop(Rect r);

    void push(Shape s, Rect r, Vec4 a, Vec4 b, std::array<float, 4> p = {}, std::array<float, 4> q = {}, const float* uv = nullptr);
    void rect(Rect r, float radius, Vec4 c) { push(ShRect, r, c, c, {radius}); }
    void rect(Rect r, float radius, Vec4 top, Vec4 bottom) { push(ShRect, r, top, bottom, {radius}); }
    void softRect(Rect r, float radius, float blur, Vec4 c) { push(ShRect, r, c, c, {radius, blur}); }
    void ring(Rect r, float radius, float width, Vec4 c) { push(ShRect, r, c, c, {radius, 0, width}); }
    void cover(Rect r, float radius, int slot, float alpha) { push(ShCover, r, white(alpha), white(alpha), {radius, float(slot)}); }
    void record(Rect r, float angle, int slot, float alpha) { push(ShCover, r, white(alpha), white(alpha), {r.w / 2, float(slot), 1 + angle}); } // angle: 0 to 2 pi
    void image(Rect r, float radius, GLuint tex, float alpha);
    // light: pointer position in logical units, strength 0..1
    void glassPanel(Rect r, float radius, float alpha, float lx, float ly, float light, bool overContent = false, float lift = 0, bool quiet = false);
    void flush();
    void clip(Rect r);                         // logical units; hard edge
    void unclip();

    GLuint atlas = 0;
    int atlasSize = 2048;
    void atlasUpload(int x, int y, int w, int h, const uint8_t* px);
    void atlasClear();

private:
    std::vector<Inst> batch;
    int w_ = 0, h_ = 0, winW = 0, winH = 0;
    float sScale = 1, sOx = 0, sOy = 0;
    GLuint timers[4] = {}; int timerAt = 0; bool timing = false;
    GLuint deskTex = 0, ui = 0, fluidProg = 0, presentProg = 0, blurProg = 0, vao = 0, vbo = 0, emptyVao = 0, imageTex = 0;
    GLuint thumbs[2] = {}, covers[2] = {};
    int coverW[2] = {}, coverH[2] = {};
    Target fluidT, backA, backB;
    Target* current = nullptr;
    size_t vboSize = 0;
    float backRect[4] = {};
    GLint uView = -1, uTime = -1, uGlass = -1, uReveal = -1, uBack = -1, uOpacity = -1, uImageFlip = -1;
    float time_ = 0;
    bool make(Target& t, int w, int h, GLenum internal);
    GLuint program(const char* vs, const char* fs);
    void bindTarget();
};
