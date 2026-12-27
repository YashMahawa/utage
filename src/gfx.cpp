#include "gfx.hpp"
#include "shaders.hpp"
#include <SDL3/SDL.h>
#include <SDL3/SDL_opengl_glext.h>
#include <cstddef>

#define GL_FUNCS(X) \
    X(PFNGLCREATESHADERPROC, CreateShader) X(PFNGLSHADERSOURCEPROC, ShaderSource) X(PFNGLCOMPILESHADERPROC, CompileShader) \
    X(PFNGLGETSHADERIVPROC, GetShaderiv) X(PFNGLGETSHADERINFOLOGPROC, GetShaderInfoLog) X(PFNGLCREATEPROGRAMPROC, CreateProgram) \
    X(PFNGLATTACHSHADERPROC, AttachShader) X(PFNGLLINKPROGRAMPROC, LinkProgram) X(PFNGLGETPROGRAMIVPROC, GetProgramiv) \
    X(PFNGLGETPROGRAMINFOLOGPROC, GetProgramInfoLog) X(PFNGLUSEPROGRAMPROC, UseProgram) X(PFNGLDELETESHADERPROC, DeleteShader) \
    X(PFNGLGETUNIFORMLOCATIONPROC, GetUniformLocation) X(PFNGLUNIFORM1IPROC, Uniform1i) X(PFNGLUNIFORM1FPROC, Uniform1f) \
    X(PFNGLUNIFORM2FPROC, Uniform2f) X(PFNGLUNIFORM4FPROC, Uniform4f) X(PFNGLGENVERTEXARRAYSPROC, GenVertexArrays) \
    X(PFNGLBINDVERTEXARRAYPROC, BindVertexArray) X(PFNGLGENBUFFERSPROC, GenBuffers) X(PFNGLBINDBUFFERPROC, BindBuffer) \
    X(PFNGLBUFFERDATAPROC, BufferData) X(PFNGLBUFFERSUBDATAPROC, BufferSubData) X(PFNGLENABLEVERTEXATTRIBARRAYPROC, EnableVertexAttribArray) \
    X(PFNGLVERTEXATTRIBPOINTERPROC, VertexAttribPointer) X(PFNGLVERTEXATTRIBDIVISORPROC, VertexAttribDivisor) \
    X(PFNGLDRAWARRAYSINSTANCEDPROC, DrawArraysInstanced) X(PFNGLGENFRAMEBUFFERSPROC, GenFramebuffers) X(PFNGLBINDFRAMEBUFFERPROC, BindFramebuffer) \
    X(PFNGLFRAMEBUFFERTEXTURE2DPROC, FramebufferTexture2D) X(PFNGLCHECKFRAMEBUFFERSTATUSPROC, CheckFramebufferStatus) \
    X(PFNGLBLITFRAMEBUFFERPROC, BlitFramebuffer) X(PFNGLDELETEFRAMEBUFFERSPROC, DeleteFramebuffers) X(PFNGLDELETEPROGRAMPROC, DeleteProgram) \
    X(PFNGLDELETEBUFFERSPROC, DeleteBuffers) X(PFNGLDELETEVERTEXARRAYSPROC, DeleteVertexArrays) X(PFNGLGENERATEMIPMAPPROC, GenerateMipmap) \
    X(PFNGLACTIVETEXTUREPROC, ActiveTexture_)
#define GL_BASE(X) \
    X(void, GenTextures, (GLsizei, GLuint*)) X(void, BindTexture, (GLenum, GLuint)) X(void, TexParameteri, (GLenum, GLenum, GLint)) \
    X(void, TexImage2D, (GLenum, GLint, GLint, GLsizei, GLsizei, GLint, GLenum, GLenum, const void*)) \
    X(void, TexSubImage2D, (GLenum, GLint, GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, const void*)) \
    X(void, DeleteTextures, (GLsizei, const GLuint*)) X(void, Viewport, (GLint, GLint, GLsizei, GLsizei)) X(void, Enable, (GLenum)) \
    X(void, Disable, (GLenum)) X(void, BlendFunc, (GLenum, GLenum)) X(void, ClearColor, (GLfloat, GLfloat, GLfloat, GLfloat)) \
    X(void, Clear, (GLbitfield)) X(void, Scissor, (GLint, GLint, GLsizei, GLsizei)) X(void, DrawArrays, (GLenum, GLint, GLsizei)) X(void, PixelStorei, (GLenum, GLint)) X(GLenum, GetError, ())

