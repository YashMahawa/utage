#pragma once
namespace glsl {
inline const char* quadVs = R"(
out vec2 uv;
void main() {
    vec2 p = vec2(float((gl_VertexID << 1) & 2), float(gl_VertexID & 2));
    uv = p;
    gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);
}
)";

// Caelestia's flowing artwork: four drifting mirrored copies, domain-warped.
inline const char* fluidFs = R"(
in vec2 uv; out vec4 o;
uniform sampler2D artA; uniform sampler2D artB;
uniform vec4 f; // time, aspect, mix, saturation
uniform float brightness; uniform sampler2D desk; uniform float see;
vec2 rot(vec2 p, float a) { float c = cos(a), s = sin(a); return vec2(c*p.x - s*p.y, s*p.x + c*p.y); }
vec2 mirror(vec2 p) { return 1.0 - abs(1.0 - mod(p, 2.0)); }
vec3 art(vec2 p) { return mix(texture(artA, p).rgb, texture(artB, p).rgb, f.z); }
vec3 copyAt(vec2 p, vec2 c, float s, float a) { return art(mirror(rot(p - c, a) / s + 0.5)); }
void main() {
    float t = f.x;
    vec2 p = uv - 0.5;
    p.x *= f.y;
    p += 0.075 * vec2(sin(p.y * 2.4 + t * 0.19), cos(p.x * 2.0 - t * 0.16));
    p += 0.035 * vec2(sin(p.y * 5.1 - t * 0.11), cos(p.x * 4.3 + t * 0.13));
    vec2 c0 = vec2(0.42 * sin(t * 0.051), 0.28 * cos(t * 0.067));
    vec2 c1 = vec2(-0.48 * cos(t * 0.043 + 1.3), 0.31 * sin(t * 0.058 + 0.4));
    vec2 c2 = vec2(0.52 * sin(t * 0.033 + 2.1), -0.33 * cos(t * 0.041 + 0.9));
    vec2 c3 = vec2(-0.36 * sin(t * 0.047 + 3.7), -0.27 * sin(t * 0.037 + 2.2));
    vec3 a = copyAt(p, c0, 1.85, t * 0.031);
    vec3 b = copyAt(p, c1, 1.35, -t * 0.044 + 1.7);
    vec3 c = copyAt(p, c2, 2.30, t * 0.022 + 3.1);
    vec3 d = copyAt(p, c3, 1.15, -t * 0.038 + 4.4);
    float w0 = exp(-dot(p - c0, p - c0) * 2.2);
    float w1 = exp(-dot(p - c1, p - c1) * 2.6);
    float w2 = exp(-dot(p - c2, p - c2) * 1.8);
    float w3 = exp(-dot(p - c3, p - c3) * 3.0);
    float k = 0.18;
    vec3 col = (a*(w0+k) + b*(w1+k) + c*(w2+k) + d*(w3+k)) / (w0 + w1 + w2 + w3 + 4.0*k);
    float luma = dot(col, vec3(0.2126, 0.7152, 0.0722));
    col = max(mix(vec3(luma), col, f.w), 0.0);
    col = col * brightness / (1.0 + 0.55 * col);
    if (see > 0.0) col = mix(col, texture(desk, uv).rgb * min(1.0, brightness), see);
    o = vec4(col, 1.0);
}
)";

