// Draws the wallpapers of Wavy OS from mathematics alone: every scene is ray-marched or shaded from noise, no photos are used.
// Usage: wavy-wallpaper SCENE WIDTH HEIGHT OUT.jpg [SEED] [SAMPLES]    A different seed gives a different picture of the same place.
#include <math.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STBI_WRITE_NO_STDIO
#include <stb_image_write.h>

typedef struct { float x, y, z; } V;
static inline V v(float x, float y, float z) { return (V){x, y, z}; }
static inline V add(V a, V b) { return v(a.x + b.x, a.y + b.y, a.z + b.z); }
static inline V sub(V a, V b) { return v(a.x - b.x, a.y - b.y, a.z - b.z); }
static inline V mul(V a, float k) { return v(a.x * k, a.y * k, a.z * k); }
static inline V vv(V a, V b) { return v(a.x * b.x, a.y * b.y, a.z * b.z); }
static inline V mad(V a, V d, float t) { return add(a, mul(d, t)); }
static inline float dot(V a, V b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
static inline V cross(V a, V b) { return v(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x); }
static inline V norm(V a) { return mul(a, 1 / sqrtf(dot(a, a) + 1e-20f)); }
static inline float cl(float x, float a, float b) { return x < a ? a : x > b ? b : x; }
static inline float sat(float x) { return cl(x, 0, 1); }
static inline float mixf(float a, float b, float t) { return a + (b - a) * t; }
static inline V mix(V a, V b, float t) { return add(mul(a, 1 - t), mul(b, t)); }
static inline float step3(float a, float b, float x) { x = sat((x - a) / (b - a)); return x * x * (3 - 2 * x); }
static inline V hex(uint32_t c) { return v(powf((c >> 16 & 255) / 255.f, 2.2f), powf((c >> 8 & 255) / 255.f, 2.2f), powf((c & 255) / 255.f, 2.2f)); }
static inline V reflect(V d, V n) { return mad(d, n, -2 * dot(d, n)); }

static uint32_t seed = 1; static float ox, oz; // the seed moves the place that is looked at
static inline uint32_t mixbits(uint32_t h) { h ^= h >> 15; h *= 0x85ebca6bu; h ^= h >> 13; h *= 0xc2b2ae35u; return h ^ h >> 16; }
static inline float h2(int x, int y) { return mixbits((uint32_t)x * 0x9e3779b1u ^ (uint32_t)y * 0x7f4a7c15u ^ seed * 0x632be5abu) * (1 / 4294967296.f); }
static inline float h3(int x, int y, int z) { return h2(x + z * 7919, y - z * 104729); }
static float noise(float x, float y) { float fx = floorf(x), fy = floorf(y); int i = (int)fx, j = (int)fy; x -= fx; y -= fy; float u = x * x * x * (x * (x * 6 - 15) + 10), w = y * y * y * (y * (y * 6 - 15) + 10); return mixf(mixf(h2(i, j), h2(i + 1, j), u), mixf(h2(i, j + 1), h2(i + 1, j + 1), u), w); }
static float noise3(V p) { float fx = floorf(p.x), fy = floorf(p.y), fz = floorf(p.z); int i = (int)fx, j = (int)fy, k = (int)fz; float x = p.x - fx, y = p.y - fy, z = p.z - fz; x = x * x * (3 - 2 * x); y = y * y * (3 - 2 * y); z = z * z * (3 - 2 * z);
  float a = mixf(mixf(h3(i, j, k), h3(i + 1, j, k), x), mixf(h3(i, j + 1, k), h3(i + 1, j + 1, k), x), y), b = mixf(mixf(h3(i, j, k + 1), h3(i + 1, j, k + 1), x), mixf(h3(i, j + 1, k + 1), h3(i + 1, j + 1, k + 1), x), y); return mixf(a, b, z); }
static float fbm(float x, float y, int n) { float s = 0, a = 0.5f; for (int i = 0; i < n; i++) { s += a * noise(x, y); float t = 1.6f * x + 1.2f * y; y = -1.2f * x + 1.6f * y; x = t; a *= 0.5f; } return s; }
static float fbm3(V p, int n) { float s = 0, a = 0.5f; for (int i = 0; i < n; i++) { s += a * noise3(p); p = v(p.x * 2.02f + 7.1f, p.y * 2.03f + 1.7f, p.z * 2.01f + 3.3f); a *= 0.5f; } return s; }

typedef struct { V o, d; float u, w; } Ray; // u, w: position on the picture, -aspect..aspect and -1..1
static Ray look(V o, V at, float zoom, float u, float w) { V f = norm(sub(at, o)), r = norm(cross(f, v(0, 1, 0))), up = cross(r, f); return (Ray){o, norm(add(mul(f, zoom), add(mul(r, u), mul(up, w)))), u, w}; }
static V stars(V d, float amount) { V c = {0, 0, 0}; for (int l = 0; l < 3; l++) { float s = 130 + l * 110; float a = atan2f(d.x, d.z) * s * 0.5f, b = asinf(cl(d.y, -1, 1)) * s * 0.5f; int i = (int)floorf(a), j = (int)floorf(b); float r = h2(i + l * 971, j); if (r > amount) continue;
    float px = h2(i, j + 311 + l) * 0.6f + 0.2f, py = h2(i + 733, j + l) * 0.6f + 0.2f, dx = a - i - px, dy = b - j - py, m = powf(h2(i + 17, j + 91), 6) * 2.2f + 0.22f, g = expf(-(dx * dx + dy * dy) * 90) * m; c = add(c, mul(mix(hex(0xffd9b8), hex(0xbcd4ff), h2(i + 5, j + 7)), g)); } return c; }

// ---- 1. sea at sunset
static float wave(float x, float z, int n) { float s = 0, a = 0.62f, f = 0.17f; for (int i = 0; i < n; i++) { float t = i * 2.4f + 0.6f, dx = cosf(t), dz = sinf(t); float q = (x * dx + z * dz) * f + noise(x * f * 0.7f + i * 9, z * f * 0.7f) * 3.2f; s += a * (expf(1.5f * sinf(q) - 1.5f) - 0.42f); a *= 0.56f; f *= 1.72f; } return s; }
static V sunset_sky(V d) { V sun = norm(v(0.34f, 0.055f, 1)); float y = fmaxf(d.y, 0), s = fmaxf(dot(d, sun), 0); V c = mix(hex(0xff9a5c), hex(0xe0608a), step3(0, 0.16f, y)); c = mix(c, hex(0x6a4aa8), step3(0.1f, 0.4f, y)); c = mix(c, hex(0x1f2a66), step3(0.3f, 0.95f, y));
  c = add(c, mul(hex(0xffb060), 0.75f * powf(s, 14))); c = add(c, mul(hex(0xffd090), 1.3f * powf(s, 160)));
  if (d.y > 0.004f) { float k = 1 / (d.y + 0.09f), a = fbm(d.x * k * 1.5f + ox, d.z * k * 0.62f + oz, 7), b = fbm(d.x * k * 1.5f + ox + 0.35f * sun.x + 0.12f, d.z * k * 0.62f + oz + 0.3f, 7), m = step3(0.5f, 0.78f, a) * step3(0.004f, 0.07f, d.y); float lit = sat((a - b) * 3.2f + 0.45f); V cc = mix(hex(0x5a3a78), mix(hex(0xff8a5a), hex(0xffd6a0), powf(s, 5)), lit); c = mix(c, cc, m * 0.85f); }
  return add(c, mul(hex(0xfff2d8), 9 * step3(0.99955f, 0.99978f, s))); }
static V sea(Ray r) { V d = r.d; if (d.y > -0.0008f) return sunset_sky(d); float t = (r.o.y - 1.1f) / -d.y, t1 = (r.o.y + 0.7f) / -d.y; if (t < 0) t = 0; float dt = (t1 - t) / 48, h = 0; V p = r.o; for (int i = 0; i < 48; i++) { p = mad(r.o, d, t); h = p.y - wave(p.x + ox, p.z + oz, 4) * 0.9f; if (h < 0.002f * t) break; t += fmaxf(dt * 0.35f, h * 0.55f); if (t > t1) { t = t1; break; } }
  p = mad(r.o, d, t); float e = 0.004f + t * 0.0011f, a = wave(p.x + ox, p.z + oz, 9), fade = 1 / (1 + t * t * 0.00016f); V n = norm(v((a - wave(p.x + e + ox, p.z + oz, 9)) / e * 0.62f * fade, 1, (a - wave(p.x + ox, p.z + e + oz, 9)) / e * 0.62f * fade)); V q = reflect(d, n); q.y = fabsf(q.y) + 0.005f; q = norm(q);
  float f = 0.03f + 0.97f * powf(1 - sat(-dot(n, d)), 5); V deep = add(hex(0x0c2348), mul(hex(0x2a7a8c), 0.42f * sat(a + 0.45f))); V c = mix(deep, sunset_sky(q), f * 0.92f); V sun = norm(v(0.34f, 0.055f, 1)); c = add(c, mul(hex(0xffb070), 0.9f * powf(sat(dot(q, sun)), 190))); return mix(c, sunset_sky(v(d.x, 0.002f, d.z)), 1 - expf(-t * 0.0035f)); }

// ---- terrain shared by several scenes
typedef float (*Height)(float, float, int);
static float march(Height f, V o, V d, float t, float far, float top, int n) { float last = 0, lt = t; for (int i = 0; i < 420 && t < far; i++) { V p = mad(o, d, t); if (p.y > top && d.y >= 0) return -1; float h = p.y - f(p.x, p.z, n); if (h < 0.0006f * t) return h < 0 && last > 0 ? mixf(lt, t, last / (last - h)) : t; last = h; lt = t; t += fmaxf(h * 0.42f, 0.0016f * t); } return -1; }
static V slope(Height f, V p, float e, int n) { return norm(v(f(p.x - e, p.z, n) - f(p.x + e, p.z, n), 2 * e, f(p.x, p.z - e, n) - f(p.x, p.z + e, n))); }
static float shade(Height f, V p, V l, float far, float soft, int n) { float r = 1, t = 0.04f; for (int i = 0; i < 60 && t < far; i++) { V q = mad(p, l, t); float h = q.y - f(q.x, q.z, n); if (h < 0) return 0; r = fminf(r, soft * h / t); t += fmaxf(0.03f, h * 0.6f); } return sat(r); }

// ---- 2. mountains in the morning mist
static float peaks(float x, float z, int n) { x = x * 0.21f + ox; z = z * 0.21f + oz; float s = 0, a = 0.5f, w = 1; for (int i = 0; i < n; i++) { float k = 1 - fabsf(2 * noise(x, z) - 1); k *= k; s += a * k * w; w = sat(k * 1.5f); float t = 1.6f * x + 1.2f * z; z = -1.2f * x + 1.6f * z; x = t; a *= 0.48f; } return s * 4.1f - 1.1f; }
static V dawn_sky(V d, V sun) { float y = fmaxf(d.y, 0), s = sat(dot(d, sun)); V c = mix(hex(0xffdcb4), hex(0xb9cfe8), step3(0, 0.22f, y)); c = mix(c, hex(0x5d8fd0), step3(0.12f, 0.75f, y)); c = add(c, mul(hex(0xffc890), 0.55f * powf(s, 7))); float k = 1 / (d.y + 0.16f), a = fbm(d.x * k * 1.7f + ox, d.z * k * 1.1f + oz, 7); return mix(c, hex(0xfff0e2), step3(0.5f, 0.85f, a) * 0.6f * step3(0.01f, 0.1f, d.y)); }
static V mountains(Ray r) { V sun = norm(v(-0.62f, 0.3f, 0.55f)), sky = dawn_sky(r.d, sun); float t = march(peaks, r.o, r.d, 0.4f, 90, 4.2f, 7); V c = sky; float far = t > 0 ? t : 90;
  if (t > 0) { V p = mad(r.o, r.d, t), n = slope(peaks, p, 0.0012f * t + 0.004f, 11), big = slope(peaks, p, 0.12f, 6); float sh = shade(peaks, add(p, v(0, 0.02f, 0)), sun, 8, 9, 6), df = sat(dot(n, sun)) * sh; float grain = fbm(p.x * 9, p.z * 9 + p.y * 7, 4); V rock = mix(hex(0x4a4550), hex(0x8a7a72), grain); V green = mix(hex(0x24402c), hex(0x4c6a34), grain); V m = mix(rock, green, step3(0.72f, 0.86f, big.y) * step3(1.5f, 0.6f, p.y)); m = mix(m, hex(0xf2f6ff), step3(1.35f, 2.0f, p.y + grain * 0.7f) * step3(0.5f, 0.68f, n.y));
    c = vv(m, add(mul(hex(0xffd2a0), 2.9f * df), add(mul(hex(0x86aee6), 0.62f * (0.5f + 0.5f * n.y)), mul(hex(0xffc9a0), 0.12f * sat(-n.x))))); c = mix(c, mix(hex(0xa9c2e2), hex(0xffd9b4), powf(sat(dot(r.d, sun)), 3)), 1 - expf(-t * 0.028f)); }
  float dens = 0, st = far / 34; for (int i = 0; i < 34; i++) { float q = (i + h2((int)(r.u * 4000), (int)(r.w * 4000) + i)) * st; V p = mad(r.o, r.d, q); float low = step3(0.55f, -0.65f, p.y - 0.3f * fbm(p.x * 0.35f + 3, p.z * 0.35f, 3)); if (low > 0) dens += low * fbm3(v(p.x * 0.7f, p.y * 1.7f, p.z * 0.7f), 4) * st * 0.62f; }
  return mix(c, mix(hex(0xe6edf6), hex(0xffe6cc), powf(sat(dot(r.d, sun)), 2)), 1 - expf(-dens * 0.5f)); }

// ---- 3. northern lights above a lake
static float ridge(float a) { return 0.055f + 0.17f * powf(fbm(a * 2.1f + ox, 3.3f, 7), 1.6f) + 0.02f * fbm(a * 14 + ox, 9, 5); }
static V night(V d) { float y = d.y; V c = mix(hex(0x0f3550), hex(0x050a22), step3(0, 0.6f, y)); c = add(c, stars(d, 0.075f)); V glow = {0, 0, 0}; if (y > 0.015f) for (int i = 0; i < 64; i++) { float t = (0.75f + powf(i + h2((int)(d.x * 5000), (int)(y * 5000)), 1.35f) * 0.0024f) / (y * 1.8f + 0.36f); V p = mul(d, t * 6.4f); float q = fbm(p.x * 0.28f + ox + 0.8f * noise(p.z * 0.16f, 4), p.z * 0.085f + oz, 3), b = expf(-powf((q - 0.44f) * 21, 2)), ray = 0.35f + 0.65f * noise(p.x * 3.1f + q * 6, p.z * 1.2f), k = i / 63.f; V col = mix(hex(0x38ff9e), mix(hex(0x36c8ff), hex(0xc04cff), step3(0.4f, 1, k)), step3(0.12f, 0.75f, k)); glow = add(glow, mul(col, b * ray * expf(-k * 2.3f) * step3(0, 0.06f, k))); } return add(c, mul(glow, 0.145f * step3(0.015f, 0.14f, y))); }
static V aurora(Ray r) { V d = r.d; float a = atan2f(d.x, d.z), rip = 0; bool water = d.y < 0; if (water) { float t = 1 / fmaxf(-d.y, 0.002f); rip = (fbm(d.x * t * 1.7f, d.z * t * 7.5f, 5) - 0.48f) * 0.13f * sat(-d.y * 7); d.y = -d.y + rip; if (d.y < 0.001f) d.y = 0.001f; d = norm(d); a = atan2f(d.x, d.z) + rip * 0.25f; }
  V c; float h = ridge(a), h1 = ridge(a * 0.8f + 5) * 1.25f; if (d.y < h) { float n = fbm(a * 34, d.y * 60, 5); c = mix(hex(0x071420), hex(0x173247), sat((h - d.y) * -4 + 0.42f) * n + 0.08f); float snow = step3(0.5f, 0.62f, n + (d.y - h * 0.62f) * 4); c = mix(c, hex(0x35627a), snow * 0.55f); } else if (d.y < h1) c = mix(hex(0x0f2e42), hex(0x205066), fbm(a * 22, d.y * 40, 4)); else c = night(d);
  c = add(c, mul(hex(0x2f8a7a), 0.16f * expf(-fabsf(d.y) * 26))); if (water) { c = mul(c, 0.72f - 0.3f * sat(-r.d.y * 1.7f)); c = add(c, mul(hex(0x06182a), 0.4f)); } return c; }

// ---- 4. dunes
static float dunes(float x, float z, int n) { x += ox * 5; z += oz * 5; float w = 1.5f * noise(x * 0.11f, z * 0.13f), q = x * 0.2f + 0.5f * noise(x * 0.09f + 9, z * 0.17f) * 4 + z * 0.07f, k = q - floorf(q), s = k < 0.72f ? step3(0, 1, k / 0.72f) : 1 - powf((k - 0.72f) / 0.28f, 0.82f); float amp = 0.65f + noise(floorf(q) * 3.1f + 2, z * 0.06f) * 1.15f, h = w + s * amp; float edge = step3(0, 0.12f, k) * step3(0, 0.12f, 1 - k); (void)edge; if (n > 5) { float rp = sinf((x * 0.75f + z * 0.24f) * 15 + 7 * noise(x * 0.8f, z * 0.8f)); h += rp * 0.0065f; } return h; }
static V dune(Ray r) { V sun = norm(v(-0.8f, 0.3f, 0.36f)); float y = fmaxf(r.d.y, 0), s = sat(dot(r.d, sun)); V sky = mix(hex(0xffd3a1), hex(0x8fb6d6), step3(0, 0.36f, y)); sky = mix(sky, hex(0x3e78b8), step3(0.2f, 0.9f, y)); sky = add(sky, mul(hex(0xffd8a0), 0.45f * powf(s, 6))); float t = march(dunes, r.o, r.d, 0.3f, 110, 4.4f, 4); if (t < 0) { float k = 1 / (r.d.y + 0.2f); return mix(sky, hex(0xfff0de), 0.5f * step3(0.5f, 0.85f, fbm(r.d.x * k * 0.8f + 4, r.d.z * k * 2.4f, 7)) * step3(0.02f, 0.2f, y)); }
  V p = mad(r.o, r.d, t), n = slope(dunes, p, 0.004f + 0.0012f * t, t < 26 ? 6 : 4); float sh = shade(dunes, add(p, v(0, 0.02f, 0)), sun, 9, 26, 4), df = sat(dot(n, sun)) * sh, sp = powf(sat(dot(reflect(r.d, n), sun)), 18) * sh; V m = mix(hex(0xd98a4a), hex(0xeaa565), fbm(p.x * 0.6f, p.z * 0.6f, 4)); m = mul(m, 0.95f + 0.1f * h2((int)(p.x * 260), (int)(p.z * 260)));
  V c = vv(m, add(mul(hex(0xffd9a4), 2.5f * df), add(mul(hex(0x7fa2dc), 0.34f * (0.6f + 0.4f * n.y)), mul(hex(0xd8743c), 0.2f)))); c = add(c, mul(hex(0xffdca8), 0.22f * sp)); return mix(c, mix(hex(0xf4c092), hex(0xffd9a4), s), 1 - expf(-powf(t * 0.021f, 1.4f))); }

// ---- 5. a ringed planet
static V planet(Ray r) { V d = r.d, c = stars(d, 0.1f); float a = fbm3(v(d.x * 2.3f + ox, d.y * 2.3f, d.z * 2.3f), 7), b = fbm3(v(d.x * 3.4f + 7, d.y * 3.4f + oz, d.z * 3.4f + a * 1.6f), 7), band = expf(-powf(d.y * 1.35f - d.x * 0.62f + 0.06f, 2) * 7); c = mul(c, 1.1f); c = add(c, mul(hex(0x4a2a9c), 0.85f * band * step3(0.34f, 0.76f, a))); c = add(c, mul(hex(0xd0407c), 0.62f * band * step3(0.46f, 0.8f, b))); c = add(c, mul(hex(0x1c5cb0), 0.42f * step3(0.4f, 0.82f, a * 0.5f + b * 0.55f))); c = add(c, hex(0x04050e));
  V o = r.o, ctr = v(1.25f, -0.12f, 6.2f), oc = sub(o, ctr), sun = norm(v(-0.82f, 0.42f, -0.5f)); float R = 1.55f, B = dot(oc, d), C = dot(oc, oc) - R * R, D = B * B - C, tp = 1e9f, near = sqrtf(fmaxf(dot(oc, oc) - B * B, 0)); V ax = norm(v(0.28f, 1, -0.36f));
  if (D > 0 && B < 0) { tp = -B - sqrtf(D); V p = mul(sub(mad(o, d, tp), ctr), 1 / R); float lat = dot(p, ax), w = fbm3(v(p.x * 2.2f, lat * 7, p.z * 2.2f), 5), q = lat * 5.4f + w * 1.2f, m = 0.5f + 0.5f * sinf(q * 3.1f) * (0.65f + 0.35f * sinf(q * 7.7f)); V base = mix(hex(0xf0c08a), hex(0xb8613e), m); base = mix(base, hex(0xfff0d8), step3(0.55f, 0.85f, fbm3(v(p.x * 5, lat * 22, p.z * 5), 5))); float df = sat(dot(p, sun) * 1.1f + 0.05f), rim = powf(1 - sat(-dot(p, d)), 3.2f);
    V sp = mad(ctr, p, R); float tt = -dot(sub(sp, ctr), ax) / dot(sun, ax); if (tt > 0) { V q2 = sub(mad(sp, sun, tt), ctr); float rr = sqrtf(dot(q2, q2)) / R; df *= 1 - 0.75f * step3(1.28f, 1.36f, rr) * step3(2.34f, 2.2f, rr) * (0.5f + 0.5f * noise(rr * 34, 2)); }
    V pc = add(mul(base, 1.55f * df), mul(hex(0x7fa8ff), rim * (0.14f + 0.8f * df))); c = mix(c, pc, step3(0, 0.012f, D)); }
  else c = add(c, mul(hex(0x86a8ff), 0.42f * expf(-(near - R) * 9) * sat(0.45f + 0.55f * dot(norm(sub(mad(o, d, -B), ctr)), sun))));
  float tr = -dot(oc, ax) / dot(d, ax); if (tr > 0 && tr < tp) { V p = sub(mad(o, d, tr), ctr); float rr = sqrtf(dot(p, p)) / R; if (rr > 1.28f && rr < 2.36f) { float g = 0.35f + 0.65f * noise(rr * 34, 2); g *= 0.55f + 0.45f * noise(rr * 130, 5); g *= step3(1.28f, 1.34f, rr) * step3(2.36f, 2.28f, rr) * (1 - 0.86f * step3(0.03f, 0.012f, fabsf(rr - 1.96f))); float B2 = dot(p, sun), q = dot(p, p) - B2 * B2; float lit = B2 < 0 ? step3(R * R * 0.92f, R * R * 1.06f, q) : 1; c = mix(c, mul(mix(hex(0xe8c49a), hex(0xfff0de), noise(rr * 20, 8)), 0.06f + 0.95f * lit), g * 0.88f); } } return c; }

// ---- 6. folds of silk
static float cloth(float x, float y) { float a = 0.55f, wx = fbm(x * 0.5f + ox, y * 0.5f, 2), wy = fbm(x * 0.5f + 5.2f, y * 0.5f + 1.3f + oz, 2); x += 1.9f * (wx - 0.5f); y += 1.9f * (wy - 0.5f); float q = x * cosf(a) + y * sinf(a), k = -x * sinf(a) + y * cosf(a); float g = sinf(q * 3.4f + 1.5f * sinf(k * 0.9f + ox)), m = sinf(q * 7.1f + 2.0f * sinf(k * 1.2f + 2)); return 0.34f * g * fabsf(g) + 0.3f * sinf(q * 1.6f + k * 0.5f) + 0.1f * m * fabsf(m); }
static V silk(Ray r) { float x = r.u * 1.25f, y = r.w * 1.25f, e = 0.0035f, h = cloth(x, y); V n = norm(v((h - cloth(x + e, y)) / e * 0.62f, (h - cloth(x, y + e)) / e * 0.62f, 1)), l = norm(v(-0.5f, 0.72f, 0.62f)), l2 = norm(v(0.8f, -0.3f, 0.5f)); float q = sat(0.5f + 0.34f * r.u / 1.78f + 0.42f * r.w * 0.6f + 0.2f * h); V c = mix(hex(0x2a1a8c), hex(0x8a3ae0), step3(0, 0.45f, q)); c = mix(c, hex(0xff5a8c), step3(0.42f, 0.75f, q)); c = mix(c, hex(0xffb25a), step3(0.72f, 1, q)); float d = sat(dot(n, l)), d2 = sat(dot(n, l2)), s = powf(sat(dot(n, norm(add(l, v(0, 0, 1))))), 46), f = powf(1 - n.z, 2.2f); V o = mul(c, 0.16f + 1.25f * d); o = add(o, vv(hex(0x4a7aff), mul(c, 0.8f * d2))); o = add(o, mul(hex(0xffe6d8), 0.42f * s)); return add(o, mul(c, 0.5f * f)); }

// ---- 7. glossy marbles on a bright floor
typedef struct { V c; float r; V col; float gloss; } Ball;
static Ball balls[26]; static int nball;
static void place(void) { static const uint32_t pal[] = {0xff5f6d, 0xffc371, 0x36d1c4, 0x5b86e5, 0xa044ff, 0xf6f7fb, 0xffd84d, 0x2f3a8f}; nball = 0; for (int i = 0; nball < 26 && i < 4000; i++) { float r = nball < 6 ? 0.8f + h2(i, 1) * 0.5f : 0.2f + h2(i, 1) * 0.4f; V c = v((h2(i, 2) - 0.5f) * 10.5f, r, 0.4f + h2(i, 3) * 7); bool ok = true; for (int k = 0; k < nball && ok; k++) { V q = sub(c, balls[k].c); ok = sqrtf(dot(q, q)) > r + balls[k].r + 0.04f; } if (ok) balls[nball++] = (Ball){c, r, hex(pal[(int)(h2(i, 4) * 7.99f)]), h2(i, 5)}; } }
static float hit(V o, V d, V *n, int *id) { float best = 1e9f; *id = -2; if (d.y < 0) { best = -o.y / d.y; *id = -1; *n = v(0, 1, 0); } for (int i = 0; i < nball; i++) { V q = sub(o, balls[i].c); float b = dot(q, d), D = b * b - dot(q, q) + balls[i].r * balls[i].r; if (D > 0) { float t = -b - sqrtf(D); if (t > 0.001f && t < best) { best = t; *id = i; *n = mul(sub(mad(o, d, t), balls[i].c), 1 / balls[i].r); } } } return best; }
static V room(V d) { V c = mix(hex(0xffd2e2), hex(0x9dbdff), step3(-0.05f, 0.6f, d.y)); float s = step3(0.86f, 0.93f, dot(d, norm(v(-0.5f, 0.8f, -0.25f)))); return add(c, mul(hex(0xfff6ea), 2.6f * s)); }
static float open_sky(V p, V n) { float o = 1; for (int i = 0; i < nball; i++) { V q = sub(balls[i].c, p); float d = sqrtf(dot(q, q)), k = balls[i].r / d; if (d > balls[i].r + 0.0005f) o *= 1 - sat(dot(n, mul(q, 1 / d)) * 0.5f + 0.5f * k) * k * k; } return o; }
static float soft_sun(V p, V l) { float s = 1; for (int i = 0; i < nball; i++) { V q = sub(balls[i].c, p); float b = dot(q, l); if (b > 0) { float d = sqrtf(fmaxf(dot(q, q) - b * b, 0)); s *= step3(-0.13f * b - 0.02f, 0.13f * b + 0.02f, d - balls[i].r); } } return s; }
static V marbles(Ray r) { V o = r.o, d = r.d, w = v(1, 1, 1), c = v(0, 0, 0), l = norm(v(-0.5f, 0.8f, -0.25f)); for (int k = 0; k < 4; k++) { V n = {0, 1, 0}; int id; float t = hit(o, d, &n, &id); if (id == -2 || t > 60) { c = add(c, vv(w, room(d))); break; } V p = mad(o, d, t); V m = id < 0 ? hex(0xf4eef8) : balls[id].col; float f = 0.04f + 0.96f * powf(1 - sat(-dot(n, d)), 5), sh = soft_sun(mad(p, n, 0.002f), l), ao = open_sky(p, n); if (id < 0) f *= 0.55f;
    V lit = vv(m, add(mul(hex(0xfff0dc), 0.78f * sat(dot(n, l)) * sh), mul(hex(0xd4e0ff), 0.62f * ao * (0.72f + 0.28f * n.y)))); if (id >= 0) lit = add(lit, mul(m, 0.12f * sat(-n.y) + 0.05f)); if (id < 0) lit = mix(lit, room(v(d.x, 0, d.z)), 1 - expf(-powf(t * 0.052f, 2))); c = add(c, vv(w, mul(lit, 1 - f))); w = mul(w, f); d = reflect(d, n); o = mad(p, n, 0.002f); } return c; }

// ---- 8. green hills under a blue sky
static float hills(float x, float z, int n) { x += ox * 3; z += oz * 3; return 4.6f * fbm(x * 0.075f, z * 0.075f, 2) + 0.42f * noise(x * 0.27f, z * 0.27f) + (n > 5 ? 0.03f * noise(x * 6, z * 6) + 0.012f * noise(x * 26, z * 19) : 0); }
static float puff(V p) { float y = (p.y - 9) / 5; if (y < 0 || y > 1) return 0; float b = fbm(p.x * 0.055f + ox, p.z * 0.055f + oz, 3), top = step3(0.5f, 0.68f, b); if (top <= 0) return 0; return sat((fbm3(v(p.x * 0.3f, p.y * 0.42f, p.z * 0.3f), 5) + top * 0.62f - 0.62f - 0.45f * fabsf(y - 0.25f) * 1.1f) * 3.2f); }
static V meadow(Ray r) { V sun = norm(v(-0.55f, 0.62f, -0.2f)); float y = fmaxf(r.d.y, 0); V sky = mix(hex(0xcfe8fb), hex(0x4e9be8), step3(0, 0.3f, y)); sky = mix(sky, hex(0x1f62c4), step3(0.22f, 0.95f, y)); float t = march(hills, r.o, r.d, 0.2f, 90, 4, 4);
  if (t > 0) { V p = mad(r.o, r.d, t), n = slope(hills, p, 0.004f + t * 0.0015f, t < 30 ? 6 : 4); float g = fbm(p.x * 0.5f, p.z * 0.5f, 4), b = fbm(p.x * 17, p.z * 11, 4), cs = step3(0.44f, 0.6f, fbm((p.x + 4) * 0.07f + ox, p.z * 0.07f + oz, 3)); V m = mix(hex(0x4f9a28), hex(0x9cc63c), g); m = mix(m, hex(0x2e6e1e), 0.55f * b); float fl = h2((int)floorf(p.x * 17), (int)floorf(p.z * 17)); if (t < 16 && fl > 0.988f) m = mix(m, fl > 0.994f ? hex(0xfff6d0) : hex(0xffd23c), 0.85f); float df = sat(dot(n, sun)) * shade(hills, add(p, v(0, 0.03f, 0)), sun, 9, 8, 4) * (1 - 0.58f * cs); V c = vv(m, add(mul(hex(0xfff2cc), 1.9f * df), mul(hex(0x9cc8f4), 0.42f))); return mix(c, hex(0xb8dcf6), 1 - expf(-powf(t * 0.017f, 1.5f))); }
  V col = {0, 0, 0}; float tr = 1; if (r.d.y > 0.02f) { float a = (9 - r.o.y) / r.d.y, e = (14 - r.o.y) / r.d.y; if (e > 190) e = 190; float st = (e - a) / 46; if (st > 0) { float q = a + st * h2((int)(r.u * 5000), (int)(r.w * 5000)); for (int i = 0; i < 46 && tr > 0.02f; i++, q += st) { V p = mad(r.o, r.d, q); float k = puff(p); if (k <= 0) continue; float s = 0; for (int j = 1; j <= 4; j++) s += puff(mad(p, sun, j * 0.55f)); float lit = expf(-s * 0.62f), ab = expf(-k * st * 0.85f); V cc = add(mul(hex(0xfff4e0), 1.02f * lit), mul(hex(0x9cbce2), 0.55f)); col = add(col, mul(mix(cc, sky, 1 - expf(-q * 0.0065f)), tr * (1 - ab))); tr *= ab; } } }
  return add(mul(sky, tr), col); }

static const struct { const char *name; V (*f)(Ray); V eye, at; float zoom, gain; } scenes[] = {
  {"sea", sea, {0, 2.6f, 0}, {0, 2.75f, 10}, 1.55f, 0.95f}, {"mountains", mountains, {0, 2.7f, 0}, {0, 2.45f, 10}, 1.9f, 0.86f}, {"aurora", aurora, {0, 0, 0}, {0, 2.6f, 10}, 1.25f, 1.25f}, {"dunes", dune, {0, 4.0f, 0}, {0, 3.0f, 10}, 1.6f, 0.86f},
  {"planet", planet, {0, 0, 0}, {0, 0, 10}, 1.75f, 1.05f}, {"silk", silk, {0, 0, 0}, {0, 0, 10}, 1, 1}, {"marbles", marbles, {0, 2.7f, -6}, {0, 0.7f, 3.2f}, 1.95f, 0.8f}, {"meadow", meadow, {0, 5.2f, 0}, {0, 5.1f, 10}, 1.45f, 0.92f}};
static int W, H, scene, spp = 4, row; static uint8_t *px; static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static float film(float x) { x = fmaxf(x, 0); x = x * (2.51f * x + 0.03f) / (x * (2.43f * x + 0.59f) + 0.14f); return powf(sat(x), 1 / 2.2f); } // highlights roll off softly
static void *work(void *arg) { (void)arg; for (;;) { pthread_mutex_lock(&mu); int y = row++; pthread_mutex_unlock(&mu); if (y >= H) return NULL;
    for (int x = 0; x < W; x++) { V c = {0, 0, 0}; for (int s = 0; s < spp; s++) { float a = fmodf(0.5f + s * 0.7548777f, 1), b = fmodf(0.5f + s * 0.5698403f, 1), u = (2 * (x + a) - W) / H, w = 1 - 2 * (y + b) / H; V q = scenes[scene].f(look(scenes[scene].eye, scenes[scene].at, scenes[scene].zoom, u, w)); q = mul(q, scenes[scene].gain * 0.92f); c = add(c, v(film(q.x), film(q.y), film(q.z))); }
      c = mul(c, 1.f / spp); float e = (h2(x, y) - h2(y + 9001, x)) * 0.75f / 255; uint8_t *p = px + 3 * ((size_t)y * W + x); p[0] = (uint8_t)(sat(c.x + e) * 255 + .5f); p[1] = (uint8_t)(sat(c.y + e) * 255 + .5f); p[2] = (uint8_t)(sat(c.z + e) * 255 + .5f); } } }
static void put(void *f, void *d, int n) { fwrite(d, 1, (size_t)n, f); }
int main(int argc, char **argv) {
  if (argc < 5) { fprintf(stderr, "usage: %s SCENE WIDTH HEIGHT OUT.jpg [SEED] [SAMPLES]\nscenes:", argv[0]); for (size_t i = 0; i < sizeof scenes / sizeof *scenes; i++) fprintf(stderr, " %s", scenes[i].name); fputc('\n', stderr); return 2; }
  int n = sizeof scenes / sizeof *scenes; for (scene = 0; scene < n && strcmp(scenes[scene].name, argv[1]); scene++) {} if (scene == n) { fprintf(stderr, "unknown scene %s\n", argv[1]); return 2; }
  W = atoi(argv[2]); H = atoi(argv[3]); if (argc > 5) seed = (uint32_t)strtoul(argv[5], NULL, 10); if (argc > 6) spp = atoi(argv[6]); if (W < 16 || H < 16 || W > 7680 || H > 4320 || spp < 1 || spp > 64) { fprintf(stderr, "bad size\n"); return 2; }
  ox = 20 + h2(3, 5) * 60; oz = 20 + h2(8, 2) * 60; place(); if (!(px = malloc((size_t)W * H * 3))) return 1;
  long cores = sysconf(_SC_NPROCESSORS_ONLN); if (cores < 1) cores = 1; if (cores > 32) cores = 32; pthread_t t[32]; int made = 0; for (; made < cores - 1; made++) if (pthread_create(&t[made], NULL, work, NULL)) break; work(NULL); for (int i = 0; i < made; i++) pthread_join(t[i], NULL);
  char tmp[4100]; if (snprintf(tmp, sizeof tmp, "%s.part", argv[4]) >= (int)sizeof tmp) return 1; FILE *f = fopen(tmp, "wb"); if (!f) { perror(tmp); return 1; } int ok = stbi_write_jpg_to_func(put, f, W, H, 3, px, 91); if (ferror(f)) ok = 0; if (fclose(f)) ok = 0; if (!ok || rename(tmp, argv[4])) { unlink(tmp); fprintf(stderr, "cannot write %s\n", argv[4]); return 1; } return 0; }