namespace gl {
#define X(T, N) static T N;
GL_FUNCS(X)
#undef X
#define X(R, N, A) static R(APIENTRY* N) A;
GL_BASE(X)
#undef X
}

static bool gEs = false;
static PFNGLGENQUERIESPROC genQueries; static PFNGLBEGINQUERYPROC beginQuery; static PFNGLENDQUERYPROC endQuery;
static PFNGLGETQUERYOBJECTUIVPROC queryU; static PFNGLGETQUERYOBJECTUI64VPROC query64; static PFNGLDELETEQUERIESPROC deleteQueries;

bool Gfx::init() {
    bool ok = true;
    auto load = [&](const char* n) { std::string s = n; if (s.back() == '_') s.pop_back(); auto f = SDL_GL_GetProcAddress(("gl" + s).c_str()); if (!f) { SDL_Log("missing gl%s", s.c_str()); ok = false; } return f; };
#define X(T, N) gl::N = reinterpret_cast<T>(load(#N));
    GL_FUNCS(X)
#undef X
#define X(R, N, A) gl::N = reinterpret_cast<R(APIENTRY*) A>(load(#N));
    GL_BASE(X)
#undef X
    if (!ok) return false;
    int prof = 0;
    SDL_GL_GetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, &prof);
    gEs = prof == SDL_GL_CONTEXT_PROFILE_ES;
    if (!gEs) { // optional: only feeds the status report
        genQueries = PFNGLGENQUERIESPROC(SDL_GL_GetProcAddress("glGenQueries")); beginQuery = PFNGLBEGINQUERYPROC(SDL_GL_GetProcAddress("glBeginQuery"));
        endQuery = PFNGLENDQUERYPROC(SDL_GL_GetProcAddress("glEndQuery")); queryU = PFNGLGETQUERYOBJECTUIVPROC(SDL_GL_GetProcAddress("glGetQueryObjectuiv"));
        query64 = PFNGLGETQUERYOBJECTUI64VPROC(SDL_GL_GetProcAddress("glGetQueryObjectui64v")); deleteQueries = PFNGLDELETEQUERIESPROC(SDL_GL_GetProcAddress("glDeleteQueries"));
        if (genQueries && beginQuery && endQuery && queryU && query64 && deleteQueries) genQueries(4, timers);
    }
    const std::string pfs = std::string(glsl::revealFn) + glsl::presentFs, ufs = std::string(glsl::revealFn) + glsl::uiFs;
    fluidProg = program(glsl::quadVs, glsl::fluidFs);
    presentProg = program(glsl::quadVs, pfs.c_str());
    blurProg = program(glsl::quadVs, glsl::blurFs);
    ui = program(glsl::uiVs, ufs.c_str());
    if (!fluidProg || !presentProg || !blurProg || !ui) return false;
    auto sampler = [](GLuint p, const char* n, int unit) { gl::UseProgram(p); gl::Uniform1i(gl::GetUniformLocation(p, n), unit); };
    sampler(fluidProg, "artA", 0); sampler(fluidProg, "artB", 1); sampler(fluidProg, "desk", 2);
    sampler(presentProg, "src", 0); sampler(blurProg, "src", 0);
    sampler(ui, "atlas", 0); sampler(ui, "fluidTex", 1); sampler(ui, "cov0", 2); sampler(ui, "cov1", 3); sampler(ui, "back", 4); sampler(ui, "img", 5);
    uView = gl::GetUniformLocation(ui, "view"); uGlass = gl::GetUniformLocation(ui, "glass"); uReveal = gl::GetUniformLocation(ui, "reveal");
    uBack = gl::GetUniformLocation(ui, "backRect"); uOpacity = gl::GetUniformLocation(ui, "opacity");
    gl::GenVertexArrays(1, &emptyVao);
    gl::GenVertexArrays(1, &vao);
    gl::GenBuffers(1, &vbo);
    gl::BindVertexArray(vao);
    gl::BindBuffer(GL_ARRAY_BUFFER, vbo);
    for (GLuint i = 0; i < 6; i++) {
        gl::EnableVertexAttribArray(i);
        gl::VertexAttribPointer(i, 4, GL_FLOAT, GL_FALSE, sizeof(Inst), reinterpret_cast<void*>(uintptr_t(i * 16)));
        gl::VertexAttribDivisor(i, 1);
    }
    gl::PixelStorei(GL_UNPACK_ALIGNMENT, 1);
    gl::GenTextures(1, &atlas);
    atlasClear();
    gl::GenTextures(2, thumbs);
    gl::GenTextures(2, covers);
    const uint8_t dark[4] = {20, 22, 28, 255};
    for (int i = 0; i < 2; i++) { thumb(i, dark, 1); coverTexture(i, dark, 1, 1); }
    make(backA, 4, 4, GL_RGBA8);
    return true;
}