inline const char* revealFn = R"(
uniform vec4 reveal;  // mode, progress, centre
uniform vec2 view;
float rvHash(vec2 p) { vec3 q = fract(vec3(p.xyx) * 0.1031); q += dot(q, q.yzx + 33.33); return fract((q.x + q.y) * q.z); }
float rvNoise(vec2 p) {
    vec2 i = floor(p), f = fract(p); f = f * f * (3.0 - 2.0 * f);
    return mix(mix(rvHash(i), rvHash(i + vec2(1, 0)), f.x), mix(rvHash(i + vec2(0, 1)), rvHash(i + vec2(1, 1)), f.x), f.y);
}
float revealMask(vec2 s) { // s: top-left origin, 0..1
    float p = reveal.y, asp = view.x / view.y, px = 1.5 / view.y;
    if (p >= 1.0) return 1.0;
    if (p <= 0.0) return 0.0;
    int mode = int(reveal.x + 0.5);
    if (mode == 0) return p;
    vec2 c = vec2(s.x * asp, s.y), from = vec2(reveal.z * asp, reveal.w);
    float far = length(vec2(max(reveal.z, 1.0 - reveal.z) * asp, max(reveal.w, 1.0 - reveal.w)));
    if (mode == 1) { // bloom: a soft pool of light grows from the cover
        float r = p * (far + 0.5);
        return 1.0 - smoothstep(r - 0.5, r, length(c - from));
    }
    if (mode == 2) { // tide: a liquid surface rises, a thinner sheet of it running ahead
        float swell = 4.0 * p * (1.0 - p);
        float w1 = sin(c.x * 3.1 + p * 5.0) * 0.050 + sin(c.x * 6.7 - p * 7.0) * 0.018;
        float w2 = sin(c.x * 2.6 - p * 4.0 + 1.3) * 0.055 + sin(c.x * 5.3 + p * 6.0) * 0.020;
        float body = 1.0 - p * 1.12 + 0.06 + w1 * swell, sheet = body - (0.10 + w2) * swell;
        return max(smoothstep(-px, px, s.y - body), 0.38 * smoothstep(-px, px, s.y - sheet));
    }
    if (mode == 3) { // curtain: two bowed halves part from the middle
        float d = abs(s.x - 0.5) * 2.0, hem = s.y * s.y * 0.34 * (1.0 - p);
        float e = p * 1.16 - hem;
        return 1.0 - smoothstep(e - 0.16, e, d);
    }
    if (mode == 4) { // ink: spreads through paper in uneven tongues
        vec2 q = c * 2.4;
        float n = rvNoise(q + 3.0 * rvNoise(q * 0.7)) * 0.62 + rvNoise(q * 2.7 + 9.0) * 0.26 + rvNoise(q * 6.1) * 0.12;
        float v = length(c - from) / far * 0.62 + n * 0.55, e = p * 1.32;
        return 1.0 - smoothstep(e - 0.15, e, v);
    }
    if (mode == 5) { // iris: one clean circle
        float mid = length(vec2(asp, 1.0)) * 0.5;
        return 1.0 - smoothstep(-px, px, length(c - vec2(asp * 0.5, 0.5)) - p * (mid + 0.01));
    }
    // shutters: slanted slats turn open one after another
    float n = 9.0, x = (c.x + s.y * 0.22) / (asp + 0.22) * n, i = floor(x), f = abs(fract(x) - 0.5) * 2.0;
    float t = clamp(p * 1.7 - i / n * 0.7, 0.0, 1.0);
    t = t * t * (3.0 - 2.0 * t);
    float w = px * n;
    return (1.0 - smoothstep(t * (1.0 + 2.0 * w) - 2.0 * w, t * (1.0 + 2.0 * w), f)) * smoothstep(0.0, 0.12, t);
}
)";

inline const char* presentFs = R"(
in vec2 uv; out vec4 o;
uniform sampler2D src;
uniform vec4 f;   // vignette, alpha, zoom, style
uniform vec4 flatColour;
float hash(vec2 p) { vec3 q = fract(vec3(p.xyx) * 0.1031); q += dot(q, q.yzx + 33.33); return fract((q.x + q.y) * q.z); }
void main() {
    vec2 s = vec2(uv.x, 1.0 - uv.y);
    vec3 col = f.w > 0.5 && f.w < 1.5 ? flatColour.rgb : texture(src, (s - 0.5) / f.z + 0.5).rgb;
    vec2 q = s - 0.5;
    col *= 1.0 - f.x * smoothstep(0.25, 0.85, dot(q, q) * 2.0);
    col += (hash(gl_FragCoord.xy) + hash(gl_FragCoord.xy + 17.17) - 1.0) / 255.0;
    float a = f.y * revealMask(s);
    o = vec4(clamp(col, 0.0, 1.0) * a, a);
}
)";