void Gfx::shutdown() {
    auto drop = [](Target& t) { if (t.fbo) gl::DeleteFramebuffers(1, &t.fbo); if (t.tex) gl::DeleteTextures(1, &t.tex); t = {}; };
    drop(fluidT); drop(backA); drop(backB);
    gl::DeleteTextures(1, &atlas); gl::DeleteTextures(2, thumbs); gl::DeleteTextures(2, covers);
    gl::DeleteBuffers(1, &vbo); gl::DeleteVertexArrays(1, &vao); gl::DeleteVertexArrays(1, &emptyVao);
    if (timers[0]) deleteQueries(4, timers);
    if (deskTex) gl::DeleteTextures(1, &deskTex);
    for (GLuint p : {ui, fluidProg, presentProg, blurProg}) gl::DeleteProgram(p);
    vboSize = 0;
}

GLuint Gfx::program(const char* vs, const char* fs) {
    const char* head = gEs ? "#version 300 es\nprecision highp float;\nprecision highp int;\n" : "#version 330 core\n";
    GLuint p = gl::CreateProgram();
    for (auto [type, src] : {std::pair{GL_VERTEX_SHADER, vs}, std::pair{GL_FRAGMENT_SHADER, fs}}) {
        GLuint s = gl::CreateShader(GLenum(type));
        const char* parts[] = {head, src};
        gl::ShaderSource(s, 2, parts, nullptr);
        gl::CompileShader(s);
        GLint ok = 0;
        gl::GetShaderiv(s, GL_COMPILE_STATUS, &ok);
        if (!ok) { char log[2048]; gl::GetShaderInfoLog(s, sizeof log, nullptr, log); SDL_Log("shader: %s", log); return 0; }
        gl::AttachShader(p, s);
        gl::DeleteShader(s);
    }
    gl::LinkProgram(p);
    GLint ok = 0;
    gl::GetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) { char log[2048]; gl::GetProgramInfoLog(p, sizeof log, nullptr, log); SDL_Log("link: %s", log); return 0; }
    return p;
}

static void bind(int unit, GLuint tex) { gl::ActiveTexture_(GLenum(GL_TEXTURE0 + unit)); gl::BindTexture(GL_TEXTURE_2D, tex); }
static void filter(bool mip) {
    gl::TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, mip ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR);
    gl::TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    gl::TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    gl::TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
}

void Gfx::drop(Target& t) {
    flush();
    if (t.fbo) gl::DeleteFramebuffers(1, &t.fbo);
    if (t.tex) gl::DeleteTextures(1, &t.tex);
    t = {};
}
bool Gfx::make(Target& t, int w, int h, GLenum internal) {
    if (t.tex && t.w == w && t.h == h) return true;
    if (!t.tex) gl::GenTextures(1, &t.tex);
    if (!t.fbo) gl::GenFramebuffers(1, &t.fbo);
    t.w = w; t.h = h;
    bind(7, t.tex);
    const bool half = internal == GL_RGBA16F, ten = internal == GL_RGB10_A2;
    gl::TexImage2D(GL_TEXTURE_2D, 0, GLint(internal), w, h, 0, GL_RGBA, half ? GL_HALF_FLOAT : ten ? GL_UNSIGNED_INT_2_10_10_10_REV : GL_UNSIGNED_BYTE, nullptr);
    filter(false);
    gl::BindFramebuffer(GL_FRAMEBUFFER, t.fbo);
    gl::FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, t.tex, 0);
    const bool ok = gl::CheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
    if (!ok && half) { t.w = 0; return make(t, w, h, GL_RGB10_A2); }
    return ok;
}

void Gfx::bindTarget() {
    gl::BindFramebuffer(GL_FRAMEBUFFER, current ? current->fbo : 0);
    gl::Viewport(0, 0, w_, h_);
}
void Gfx::begin(int w, int h, float dpr) {
    winW = w_ = w; winH = h_ = h;
    current = nullptr; scale = dpr; ox = oy = 0; opacity = 1;
    calls = instances = 0; reveal = {};
    time_ = float(Clock::t);
    if (timers[0]) {
        const GLuint q = timers[timerAt & 3];
        GLuint done = timerAt < 4;
        if (!done) {
            queryU(q, GL_QUERY_RESULT_AVAILABLE, &done);
            if (done) { GLuint64 ns = 0; query64(q, GL_QUERY_RESULT, &ns); const float ms = float(ns) / 1e6f; gpuMs = gpuMs > 0 ? gpuMs * 0.95f + ms * 0.05f : ms; }
        }
        if (done) { beginQuery(GL_TIME_ELAPSED, q); timing = true; }
    }
    bindTarget();
    gl::Disable(GL_BLEND);
    gl::ClearColor(0, 0, 0, 0);
    gl::Clear(GL_COLOR_BUFFER_BIT);
}
void Gfx::end() {
    flush();
    if (timing) { endQuery(GL_TIME_ELAPSED); timing = false; timerAt++; }
}

void Gfx::beginTarget(Target& t, int w, int h) {
    flush();
    make(t, w, h, GL_RGBA8);
    current = &t; w_ = w; h_ = h;
    sScale = scale; sOx = ox; sOy = oy;
    bindTarget();
    gl::ClearColor(0, 0, 0, 0);
    gl::Clear(GL_COLOR_BUFFER_BIT);
}
void Gfx::endTarget() {
    flush();
    current = nullptr; w_ = winW; h_ = winH;
    scale = sScale; ox = sOx; oy = sOy; reveal = {}; opacity = 1;
    bindTarget();
}

void Gfx::desktop(const std::vector<uint8_t>& rgba, int w, int h) {
    hasDesktop = !rgba.empty();
    if (!hasDesktop) return;
    if (!deskTex) gl::GenTextures(1, &deskTex);
    bind(2, deskTex);
    gl::TexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());
    filter(false);
}
void Gfx::thumb(int slot, const uint8_t* rgba, int n) {
    bind(7, thumbs[slot]);
    gl::TexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, n, n, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    filter(false);
}
void Gfx::coverTexture(int slot, const uint8_t* rgba, int w, int h) {
    bind(7, covers[slot]);
    gl::TexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    coverW[slot] = w; coverH[slot] = h;
    gl::GenerateMipmap(GL_TEXTURE_2D);
    filter(true);
}
void Gfx::coverFrame(int slot, const uint8_t* rgba, int w, int h) {
    bind(7, covers[slot]);
    if (coverW[slot] != w || coverH[slot] != h) { gl::TexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba); coverW[slot] = w; coverH[slot] = h; }
    else gl::TexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    filter(false);
}