inline const char* blurFs = R"(
in vec2 uv; out vec4 o;
uniform sampler2D src; uniform vec2 step1;
void main() { // 13-tap gaussian in 7 fetches
    vec3 c = texture(src, uv).rgb * 0.1964825501511404;
    c += (texture(src, uv + step1 * 1.411764705882353).rgb + texture(src, uv - step1 * 1.411764705882353).rgb) * 0.2969069646728344;
    c += (texture(src, uv + step1 * 3.2941176470588234).rgb + texture(src, uv - step1 * 3.2941176470588234).rgb) * 0.09447039785044732;
    c += (texture(src, uv + step1 * 5.176470588235294).rgb + texture(src, uv - step1 * 5.176470588235294).rgb) * 0.010381362401148057;
    o = vec4(c, 1.0);
}
)";

inline const char* uiVs = R"(
layout(location=0) in vec4 rect; layout(location=1) in vec4 uvr; layout(location=2) in vec4 ca;
layout(location=3) in vec4 cb; layout(location=4) in vec4 pp; layout(location=5) in vec4 qq;
uniform vec2 view;
out vec2 local; out vec2 uv; out vec2 uv2; flat out vec2 size; flat out vec4 A; flat out vec4 B; flat out vec4 P; flat out vec4 Q;
void main() {
    vec2 c = vec2(float(gl_VertexID & 1), float(gl_VertexID >> 1));
    int kind = int(pp.w + 0.5);
    float pad = kind == 0 || kind == 6 ? 0.0 : kind == 1 ? max(pp.y * 1.5, 0.0) + 1.0 : 1.0;
    vec2 pos = rect.xy - pad + c * (rect.zw + 2.0 * pad);
    local = c * (rect.zw + 2.0 * pad) - pad;
    uv = mix(uvr.xy, uvr.zw, c);
    uv2 = mix(qq.xy, qq.zw, c);
    size = rect.zw; A = ca; B = cb; P = pp; Q = qq;
    gl_Position = vec4(pos.x / view.x * 2.0 - 1.0, 1.0 - pos.y / view.y * 2.0, 0.0, 1.0);
}
)";