void Gfx::fluid(const FluidLook& f, float lw, float lh, float down) {
    flush();
    make(fluidT, std::max(16, int(std::ceil(lw / down))), std::max(16, int(std::ceil(lh / down))), GL_RGBA16F);
    gl::BindFramebuffer(GL_FRAMEBUFFER, fluidT.fbo);
    gl::Viewport(0, 0, fluidT.w, fluidT.h);
    gl::Disable(GL_BLEND);
    gl::UseProgram(fluidProg);
    static GLint uf, ub, us; static GLuint cached = 0;
    if (cached != fluidProg) { cached = fluidProg; uf = gl::GetUniformLocation(fluidProg, "f"); ub = gl::GetUniformLocation(fluidProg, "brightness"); us = gl::GetUniformLocation(fluidProg, "see"); }
    gl::Uniform4f(uf, f.time, lw / std::max(1.f, lh), f.mix, f.saturation);
    gl::Uniform1f(ub, f.brightness);
    gl::Uniform1f(us, hasDesktop ? f.see : 0);
    bind(0, thumbs[0]); bind(1, thumbs[1]); if (hasDesktop) bind(2, deskTex);
    gl::BindVertexArray(emptyVao);
    gl::DrawArrays(GL_TRIANGLES, 0, 3);
    calls++;
    bindTarget();
}
void Gfx::present(const FluidLook& f) {
    flush();
    gl::Disable(GL_BLEND);
    gl::UseProgram(presentProg);
    static GLint uf, uc, ur, uv; static GLuint cached = 0;
    if (cached != presentProg) { cached = presentProg; uf = gl::GetUniformLocation(presentProg, "f"); uc = gl::GetUniformLocation(presentProg, "flatColour"); ur = gl::GetUniformLocation(presentProg, "reveal"); uv = gl::GetUniformLocation(presentProg, "view"); }
    gl::Uniform4f(uf, f.vignette, f.alpha, f.zoom, float(f.style));
    gl::Uniform4f(uc, f.flat.r, f.flat.g, f.flat.b, 1);
    gl::Uniform4f(ur, float(reveal.mode), reveal.p, reveal.cx, reveal.cy);
    gl::Uniform2f(uv, float(w_), float(h_));
    bind(0, fluidT.tex);
    gl::BindVertexArray(emptyVao);
    gl::DrawArrays(GL_TRIANGLES, 0, 3);
    calls++;
}

void Gfx::clip(Rect r) {
    flush();
    const int x0 = int(std::round(r.x * scale + ox)), y0 = int(std::round(r.y * scale + oy)), x1 = int(std::round((r.x + r.w) * scale + ox)), y1 = int(std::round((r.y + r.h) * scale + oy));
    gl::Enable(GL_SCISSOR_TEST);
    gl::Scissor(x0, h_ - y1, std::max(0, x1 - x0), std::max(0, y1 - y0));
}
void Gfx::unclip() { flush(); gl::Disable(GL_SCISSOR_TEST); }

void Gfx::captureBackdrop(Rect r) {
    flush();
    // Device pixels, clamped to the picture.
    float x0 = clampf(r.x * scale + ox, 0, float(w_)), y0 = clampf(r.y * scale + oy, 0, float(h_));
    float x1 = clampf((r.x + r.w) * scale + ox, 0, float(w_)), y1 = clampf((r.y + r.h) * scale + oy, 0, float(h_));
    if (x1 - x0 < 8 || y1 - y0 < 8) return;
    const int div = std::max(2, int(std::round(3 * scale)));
    const int w = std::max(4, int((x1 - x0) / div)), h = std::max(4, int((y1 - y0) / div));
    make(backA, w, h, GL_RGBA8); make(backB, w, h, GL_RGBA8);
    gl::BindFramebuffer(GL_READ_FRAMEBUFFER, current ? current->fbo : 0);
    gl::BindFramebuffer(GL_DRAW_FRAMEBUFFER, backA.fbo);
    gl::BlitFramebuffer(int(x0), h_ - int(y1), int(x1), h_ - int(y0), 0, 0, w, h, GL_COLOR_BUFFER_BIT, GL_LINEAR);
    gl::Disable(GL_BLEND);
    gl::UseProgram(blurProg);
    static GLint us; static GLuint cached = 0;
    if (cached != blurProg) { cached = blurProg; us = gl::GetUniformLocation(blurProg, "step1"); }
    gl::BindVertexArray(emptyVao);
    gl::Viewport(0, 0, w, h);
    for (float k : {1.f, 1.8f}) {
        gl::BindFramebuffer(GL_FRAMEBUFFER, backB.fbo); bind(0, backA.tex); gl::Uniform2f(us, k / w, 0); gl::DrawArrays(GL_TRIANGLES, 0, 3);
        gl::BindFramebuffer(GL_FRAMEBUFFER, backA.fbo); bind(0, backB.tex); gl::Uniform2f(us, 0, k / h); gl::DrawArrays(GL_TRIANGLES, 0, 3);
        calls += 2;
    }
    backRect[0] = x0; backRect[1] = y0; backRect[2] = x1 - x0; backRect[3] = y1 - y0;
    bindTarget();
}

void Gfx::push(Shape s, Rect r, Vec4 a, Vec4 b, std::array<float, 4> p, std::array<float, 4> q, const float* uv) {
    if (a.a <= 0.001f && b.a <= 0.001f && s != ShShimmer) return;
    Inst i;
    i.rect[0] = r.x * scale + ox; i.rect[1] = r.y * scale + oy; i.rect[2] = r.w * scale; i.rect[3] = r.h * scale;
    if (i.rect[0] > w_ + 200 || i.rect[1] > h_ + 200 || i.rect[0] + i.rect[2] < -200 || i.rect[1] + i.rect[3] < -200) return;
    for (int k = 0; k < 4; k++) { i.uv[k] = uv ? uv[k] : 0; i.p[k] = p[k]; i.q[k] = q[k]; }
    i.a[0] = a.r; i.a[1] = a.g; i.a[2] = a.b; i.a[3] = a.a;
    i.b[0] = b.r; i.b[1] = b.g; i.b[2] = b.b; i.b[3] = b.a;
    if (s == ShRect) { i.p[0] *= scale; i.p[1] *= scale; i.p[2] *= scale; }
    else if (s == ShCover || s == ShImage || s == ShShimmer || s == ShGlass) i.p[0] *= scale;
    else if (s == ShWave) { i.p[1] *= scale; i.p[2] *= scale; }
    if (s == ShGlass) { i.q[0] *= scale; i.q[1] *= scale; }
    i.p[3] = float(s);
    batch.push_back(i);
}
void Gfx::image(Rect r, float radius, GLuint tex, float alpha) { flush(); imageTex = tex; push(ShImage, r, white(alpha), white(alpha), {radius}); flush(); }
void Gfx::glassPanel(Rect r, float radius, float alpha, float lx, float ly, float light, bool over, float lift, bool quiet) {
    push(ShGlass, r, white(alpha), white(alpha), {radius, over ? 1.f : 0.f, quiet ? 1.f : 0.f}, {lx - r.x, ly - r.y, light, lift});
}

void Gfx::flush() {
    if (batch.empty()) return;
    gl::Enable(GL_BLEND);
    gl::BlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    gl::UseProgram(ui);
    gl::Uniform2f(uView, float(w_), float(h_));
    gl::Uniform4f(uGlass, glass.refraction, glass.frost, glass.rim, glass.tint);
    gl::Uniform4f(uReveal, float(reveal.mode), reveal.p, reveal.cx, reveal.cy);
    gl::Uniform4f(uBack, backRect[0], backRect[1], std::max(1.f, backRect[2]), std::max(1.f, backRect[3]));
    gl::Uniform1f(uOpacity, opacity);
    bind(0, atlas); bind(1, fluidT.tex); bind(2, covers[0]); bind(3, covers[1]); bind(4, backA.tex); bind(5, imageTex ? imageTex : backA.tex);
    gl::BindVertexArray(vao);
    gl::BindBuffer(GL_ARRAY_BUFFER, vbo);
    const size_t bytes = batch.size() * sizeof(Inst);
    if (bytes > vboSize) vboSize = std::max(bytes * 3 / 2, size_t(512) * sizeof(Inst));
    gl::BufferData(GL_ARRAY_BUFFER, GLsizeiptr(vboSize), nullptr, GL_STREAM_DRAW); // orphan, never stall
    gl::BufferSubData(GL_ARRAY_BUFFER, 0, GLsizeiptr(bytes), batch.data());
    gl::DrawArraysInstanced(GL_TRIANGLE_STRIP, 0, 4, GLsizei(batch.size()));
    calls++; instances += int(batch.size());
    batch.clear();
}

void Gfx::atlasUpload(int x, int y, int w, int h, const uint8_t* px) {
    bind(7, atlas);
    gl::TexSubImage2D(GL_TEXTURE_2D, 0, x, y, w, h, GL_RED, GL_UNSIGNED_BYTE, px);
}
void Gfx::atlasClear() {
    flush();
    bind(7, atlas);
    std::vector<uint8_t> zero(size_t(atlasSize) * atlasSize);
    gl::TexImage2D(GL_TEXTURE_2D, 0, GL_R8, atlasSize, atlasSize, 0, GL_RED, GL_UNSIGNED_BYTE, zero.data());
    filter(false);
}