inline const char* uiFs = R"(
in vec2 local; in vec2 uv; in vec2 uv2; flat in vec2 size; flat in vec4 A; flat in vec4 B; flat in vec4 P; flat in vec4 Q;
out vec4 o;
uniform sampler2D atlas; uniform sampler2D fluidTex; uniform sampler2D cov0; uniform sampler2D cov1; uniform sampler2D back; uniform sampler2D img;
uniform float time; uniform float opacity;
uniform vec4 glass;    // refraction, frost, rim, tint
uniform vec4 backRect; // captured area, device px, top-left origin
float box(vec2 p, vec2 b, float r) { vec2 q = abs(p) - b + r; return min(max(q.x, q.y), 0.0) + length(max(q, 0.0)) - r; }
float seg(vec2 p, vec2 a, vec2 b) { vec2 d = b - a, e = p - a; return length(e - d * clamp(dot(e, d) / dot(d, d), 0.0, 1.0)); }
float quad(vec2 p, vec2 a, vec2 b, vec2 c, vec2 d) {
    vec2 v[4]; v[0] = a; v[1] = b; v[2] = c; v[3] = d;
    float m = 1e9; float s = 1.0;
    for (int i = 0, j = 3; i < 4; j = i, i++) {
        vec2 e = v[j] - v[i], w = p - v[i];
        vec2 k = w - e * clamp(dot(w, e) / max(dot(e, e), 1e-6), 0.0, 1.0);
        m = min(m, dot(k, k));
        bvec3 t = bvec3(p.y >= v[i].y, p.y < v[j].y, e.x * w.y > e.y * w.x);
        if (all(t) || all(not(t))) s = -s;
    }
    return s * sqrt(m);
}
float aa(float d) { return clamp(0.5 - d, 0.0, 1.0); }
void main() {
    int kind = int(P.w + 0.5);
    vec2 frag = vec2(gl_FragCoord.x, view.y - gl_FragCoord.y);
    vec2 s = frag / view;
    vec4 c = vec4(0.0);
    vec2 p = local - size * 0.5;
    if (kind == 0) {
        c = mix(A, B, clamp(local.x / size.x, 0.0, 1.0));
        c.a *= texture(atlas, uv).r;
    } else if (kind == 1) {
        float d = box(p, size * 0.5, min(P.x, min(size.x, size.y) * 0.5));
        c = mix(A, B, clamp(local.y / size.y, 0.0, 1.0));
        if (P.y > 0.0) c.a *= 1.0 - smoothstep(-P.y, P.y, d);
        else if (P.z > 0.0) c.a *= aa(abs(d + P.z * 0.5) - P.z * 0.5);
        else c.a *= aa(d);
    } else if (kind == 2) {
        vec2 t = clamp(local / size, 0.0, 1.0);
        float turn = P.z - 1.0, cs = cos(turn), sn = sin(turn);
        if (P.z > 0.5) t = mat2(cs, -sn, sn, cs) * (t - 0.5) + 0.5;
        c = P.y < 0.5 ? texture(cov0, t) : texture(cov1, t);
        if (P.z > 0.5) { // a picture disc: grooves turn with it, the light does not
            float rad = length(p), k = rad / (size.x * 0.5), wide = max(3.0, size.x / 150.0), px = 1.2 / size.x * 2.0;
            float band = smoothstep(0.350, 0.350 + px, k) * (1.0 - smoothstep(0.965 - px, 0.965, k));
            float groove = 0.5 + 0.5 * cos(rad * 6.28318 / wide);
            float gaps = 0.0;
            gaps += 1.0 - smoothstep(0.003, 0.003 + px, abs(k - 0.520));
            gaps += 1.0 - smoothstep(0.003, 0.003 + px, abs(k - 0.665));
            gaps += 1.0 - smoothstep(0.003, 0.003 + px, abs(k - 0.835));
            vec2 dir = p / max(rad, 1e-3);
            float g1 = abs(dot(dir, normalize(vec2(0.62, 0.78)))), g2 = abs(dot(dir, normalize(vec2(-0.30, 0.95))));
            float sheen = pow(g1, 22.0) * 0.30 + pow(g2, 60.0) * 0.16;
            c.rgb *= 1.0 - band * (0.13 + 0.15 * groove + 0.22 * gaps);
            c.rgb += band * sheen * (0.62 + 0.38 * groove) * (1.0 - 0.5 * gaps);
            c.rgb *= 1.0 - 0.45 * (1.0 - smoothstep(0.004, 0.004 + px, abs(k - 0.350)));
            c.rgb = mix(c.rgb, vec3(0.93), 1.0 - smoothstep(0.050, 0.050 + px, k));
            c.rgb = mix(c.rgb, vec3(0.05), 1.0 - smoothstep(0.022, 0.022 + px, k));
        }
        c.a = A.a * aa(box(p, size * 0.5, min(P.x, size.x * 0.5)));
    } else if (kind == 3) {
        float r = min(P.x, min(size.x, size.y) * 0.5);
        float d = box(p, size * 0.5, r);
        float e = 0.75;
        vec2 n = vec2(box(p + vec2(e, 0.0), size * 0.5, r) - box(p - vec2(e, 0.0), size * 0.5, r),
                      box(p + vec2(0.0, e), size * 0.5, r) - box(p - vec2(0.0, e), size * 0.5, r));
        n /= max(length(n), 1e-4);
        // The rim is a quarter-round bevel: light bends hardest at the edge.
        float width = max(6.0, min(r, min(size.x, size.y) * 0.5) * 0.62);
        float x = clamp(-d / width, 0.0, 1.0);
        float slope = pow(1.0 - x, 2.4);
        vec2 shift = -n * slope * glass.x * width * 1.9;
        vec3 bg;
        if (P.y > 0.5) { // above other content: refract the captured picture
            vec2 t = (frag + shift * 0.7 - backRect.xy) / backRect.zw;
            bg = texture(back, vec2(t.x, 1.0 - t.y)).rgb;
            bg = mix(bg, texture(fluidTex, s).rgb, 0.35);
            // Vibrant and deep: colour survives, bright letters behind do not.
            float vl = dot(bg, vec3(0.3, 0.6, 0.1));
            bg = max(mix(vec3(vl), bg, 1.45), 0.0);
            bg = bg / (1.0 + 1.15 * vl) * mix(0.66, 1.05, slope) + 0.022;
        } else {
            vec2 t = s + shift * 5.0 / view;
            bg.r = texture(fluidTex, t - n * slope * 0.012).r;
            bg.g = texture(fluidTex, t).g;
            bg.b = texture(fluidTex, t + n * slope * 0.012).b;
            float l = dot(bg, vec3(0.3, 0.6, 0.1));
            bg = mix(bg, mix(vec3(l), bg, 0.75) * 0.92 + 0.05, glass.y);
        }
        vec2 key = normalize(vec2(-0.55, -0.83));
        float lit = pow(max(dot(n, key), 0.0), 2.2) + 0.55 * pow(max(dot(n, -key), 0.0), 3.0);
        float near = 0.0, sheen = 0.0;
        if (Q.z > 0.001) { // the pointer carries a light along the glass
            vec2 l = Q.xy - local;
            near = exp(-dot(l, l) / (size.y * size.y * 0.55)) * Q.z;
            sheen = exp(-dot(l, l) / (size.y * size.y * 0.30)) * Q.z;
            lit += near * 1.35;
        }
        float px = max(1.0, view.y / 1080.0);
        float line = smoothstep(px * 1.6, 0.0, abs(d + px * 0.75));
        float inner = pow(1.0 - x, 5.0);
        vec3 col;
        if (P.z > 0.5) { // controls and menus: light only where it would catch
            float wrap = pow(max(dot(n, key), 0.0), 1.6) + 0.42 * pow(max(dot(n, -key), 0.0), 2.4) + near * 0.9;
            col = bg * (1.0 + 0.16 * slope) + (P.y > 0.5 ? 0.0 : glass.w * 0.42) + Q.w * 0.10;
            col += glass.z * (line * (0.05 + 0.46 * wrap) + inner * 0.10 * wrap);
        } else {
            col = bg * (1.0 + 0.10 * slope) + glass.w * (0.75 - 0.35 * local.y / size.y) + Q.w * 0.10;
            col += glass.z * (line * (0.20 + 0.62 * lit) + inner * 0.13 * lit);
        }
        col += sheen * 0.075;
        c = vec4(col, A.a * aa(d));
    } else if (kind == 4) { // rounded triangle, P.x = -1 points left
        vec2 q = vec2(p.x * P.x, abs(p.y)) / size.y;
        float k = 0.085;
        float d = quad(q, vec2(-0.5 + k, -0.46 + k), vec2(0.5 - k, 0.0), vec2(0.5 - k, 0.0), vec2(-0.5 + k, 0.46 - k)) - k;
        c = A; c.a *= aa(d * size.y);
    } else if (kind == 5) { // play morphs into pause; P.x is 0 play .. 1 pause
        vec2 q = p / size.y;
        float t = P.x, k = mix(0.075, 0.055, t);
        // Halves of the triangle become the two bars.
        vec2 a0 = mix(vec2(-0.40, -0.47), vec2(-0.36, -0.42), t), a1 = mix(vec2(0.055, -0.235), vec2(-0.11, -0.42), t);
        vec2 a2 = mix(vec2(0.055, 0.235), vec2(-0.11, 0.42), t), a3 = mix(vec2(-0.40, 0.47), vec2(-0.36, 0.42), t);
        vec2 b0 = mix(vec2(-0.02, -0.274), vec2(0.11, -0.42), t), b1 = mix(vec2(0.51, 0.0), vec2(0.36, -0.42), t);
        vec2 b2 = mix(vec2(0.51, 0.0), vec2(0.36, 0.42), t), b3 = mix(vec2(-0.02, 0.274), vec2(0.11, 0.42), t);
        vec2 ca = (a0 + a1 + a2 + a3) * 0.25, cb = (b0 + b1 + b2 + b3) * 0.25;
        #define IN(v, m) (v - sign(v - m) * k)
        float da = quad(q, a0 + vec2(k, k * mix(1.35, 1.0, t)), a1 + vec2(-k * t, k), a2 + vec2(-k * t, -k), a3 + vec2(k, -k * mix(1.35, 1.0, t))) - k;
        float db = quad(q, b0 + vec2(k * t, k), b1 + vec2(-k * mix(2.0, 1.0, t), k * t), b2 + vec2(-k * mix(2.0, 1.0, t), -k * t), b3 + vec2(k * t, -k)) - k;
        c = A; c.a *= aa(min(da, db) * size.y);
    } else if (kind == 6) { // solid glass numerals
        float m = texture(atlas, uv).r;
        vec2 px = 1.0 / vec2(textureSize(atlas, 0));
        float h = texture(atlas, uv2).r;
        vec2 g = vec2(texture(atlas, uv2 + vec2(px.x, 0.0)).r - texture(atlas, uv2 - vec2(px.x, 0.0)).r,
                      texture(atlas, uv2 + vec2(0.0, px.y)).r - texture(atlas, uv2 - vec2(0.0, px.y)).r);
        float gl = length(g);
        vec2 n = -g / max(gl, 1e-4);
        // Flat clear glass with a thin polished edge, not a round tube.
        float edge = smoothstep(0.86, 0.50, h);
        float rim = smoothstep(0.66, 0.50, h);
        vec2 t = s + n * edge * 0.115 * vec2(view.y / view.x, 1.0) * (0.35 + glass.x);
        vec3 bg = vec3(texture(fluidTex, t - n * edge * 0.016).r, texture(fluidTex, t).g, texture(fluidTex, t + n * edge * 0.016).b);
        vec2 key = normalize(vec2(-0.5, -0.86));
        float lit = pow(max(dot(n, key), 0.0), 1.7) + 0.45 * pow(max(dot(n, -key), 0.0), 2.6);
        float lum = dot(bg, vec3(0.3, 0.6, 0.1));
        vec3 col = mix(vec3(lum), bg, 1.25) * 1.18 + 0.20 + rim * lit * (0.22 + 0.42 * glass.z) + edge * 0.05;
        c = vec4(col, m * A.a);
    } else if (kind == 7) { // wave: P.x phase, P.y amplitude, P.z thickness
        float y = sin(local.x / (size.y * 0.62) + P.x) * P.y * smoothstep(0.0, size.y, local.x) * smoothstep(0.0, size.y * 0.6, size.x - local.x);
        float slope2 = cos(local.x / (size.y * 0.62) + P.x) * P.y / (size.y * 0.62);
        float h2 = P.z * 0.5;
        float cx = clamp(local.x, h2, max(h2, size.x - h2));
        float d = local.x == cx ? abs(p.y - y) / sqrt(1.0 + slope2 * slope2) : length(vec2(local.x - cx, p.y - y));
        c = mix(A, B, clamp(local.x / size.x, 0.0, 1.0)); c.a *= aa(d - h2);
    } else if (kind == 8) {
        vec2 t = local / size;
        c = texture(img, vec2(t.x, 1.0 - t.y));
        c.a = A.a * aa(box(p, size * 0.5, P.x));
    } else { // loading shimmer
        float d = box(p, size * 0.5, P.x);
        float x = (local.x + local.y * 0.33) / (size.x * 1.33) * 2.2 - P.y * 3.4 + 0.6;
        c = A; c.a = (A.a + B.a * exp(-x * x * 9.0)) * aa(d);
    }
    float a = c.a * opacity * revealMask(s);
    o = vec4(clamp(c.rgb, 0.0, 1.0) * a, a);
}
)";
}
