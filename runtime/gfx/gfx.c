// Shapes, paths, images and effects.
#include <emmintrin.h>
#include "gfx.h"
#include <ctype.h>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#include <math.h>
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#define STBI_ONLY_GIF
#define STBI_ONLY_BMP
#define STBI_MAX_DIMENSIONS 12000
#include <stb_image.h>
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include <stb_image_write.h>

HandleKind K_SURFACE = {.name = "surface", .free = surface_free};
#define MINI(a, b) ((a) < (b) ? (a) : (b))
#define MAXI(a, b) ((a) > (b) ? (a) : (b))

Surface *surface_new(int w, int h) {
  if (w < 1) w = 1;
  if (h < 1) h = 1;
  if (w > 8192) w = 8192;
  if (h > 8192) h = 8192;
  Surface *s = calloc(1, sizeof *s); if (!s) abort();
  s->px = calloc((size_t)w * h, 4); if (!s->px) abort();
  s->k = 1; s->w = s->lw = w; s->h = s->lh = h; s->clip = (Rect){0, 0, w, h}; wv_bytes += (size_t)w * h * 4; return s; // counted so the collector frees unused images promptly
}
float ui_scale = 1;
Surface *canvas_new(int w, int h, float k) { Surface *s = surface_new(topx(w, k), topx(h, k)); s->k = k; s->lw = w; s->lh = h; return s; }
void surface_free(void *p) { Surface *s = p; free(s->seen); if (!s->borrowed) free(s->px); wv_bytes -= (size_t)s->w * s->h * 4; free(s); }
uint32_t premul(uint32_t c) { uint32_t a = c >> 24; if (!a) return c | 0xff000000; if (a == 255) return c; return (mul255(c | 0xff000000, a) & 0xffffff) | a << 24; }

void fill_row(uint32_t *d, uint32_t c, int n) {
  uint32_t a = c >> 24;
  if (a == 255) { for (int i = 0; i < n; i++) d[i] = c; return; }
  uint32_t ia = 255 - a; for (int i = 0; i < n; i++) d[i] = c + mul255(d[i], ia);
}
void blend_row(uint32_t *d, const uint32_t *s, int n) { for (int i = 0; i < n; i++) d[i] = s[i] + mul255(d[i], 255 - (s[i] >> 24)); }
static void copy_row(uint32_t *d, const uint32_t *s, int n) { // skips the maths over opaque runs
  int i = 0;
  while (i < n) {
    int j = i; while (j < n && s[j] >> 24 == 255) j++;
    if (j > i) { memcpy(d + i, s + i, (j - i) * 4); i = j; }
    j = i; while (j < n && s[j] >> 24 != 255) j++;
    if (j > i) { blend_row(d + i, s + i, j - i); i = j; }
  }
}
static bool clipbox(Surface *s, int *x0, int *y0, int *x1, int *y1) {
  *x0 = MAXI(*x0, s->clip.x0); *y0 = MAXI(*y0, s->clip.y0); *x1 = MINI(*x1, s->clip.x1); *y1 = MINI(*y1, s->clip.y1); return *x0 < *x1 && *y0 < *y1;
}
// Large work is cut into bands of rows; each band draws through a clip of its own
typedef struct { Surface *s; int y0, y1, n; void (*f)(Surface *, const void *); const void *arg; } Bands;
static void band(int i, void *p) { const Bands *b = p; Surface t = *b->s; t.clip.y0 = b->y0 + (int)((int64_t)(b->y1 - b->y0) * i / b->n); t.clip.y1 = b->y0 + (int)((int64_t)(b->y1 - b->y0) * (i + 1) / b->n); b->f(&t, b->arg); }
static void bands(Surface *s, int x0, int y0, int x1, int y1, void (*f)(Surface *, const void *), const void *arg) {
  if (!clipbox(s, &x0, &y0, &x1, &y1)) return;
  if ((int64_t)(x1 - x0) * (y1 - y0) < 60000 || y1 - y0 < 16 || pool_size() < 2) { f(s, arg); return; }
  Bands b = {s, y0, y1, pool_size() * 2, f, arg}; pool_run(b.n, band, &b);
}
void fill_rect(Surface *s, int x, int y, int w, int h, uint32_t c) {
  int x1 = x + w, y1 = y + h; if (!clipbox(s, &x, &y, &x1, &y1)) return;
  for (; y < y1; y++) fill_row(s->px + (size_t)y * s->w + x, c, x1 - x);
}
void draw_mask(Surface *s, int x, int y, const uint8_t *m, int w, int h, int stride, uint32_t c) {
  int x0 = x, y0 = y, x1 = x + w, y1 = y + h; if (!clipbox(s, &x0, &y0, &x1, &y1)) return;
  for (int j = y0; j < y1; j++) { const uint8_t *r = m + (size_t)(j - y) * stride - x; uint32_t *d = s->px + (size_t)j * s->w; for (int i = x0; i < x1; i++) if (r[i]) d[i] = over(d[i], r[i] == 255 ? c : mul255(c, r[i])); }
}

// ---------------------------------------------------------------- rounded boxes
static inline float boxcov(float px, float py, float x, float y, float w, float h, float r) { // pixel coverage by signed distance
  float hx = w * .5f, hy = h * .5f, dx = fabsf(px - x - hx) - hx + r, dy = fabsf(py - y - hy) - hy + r;
  float ox = dx > 0 ? dx : 0, oy = dy > 0 ? dy : 0, in = dx > dy ? dx : dy, d = sqrtf(ox * ox + oy * oy) + (in < 0 ? in : 0) - r;
  float c = .5f - d; return c < 0 ? 0 : c > 1 ? 1 : c;
}
static uint32_t lerpc(uint32_t a, uint32_t b, float t) { int k = (int)(t * 256); if (k < 0) k = 0; if (k > 256) k = 256; uint32_t rb = ((a & 0xff00ff) * (256 - k) + (b & 0xff00ff) * k) >> 8 & 0xff00ff, ag = ((a >> 8 & 0xff00ff) * (256 - k) + (b >> 8 & 0xff00ff) * k) & 0xff00ff00; return rb | ag; }
// Fill a rounded box; c1..c2 is a gradient along `dir` (0 vertical, 1 horizontal, 2 diagonal)
static void box(Surface *s, float x, float y, float w, float h, float r, uint32_t c1, uint32_t c2, int dir) {
  if (w <= 0 || h <= 0) return;
  r = MINI(r, MINI(w, h) * .5f); if (r < 0) r = 0;
  int x0 = (int)floorf(x), y0 = (int)floorf(y), x1 = (int)ceilf(x + w), y1 = (int)ceilf(y + h);
  int bx0 = x0, by0 = y0, bx1 = x1, by1 = y1; if (!clipbox(s, &x0, &y0, &x1, &y1)) return;
  bool flat = c1 == c2;
  for (int j = y0; j < y1; j++) {
    uint32_t *d = s->px + (size_t)j * s->w; float py = j + .5f, ty = by1 - by0 > 1 ? (j - by0) / (float)(by1 - by0 - 1) : 0;
    bool corner = py < y + r + 1 || py > y + h - r - 1; int in = corner ? (int)ceilf(r) + 1 : 1; // edge zone width
    int l = MINI(x1, MAXI(x0, bx0 + in)), rr = MAXI(l, MINI(x1, bx1 - in)); uint32_t rowc = flat || dir ? c1 : lerpc(c1, c2, ty);
#define COL(i) (flat || !dir ? rowc : lerpc(c1, c2, dir == 1 ? ((i) - bx0) / (float)MAXI(1, bx1 - bx0 - 1) : (((i) - bx0) / (float)MAXI(1, bx1 - bx0) + ty) * .5f))
#define EDGE(i) do { float cv = boxcov((i) + .5f, py, x, y, w, h, r); if (cv > 0) { uint32_t c = COL(i); d[i] = over(d[i], cv >= 1 ? c : mul255(c, (int)(cv * 255 + .5f))); } } while (0)
    for (int i = x0; i < l; i++) EDGE(i);
    if (corner && (py < y + 1 || py > y + h - 1)) for (int i = l; i < rr; i++) EDGE(i);
    else if (flat || !dir) fill_row(d + l, rowc, rr - l);
    else for (int i = l; i < rr; i++) d[i] = over(d[i], COL(i));
    for (int i = rr; i < x1; i++) EDGE(i);
  }
}
static void border(Surface *s, float x, float y, float w, float h, float r, float t, uint32_t c) {
  int x0 = (int)floorf(x), y0 = (int)floorf(y), x1 = (int)ceilf(x + w), y1 = (int)ceilf(y + h), bx0 = x0, bx1 = x1; if (!clipbox(s, &x0, &y0, &x1, &y1)) return;
  r = MINI(r, MINI(w, h) * .5f); int in = (int)ceilf(MAXI(r, t)) + 2;
  for (int j = y0; j < y1; j++) {
    uint32_t *d = s->px + (size_t)j * s->w; float py = j + .5f; bool all = py < y + in || py > y + h - in;
    for (int i = x0; i < x1; i++) {
      if (!all && i == bx0 + in) i = MAXI(i, MINI(x1, bx1 - in));
      if (i >= x1) break;
      float cv = boxcov(i + .5f, py, x, y, w, h, r) - boxcov(i + .5f, py, x + t, y + t, w - 2 * t, h - 2 * t, r > t ? r - t : 0);
      if (cv > 0) d[i] = over(d[i], mul255(c, (int)(cv * 255 + .5f)));
    }
  }
}

// ---------------------------------------------------------------- vector paths
// Edges accumulate signed area per pixel; the running sum along a row is the coverage.
static float *acc; static size_t accn; static int aw, ah;
static float ax0, ay0; // device position of accumulator origin
static float bx_min, by_min, bx_max, by_max; static bool sizing;
static void edge(float x0, float y0, float x1, float y1) {
  if (sizing) { bx_min = fminf(bx_min, fminf(x0, x1)); bx_max = fmaxf(bx_max, fmaxf(x0, x1)); by_min = fminf(by_min, fminf(y0, y1)); by_max = fmaxf(by_max, fmaxf(y0, y1)); return; }
  if (y0 == y1) return;
  x0 -= ax0; x1 -= ax0; y0 -= ay0; y1 -= ay0;
  float dir = 1; if (y0 > y1) { float t = x0; x0 = x1; x1 = t; t = y0; y0 = y1; y1 = t; dir = -1; }
  float dxdy = (x1 - x0) / (y1 - y0), x = x0; if (y0 < 0) { x -= y0 * dxdy; y0 = 0; }
  for (int y = (int)y0; y < MINI(ah, (int)ceilf(y1)); y++) {
    float dy = fminf(y + 1, y1) - fmaxf(y, y0), xn = x + dxdy * dy, d = dy * dir; if (dy <= 0) continue;
    float a = fminf(x, xn), b = fmaxf(x, xn); x = xn; a = fmaxf(0, fminf(a, aw - 1)); b = fmaxf(0, fminf(b, aw - 1));
    float *r = acc + (size_t)y * (aw + 2); int ia = (int)a, ib = (int)ceilf(b);
    if (ib <= ia + 1) { float xm = (a + b) * .5f - ia; r[ia] += d - d * xm; r[ia + 1] += d * xm; }
    else { float s = 1 / (b - a), af = a - ia, a0 = .5f * s * (1 - af) * (1 - af), bf = b - ib + 1, am = .5f * s * bf * bf; r[ia] += d * a0;
      if (ib == ia + 2) r[ia + 1] += d * (1 - a0 - am);
      else { float a1 = s * (1.5f - af); r[ia + 1] += d * (a1 - a0); for (int i = ia + 2; i < ib - 1; i++) r[i] += d * s; float a2 = a1 + (ib - ia - 3) * s; r[ib - 1] += d * (1 - a2 - am); }
      r[ib] += d * am; }
  }
}
static float halfw; // stroke half width, 0 when filling
static void polyccw(const float *p, int n) { float ar = 0; for (int i = 0; i < n; i++) { int j = (i + 1) % n; ar += p[2 * i] * p[2 * j + 1] - p[2 * j] * p[2 * i + 1]; } for (int i = 0; i < n; i++) { int j = (i + 1) % n; if (ar >= 0) edge(p[2 * i], p[2 * i + 1], p[2 * j], p[2 * j + 1]); else edge(p[2 * j], p[2 * j + 1], p[2 * i], p[2 * i + 1]); } }
static void seg(float x0, float y0, float x1, float y1) {
  if (halfw <= 0) { edge(x0, y0, x1, y1); return; }
  float dx = x1 - x0, dy = y1 - y0, l = sqrtf(dx * dx + dy * dy); if (l > 1e-4f) { float nx = -dy / l * halfw, ny = dx / l * halfw; float q[8] = {x0 + nx, y0 + ny, x1 + nx, y1 + ny, x1 - nx, y1 - ny, x0 - nx, y0 - ny}; polyccw(q, 4); }
}
static void dot(float x, float y) { if (halfw <= 0) return; float p[32]; for (int i = 0; i < 16; i++) { p[2 * i] = x + cosf(i * .392699f) * halfw; p[2 * i + 1] = y + sinf(i * .392699f) * halfw; } polyccw(p, 16); }
static void cubic(float x0, float y0, float x1, float y1, float x2, float y2, float x3, float y3) {
  float len = hypotf(x1 - x0, y1 - y0) + hypotf(x2 - x1, y2 - y1) + hypotf(x3 - x2, y3 - y2); int n = (int)(sqrtf(len) * 1.6f) + 2; if (n > 80) n = 80;
  float px = x0, py = y0; for (int i = 1; i <= n; i++) { float t = i / (float)n, u = 1 - t, a = u * u * u, b = 3 * u * u * t, c = 3 * u * t * t, d = t * t * t, x = a * x0 + b * x1 + c * x2 + d * x3, y = a * y0 + b * y1 + c * y2 + d * y3; seg(px, py, x, y); if (i < n) dot(x, y); px = x; py = y; }
}
static void ring(float cx, float cy, float r, bool rev) { int n = (int)(sqrtf(r) * 7) + 8; float px = cx + r, py = cy; for (int i = 1; i <= n; i++) { float a = i * 6.2831853f / n * (rev ? -1 : 1), x = cx + r * cosf(a), y = cy + r * sinf(a); seg(px, py, x, y); dot(x, y); px = x; py = y; } }
// SVG path syntax (M L H V C S Q Z) plus: O cx cy r = circle, R x y w h r = rounded box.
// Lower-case o and r cut holes; other lower-case commands are relative as in SVG.
static void trace(const char *p, float ox, float oy, float k) {
  float x = 0, y = 0, sx = 0, sy = 0, cx = 0, cy = 0; bool open = false; char cmd = 0;
#define END() do { if (open) { if (halfw <= 0) seg(ox + x * k, oy + y * k, ox + sx * k, oy + sy * k); else dot(ox + x * k, oy + y * k); open = false; } } while (0)
  for (;;) {
    while (*p && (isspace((uint8_t)*p) || *p == ',')) p++;
    if (!*p) break;
    if (isalpha((uint8_t)*p)) cmd = *p++; else if (!cmd || cmd == 'Z' || cmd == 'z') break;
    int up = toupper(cmd), need = up == 'M' || up == 'L' ? 2 : up == 'H' || up == 'V' ? 1 : up == 'C' ? 6 : up == 'S' || up == 'Q' ? 4 : up == 'O' ? 3 : up == 'R' ? 5 : up == 'Z' ? 0 : -1; if (need < 0) break;
    float a[6]; bool ok = true; for (int i = 0; i < need; i++) { while (isspace((uint8_t)*p) || *p == ',') p++; char *e; a[i] = strtof(p, &e); if (e == p) { ok = false; break; } p = e; } if (!ok) break;
    bool rel = cmd != up; float bx = rel ? x : 0, by = rel ? y : 0;
#define P(X, Y) ox + (X) * k, oy + (Y) * k
    switch (up) {
      case 'M': END(); x = sx = bx + a[0]; y = sy = by + a[1]; open = true; dot(P(x, y)); cmd = rel ? 'l' : 'L'; break;
      case 'L': case 'H': case 'V': { float nx = up == 'V' ? x : bx + a[0], ny = up == 'H' ? y : up == 'V' ? by + a[0] : by + a[1]; seg(P(x, y), P(nx, ny)); dot(P(nx, ny)); x = nx; y = ny; break; }
      case 'C': cubic(P(x, y), P(bx + a[0], by + a[1]), P(bx + a[2], by + a[3]), P(bx + a[4], by + a[5])); cx = bx + a[2]; cy = by + a[3]; x = bx + a[4]; y = by + a[5]; dot(P(x, y)); break;
      case 'S': { float hx = 2 * x - cx, hy = 2 * y - cy; cubic(P(x, y), P(hx, hy), P(bx + a[0], by + a[1]), P(bx + a[2], by + a[3])); cx = bx + a[0]; cy = by + a[1]; x = bx + a[2]; y = by + a[3]; dot(P(x, y)); break; }
      case 'Q': { float qx = bx + a[0], qy = by + a[1], ex = bx + a[2], ey = by + a[3]; cubic(P(x, y), P(x + (qx - x) * 2 / 3, y + (qy - y) * 2 / 3), P(ex + (qx - ex) * 2 / 3, ey + (qy - ey) * 2 / 3), P(ex, ey)); x = ex; y = ey; dot(P(x, y)); break; }
      case 'Z': if (open) { seg(P(x, y), P(sx, sy)); dot(P(sx, sy)); x = sx; y = sy; open = false; } break;
      case 'O': END(); ring(P(a[0], a[1]), a[2] * k, rel); break;
      case 'R': {
        END(); float X = a[0], Y = a[1], W = a[2], H = a[3], r = fminf(a[4], fminf(W, H) / 2), c = r * .4477f; char t[600];
        if (!rel) snprintf(t, sizeof t, "M%g %g L%g %g C%g %g %g %g %g %g L%g %g C%g %g %g %g %g %g L%g %g C%g %g %g %g %g %g L%g %g C%g %g %g %g %g %g Z", X + r, Y, X + W - r, Y, X + W - c, Y, X + W, Y + c, X + W, Y + r, X + W, Y + H - r, X + W, Y + H - c, X + W - c, Y + H, X + W - r, Y + H, X + r, Y + H, X + c, Y + H, X, Y + H - c, X, Y + H - r, X, Y + r, X, Y + c, X + c, Y, X + r, Y);
        else snprintf(t, sizeof t, "M%g %g C%g %g %g %g %g %g L%g %g C%g %g %g %g %g %g L%g %g C%g %g %g %g %g %g L%g %g C%g %g %g %g %g %g Z", X + r, Y, X + c, Y, X, Y + c, X, Y + r, X, Y + H - r, X, Y + H - c, X + c, Y + H, X + r, Y + H, X + W - r, Y + H, X + W - c, Y + H, X + W, Y + H - c, X + W, Y + H - r, X + W, Y + r, X + W, Y + c, X + W - c, Y, X + W - r, Y);
        trace(t, ox, oy, k); break;
      }
    }
  }
  END();
}
void fill_path(Surface *s, const char *d, double ox, double oy, double sc, double stroke, uint32_t c1, uint32_t c2, bool grad) {
  halfw = (float)(stroke * .5); sizing = true; bx_min = by_min = 1e9f; bx_max = by_max = -1e9f; trace(d, ox, oy, sc); sizing = false; if (bx_max < bx_min) return;
  float gy0 = by_min, gy1 = by_max;
  int x0 = (int)floorf(fmaxf(bx_min, -4096)), y0 = (int)floorf(fmaxf(by_min, -4096)), x1 = (int)ceilf(fminf(bx_max, 16000)) + 1, y1 = (int)ceilf(fminf(by_max, 16000)) + 1, vx0 = x0, vy0 = y0, vx1 = x1, vy1 = y1;
  if (!clipbox(s, &vx0, &vy0, &vx1, &vy1)) return;
  // edges left of the view still count, so the accumulator starts at the shape's left side, clamped
  ax0 = vx0 > x0 + 2 ? vx0 - 1 : x0; ay0 = vy0; aw = vx1 - (int)ax0 + 1; ah = vy1 - vy0; size_t n = (size_t)(aw + 2) * ah;
  if (n > accn) { acc = realloc(acc, n * sizeof(float)); if (!acc) abort(); accn = n; }
  memset(acc, 0, n * sizeof(float)); trace(d, ox, oy, sc);
  for (int j = 0; j < ah; j++) {
    float *r = acc + (size_t)j * (aw + 2), sum = 0; uint32_t *row = s->px + (size_t)(vy0 + j) * s->w; uint32_t c = grad ? lerpc(c1, c2, (vy0 + j - gy0) / fmaxf(1, gy1 - gy0)) : c1;
    for (int i = 0; i < aw; i++) { sum += r[i]; int px = (int)ax0 + i; if (px < vx0 || px >= vx1) continue; float cv = fabsf(sum); if (cv < .004f) continue; row[px] = over(row[px], cv >= .996f ? c : mul255(c, (int)(cv * 255 + .5f))); }
  }
}

// ---------------------------------------------------------------- images
static inline uint32_t bilin(const Surface *s, int fx, int fy) { // 16.16 position
  int x = fx >> 16, y = fy >> 16, u = fx >> 8 & 255, v = fy >> 8 & 255, x2 = MINI(x + 1, s->w - 1), y2 = MINI(y + 1, s->h - 1); x = MAXI(0, MINI(x, s->w - 1)); y = MAXI(0, MINI(y, s->h - 1)); if (x2 < 0) x2 = 0; if (y2 < 0) y2 = 0;
  const uint32_t *a = s->px + (size_t)y * s->w, *b = s->px + (size_t)y2 * s->w; uint32_t p = a[x], q = a[x2], r = b[x], t = b[x2];
#define MIX(p, q, k) (((((p) & 0xff00ff) * (256 - (k)) + ((q) & 0xff00ff) * (k)) >> 8 & 0xff00ff) | ((((p) >> 8 & 0xff00ff) * (256 - (k)) + ((q) >> 8 & 0xff00ff) * (k)) & 0xff00ff00))
  uint32_t m = MIX(p, q, u), n = MIX(r, t, u); return MIX(m, n, v);
}
static Surface *half(const Surface *s) { Surface *o = surface_new(s->w / 2, s->h / 2); for (int y = 0; y < o->h; y++) for (int x = 0; x < o->w; x++) { const uint32_t *a = s->px + (size_t)(2 * y) * s->w + 2 * x; int r = s->w > 1 ? 1 : 0; size_t d = s->h > 1 ? s->w : 0; uint32_t p = a[0], q = a[r], u = a[d], v = a[d + r]; o->px[(size_t)y * o->w + x] = (((p & 0xff00ff) + (q & 0xff00ff) + (u & 0xff00ff) + (v & 0xff00ff) + 0x20002) >> 2 & 0xff00ff) | (((p >> 8 & 0xff00ff) + (q >> 8 & 0xff00ff) + (u >> 8 & 0xff00ff) + (v >> 8 & 0xff00ff) + 0x20002) << 6 & 0xff00ff00); } return o; }
// One row of a scaled picture, blended over the target. u, v and step are 16.16 positions in the source.
static void scale_row(uint32_t *o, const Surface *s, int64_t u, int64_t step, int v, int n, int alpha) {
  if (v < 0) v = 0; if (v > (s->h - 1) << 16) v = (s->h - 1) << 16;
  const uint32_t *r0 = s->px + (size_t)(v >> 16) * s->w, *r1 = (v >> 16) + 1 < s->h ? r0 + s->w : r0; int64_t last = (int64_t)(s->w - 1) << 16;
  const __m128i z = _mm_setzero_si128(), full = _mm_set1_epi16(256), fy = _mm_set1_epi16((short)(v >> 8 & 255)), gy = _mm_sub_epi16(full, fy), al = _mm_set1_epi16((short)(alpha + (alpha >> 7)));
  for (int i = 0; i < n; i++, u += step) {
    int64_t q = u < 0 ? 0 : u > last ? last : u; int k = (int)(q >> 16), f = (int)(q >> 8 & 255); __m128i a, b;
    if (k + 1 < s->w) { a = _mm_loadl_epi64((const __m128i *)(r0 + k)); b = _mm_loadl_epi64((const __m128i *)(r1 + k)); } else { a = _mm_set1_epi32((int)r0[k]); b = _mm_set1_epi32((int)r1[k]); }
    __m128i p = _mm_srli_epi16(_mm_add_epi16(_mm_mullo_epi16(_mm_unpacklo_epi8(a, z), gy), _mm_mullo_epi16(_mm_unpacklo_epi8(b, z), fy)), 8);
    p = _mm_srli_epi16(_mm_add_epi16(_mm_mullo_epi16(p, _mm_set1_epi16((short)(256 - f))), _mm_mullo_epi16(_mm_srli_si128(p, 8), _mm_set1_epi16((short)f))), 8);
    if (alpha < 255) p = _mm_srli_epi16(_mm_mullo_epi16(p, al), 8);
    uint32_t c = (uint32_t)_mm_cvtsi128_si32(_mm_packus_epi16(p, z)), ia = 255 - (c >> 24);
    o[i] = ia ? c + mul255(o[i], ia) : c;
  }
}
typedef struct { const Surface *s; float x, y, w, h; int alpha; float rad; } Picture;
static void image_band(Surface *d, const void *arg) {
  const Picture *q = arg; const Surface *s = q->s; float x = q->x, y = q->y, w = q->w, h = q->h, rad = q->rad; int alpha = q->alpha;
  bool same = w == s->w && h == s->h && x == floorf(x) && y == floorf(y);
  int x0 = (int)floorf(x + .01f), y0 = (int)floorf(y + .01f), x1 = (int)ceilf(x + w - .01f), y1 = (int)ceilf(y + h - .01f), bx = x0, by = y0; if (!clipbox(d, &x0, &y0, &x1, &y1)) return;
  if (same && rad <= 0) { for (int j = y0; j < y1; j++) { uint32_t *o = d->px + (size_t)j * d->w + x0; const uint32_t *i = s->px + (size_t)(j - by) * s->w + x0 - bx; if (alpha >= 255) copy_row(o, i, x1 - x0); else for (int k = 0; k < x1 - x0; k++) o[k] = over(o[k], mul255(i[k], alpha)); } return; }
  if (same) { // rounded window: only the corner squares need coverage
    for (int j = y0; j < y1; j++) {
      uint32_t *o = d->px + (size_t)j * d->w; const uint32_t *i = s->px + (size_t)(j - by) * s->w - bx; bool cor = j < y + rad + 1 || j > y + h - rad - 1; int l = cor ? MINI(x1, MAXI(x0, (int)(x + rad + 1))) : x0, r = cor ? MAXI(l, MINI(x1, (int)(x + w - rad - 1))) : x1;
#define CORNER(k) do { int a = (int)(alpha * boxcov((k) + .5f, j + .5f, x, y, w, h, rad)); if (a > 0) o[k] = over(o[k], a >= 255 ? i[k] : mul255(i[k], a)); } while (0)
      for (int k = x0; k < l; k++) CORNER(k);
      if (alpha >= 255) copy_row(o + l, i + l, r - l); else for (int k = l; k < r; k++) o[k] = over(o[k], mul255(i[k], alpha));
      for (int k = r; k < x1; k++) CORNER(k);
    }
    return;
  }
  int sx = (int)(s->w * 65536.f / w), sy = (int)(s->h * 65536.f / h);
  for (int j = y0; j < y1; j++) {
    int fy = (int)((j + .5f - y) * sy) - 32768; uint32_t *o = d->px + (size_t)j * d->w; bool cor = rad > 0 && (j < y + rad + 1 || j > y + h - rad - 1);
    int l = cor ? MINI(x1, MAXI(x0, (int)(x + rad + 1))) : x0, r = cor ? MAXI(l, MINI(x1, (int)(x + w - rad - 1))) : x1;
#define SOFT(i) do { int a = (int)(alpha * boxcov((i) + .5f, j + .5f, x, y, w, h, rad)); if (a > 0) o[i] = over(o[i], mul255(bilin(s, (int)(((i) + .5f - x) * sx) - 32768, fy), a)); } while (0)
    for (int i = x0; i < l; i++) SOFT(i);
    scale_row(o + l, s, (int64_t)((l + .5f - x) * sx) - 32768, sx, fy, r - l, alpha);
    for (int i = r; i < x1; i++) SOFT(i);
  }
}
static void image(Surface *d, const Surface *s, float x, float y, float w, float h, int alpha, float rad) {
  if (w < .5f || h < .5f || alpha <= 0) return;
  int x0 = (int)floorf(x + .01f), y0 = (int)floorf(y + .01f), x1 = (int)ceilf(x + w - .01f), y1 = (int)ceilf(y + h - .01f), a = x0, b = y0, e = x1, f = y1; if (!clipbox(d, &a, &b, &e, &f)) return;
  Surface *mip = NULL; while (w * 2 <= s->w && h * 2 <= s->h && s->w > 1 && s->h > 1) { Surface *n = half(s); if (mip) surface_free(mip); s = mip = n; }
  Picture q = {s, x, y, w, h, alpha, rad}; bands(d, x0, y0, x1, y1, image_band, &q);
  if (mip) surface_free(mip);
}
// Window sliding into the dock: rows pinch toward (tx, ty) as t goes 0 -> 1.
static void genie(Surface *d, const Surface *s, float x, float y, float w, float h, float tx, float ty, float tw, float t) {
  float t1 = fminf(1, t * 1.7f), t2 = fmaxf(0, (t - .35f) / .65f); t1 = t1 * t1 * (3 - 2 * t1); t2 = t2 * t2;
  float top = y + (ty - y) * t2, bot = y + h + (ty - y - h) * fminf(1, t * 1.7f); if (bot < top + 1) bot = top + 1;
  int y0 = MAXI(d->clip.y0, (int)top), y1 = MINI(d->clip.y1, (int)ceilf(bot));
  for (int j = y0; j < y1; j++) {
    float v = (j - top) / (bot - top), g = ty > y ? (j - y) / (ty - y) : 1; g = fmaxf(0, fminf(1, g)); g = g * g * (3 - 2 * g) * t1;
    float l = x + (tx - tw / 2 - x) * g, r = x + w + (tx + tw / 2 - x - w) * g; if (r - l < 1) continue;
    int i0 = MAXI(d->clip.x0, (int)l), i1 = MINI(d->clip.x1, (int)ceilf(r)), sy = MAXI(0, MINI(s->h - 1, (int)(v * s->h))); const uint32_t *row = s->px + (size_t)sy * s->w; uint32_t *o = d->px + (size_t)j * d->w; float k = s->w / (r - l);
    int a = t > .85f ? (int)((1 - t) / .15f * 255) : 255; if (a < 0) a = 0;
    for (int i = i0; i < i1; i++) { int sx = (int)((i + .5f - l) * k); if (sx < 0 || sx >= s->w) continue; o[i] = over(o[i], a == 255 ? row[sx] : mul255(row[sx], a)); }
  }
}

// ---------------------------------------------------------------- blur and shadow
static void blur1(const uint32_t *in, uint32_t *out, int w, int h, int r) { // box blur of rows, written transposed
  int n = 2 * r + 1; uint32_t k = (65536 + n / 2) / n;
  for (int y = 0; y < h; y++) {
    const uint32_t *s = in + (size_t)y * w; uint32_t R = 0, G = 0, B = 0;
#define AT(i) s[(i) < 0 ? 0 : (i) >= w ? w - 1 : (i)]
    for (int i = -r; i <= r; i++) { uint32_t p = AT(i); R += p >> 16 & 255; G += p >> 8 & 255; B += p & 255; }
    for (int x = 0; x < w; x++) { out[(size_t)x * h + y] = 0xff000000 | MINI(255, R * k >> 16) << 16 | MINI(255, G * k >> 16) << 8 | MINI(255, B * k >> 16); uint32_t p = AT(x + r + 1), q = AT(x - r); R += (p >> 16 & 255) - (q >> 16 & 255); G += (p >> 8 & 255) - (q >> 8 & 255); B += (p & 255) - (q & 255); }
  }
}
typedef struct { const Surface *t; int x, y, w, h, x0, y0, x1, y1, q; float corner; } Glass; // the small blurred picture, and where it goes
static void glass_band(Surface *s, const void *arg) {
  const Glass *g = arg; int x = g->x, y = g->y, w = g->w, h = g->h, x0 = g->x0, y0 = g->y0, q = g->q; float corner = g->corner;
  int cx0 = x0, cy0 = y0, cx1 = g->x1, cy1 = g->y1; if (!clipbox(s, &cx0, &cy0, &cx1, &cy1)) return;
  for (int j = cy0; j < cy1; j++) { uint32_t *o = s->px + (size_t)j * s->w; int fy = ((j - y0) * 65536 + 32768) / q - 32768; bool cor = corner > 0 && (j < y + corner + 1 || j > y + h - corner - 1);
    for (int i = cx0; i < cx1; i++) { uint32_t p = bilin(g->t, ((i - x0) * 65536 + 32768) / q - 32768, fy); if (cor && (i < x + corner + 1 || i > x + w - corner - 1)) { float c = boxcov(i + .5f, j + .5f, x, y, w, h, corner); o[i] = lerpc(o[i], p, c); } else o[i] = p; } }
}
static void frosted(Surface *s, int x, int y, int w, int h, float radius, float corner, uint32_t tint) { // blur what is underneath, then tint it
  int x0 = MAXI(x, 0), y0 = MAXI(y, 0), x1 = MINI(x + w, s->w), y1 = MINI(y + h, s->h); if (x1 - x0 < 1 || y1 - y0 < 1) return;
  if (x0 >= s->clip.x1 || x1 <= s->clip.x0 || y0 >= s->clip.y1 || y1 <= s->clip.y0) return;
  static uint32_t *a, *b; static size_t cap; int q = 4, sw = (x1 - x0 + q - 1) / q, sh = (y1 - y0 + q - 1) / q; size_t n = (size_t)sw * sh; if (n > cap) { cap = n; a = realloc(a, n * 4); b = realloc(b, n * 4); if (!a || !b) abort(); }
  for (int j = 0; j < sh; j++) for (int i = 0; i < sw; i++) { uint32_t R = 0, G = 0, B = 0, c = 0; for (int v = y0 + j * q; v < MINI(y1, y0 + j * q + q); v += 2) for (int u = x0 + i * q; u < MINI(x1, x0 + i * q + q); u += 2) { uint32_t p = s->px[(size_t)v * s->w + u]; R += p >> 16 & 255; G += p >> 8 & 255; B += p & 255; c++; } a[(size_t)j * sw + i] = 0xff000000 | (R / c) << 16 | (G / c) << 8 | (B / c); }
  int r = MAXI(1, (int)(radius / q)); for (int i = 0; i < 2; i++) { blur1(a, b, sw, sh, r); blur1(b, a, sh, sw, r); }
  Surface t = {.w = sw, .h = sh, .px = a}; uint32_t ta = tint >> 24, tc = premul(tint); if (!ta) tc = 0;
  for (size_t i = 0; i < n; i++) { int R = a[i] >> 16 & 255, G = a[i] >> 8 & 255, B = a[i] & 255, l = (R * 77 + G * 150 + B * 29) >> 8; // livelier colour through the glass
    R = l + (R - l) * 7 / 5; G = l + (G - l) * 7 / 5; B = l + (B - l) * 7 / 5;
#define C8(v) (uint32_t)((v) < 0 ? 0 : (v) > 255 ? 255 : (v))
    a[i] = over(0xff000000 | C8(R) << 16 | C8(G) << 8 | C8(B), tc); }
  Glass g = {&t, x, y, w, h, x0, y0, x1, y1, q, corner}; bands(s, x0, y0, x1, y1, glass_band, &g);
}
static struct { int corner, blur, n; uint8_t *m; } shades[8]; static int nshade;
typedef struct { const uint8_t *m; int x, y, w, h, corner, blur, alpha, n; bool hollow; } Shade;
static void shadow_band(Surface *s, const void *arg) {
  const Shade *q = arg; const uint8_t *m = q->m; int x = q->x, y = q->y, w = q->w, h = q->h, corner = q->corner, blur = q->blur, alpha = q->alpha, n = q->n; bool hollow = q->hollow;
  int X = x - blur, Y = y - blur, W = w + 2 * blur, H = h + 2 * blur, x0 = X, y0 = Y, x1 = X + W, y1 = Y + H; if (!clipbox(s, &x0, &y0, &x1, &y1)) return;
  int hx0 = x + corner, hx1 = x + w - corner, hy0 = y + corner - blur / 2, hy1 = y + h - corner - blur / 2; // the window itself hides this part
  for (int j = y0; j < y1; j++) { int v = MINI(MINI(j - Y, Y + H - 1 - j), n - 1); const uint8_t *r = m + (size_t)v * n; uint32_t *o = s->px + (size_t)j * s->w; bool skip = hollow && j > hy0 && j < hy1;
    for (int i = x0; i < x1; i++) { if (skip && i == MAXI(x0, hx0) && hx1 > i) { i = MINI(hx1, x1); if (i >= x1) break; } int u = MINI(MINI(i - X, X + W - 1 - i), n - 1); uint32_t a = r[u] * alpha / 255; if (a) { uint32_t p = o[i]; o[i] = mul255(p, 255 - a) + (a << 24); } } }
}
static void shadow(Surface *s, int x, int y, int w, int h, int corner, int blur, int alpha, bool hollow) {
  // one corner of the shadow is rendered once, then mirrored and stretched
  int n = corner + blur * 2 + 1, k; for (k = 0; k < 8; k++) if (shades[k].m && shades[k].corner == corner && shades[k].blur == blur) break;
  if (k == 8) {
    k = nshade++ % 8; free(shades[k].m); shades[k].m = malloc((size_t)n * n); if (!shades[k].m) abort(); shades[k].corner = corner; shades[k].blur = blur; shades[k].n = n;
    for (int j = 0; j < n; j++) for (int i = 0; i < n; i++) { float dx = i < blur + corner ? blur + corner - i - .5f : 0, dy = j < blur + corner ? blur + corner - j - .5f : 0, d = sqrtf(dx * dx + dy * dy) - corner; float t = (d + blur) / (2.f * blur); t = 1 - fmaxf(0, fminf(1, t)); shades[k].m[j * n + i] = (uint8_t)(t * t * t * (t * (t * 6 - 15) + 10) * 255 + .5f); }
  }
  Shade q = {shades[k].m, x, y, w, h, corner, blur, alpha, n, hollow}; bands(s, x - blur, y - blur, x + w + blur, y + h + blur, shadow_band, &q);
}

// ---------------------------------------------------------------- Wavy API
#define FN(name) static Value name(int argc, Value *args)
#define SURF Surface *s = ((ObjHandle *)AS_OBJ(args[-1]))->ptr
#define COLOR(i, n) uint32_t n; do { double _d; if (!arg_num(args, i, &_d)) return V_NULL; n = premul((uint32_t)(int64_t)_d); } while (0)
// Whole numbers land on whole pixels, so lines and edges stay sharp at every scale; other positions keep their fraction
static float snap(double v, float k) { return k == 1 ? (float)v : v == floor(v) ? (float)topx(v, k) : (float)(v * k); }
static void area(const Surface *s, double *x, double *y, double *w, double *h) { if (s->k == 1) return; double x1 = snap(*x + *w, s->k), y1 = snap(*y + *h, s->k); if (*w > 0 && *w >= 1 && x1 - snap(*x, s->k) < 1) x1 = snap(*x, s->k) + 1; if (*h >= 1 && y1 - snap(*y, s->k) < 1) y1 = snap(*y, s->k) + 1; *x = snap(*x, s->k); *y = snap(*y, s->k); *w = x1 - *x; *h = y1 - *y; }
static void iarea(const Surface *s, int *x, int *y, int *w, int *h) { double a = *x, b = *y, c = *w, d = *h; area(s, &a, &b, &c, &d); *x = (int)a; *y = (int)b; *w = (int)c; *h = (int)d; }
FN(g_w) { SURF; return V_NUM(s->lw); }
FN(g_h) { SURF; return V_NUM(s->lh); }
FN(g_clear) { SURF; memset(s->px, 0, (size_t)s->w * s->h * 4); return V_NULL; }
FN(g_fill) { SURF; INT(0, x); INT(1, y); INT(2, w); INT(3, h); COLOR(4, c); w = MINI(w, 20000); h = MINI(h, 20000); iarea(s, &x, &y, &w, &h); if (w > 0 && h > 0) fill_rect(s, x, y, w, h, c); return V_NULL; }
FN(g_rect) { SURF; NUM(0, x); NUM(1, y); NUM(2, w); NUM(3, h); NUM(4, r); COLOR(5, c); area(s, &x, &y, &w, &h); box(s, x, y, w, h, r * s->k, c, c, 0); return V_NULL; }
FN(g_grad) { SURF; NUM(0, x); NUM(1, y); NUM(2, w); NUM(3, h); NUM(4, r); COLOR(5, a); COLOR(6, b); OPTNUM(7, d, 0); area(s, &x, &y, &w, &h); box(s, x, y, w, h, r * s->k, a, b, (int)d); return V_NULL; }
FN(g_border) { SURF; NUM(0, x); NUM(1, y); NUM(2, w); NUM(3, h); NUM(4, r); NUM(5, t); COLOR(6, c); area(s, &x, &y, &w, &h); if (w > 0 && h > 0) border(s, x, y, w, h, r * s->k, s->k < 1 ? MAXI(t * s->k, MINI(t, 1)) : t * s->k, c); return V_NULL; }
FN(g_circle) { SURF; NUM(0, x); NUM(1, y); NUM(2, r); COLOR(3, c); x *= s->k; y *= s->k; r *= s->k; box(s, x - r, y - r, 2 * r, 2 * r, r, c, c, 0); return V_NULL; }
FN(g_line) { SURF; NUM(0, x); NUM(1, y); NUM(2, x2); NUM(3, y2); NUM(4, w); COLOR(5, c); char t[200]; snprintf(t, sizeof t, "M%g %g L%g %g", x, y, x2, y2); fill_path(s, t, 0, 0, s->k, w * s->k, c, c, false); return V_NULL; }
FN(g_path) { SURF; STR(0, d); NUM(1, x); NUM(2, y); NUM(3, k); COLOR(4, c); uint32_t c2 = c; if (argc > 5) { COLOR(5, q); c2 = q; } fill_path(s, d->s, x * s->k, y * s->k, k * s->k, 0, c, c2, argc > 5); return V_NULL; }
FN(g_stroke) { SURF; STR(0, d); NUM(1, x); NUM(2, y); NUM(3, k); NUM(4, w); COLOR(5, c); fill_path(s, d->s, x * s->k, y * s->k, k * s->k, w * k * s->k, c, c, false); return V_NULL; }
FN(g_image) { SURF; Surface *i = wv_unhandle(args[0], &K_SURFACE); if (!i) return wv_error("image: first argument must be a surface"); NUM(1, x); NUM(2, y); OPTNUM(3, w, i->lw); OPTNUM(4, h, i->lh); OPTNUM(5, a, 1); OPTNUM(6, r, 0);
  if (i->k == s->k && s->k != 1 && w == i->lw && h == i->lh) { x = topx(x, s->k); y = topx(y, s->k); w = i->w; h = i->h; } else area(s, &x, &y, &w, &h); // same scale: copied pixel by pixel
  image(s, i, x, y, w, h, (int)(fmax(0, fmin(1, a)) * 255 + .5), r * s->k); return V_NULL; }
FN(g_genie) { SURF; Surface *i = wv_unhandle(args[0], &K_SURFACE); if (!i) return wv_error("genie: first argument must be a surface"); NUM(1, x); NUM(2, y); NUM(3, w); NUM(4, h); NUM(5, tx); NUM(6, ty); NUM(7, tw); NUM(8, t); float k = s->k; genie(s, i, x * k, y * k, w * k, h * k, tx * k, ty * k, tw * k, t); return V_NULL; }
FN(g_blur) { SURF; INT(0, x); INT(1, y); INT(2, w); INT(3, h); NUM(4, r); NUM(5, c); NUM(6, t); iarea(s, &x, &y, &w, &h); if (w > 0 && h > 0) frosted(s, x, y, w, h, r * s->k, c * s->k, (uint32_t)(int64_t)t); return V_NULL; }
FN(g_shadow) { SURF; INT(0, x); INT(1, y); INT(2, w); INT(3, h); INT(4, c); INT(5, b); NUM(6, a); OPTNUM(7, hollow, 0); if (w > 0 && h > 0 && b > 0 && b < 200 && c >= 0 && c < 200) { iarea(s, &x, &y, &w, &h); shadow(s, x, y, w, h, topx(c, s->k), MAXI(1, topx(b, s->k)), (int)(a * 255), hollow != 0); } return V_NULL; }
FN(g_clip) { SURF; NUM(0, x); NUM(1, y); NUM(2, w); NUM(3, h); if (s->nstack == 32) return wv_error("clip nested too deeply"); s->stack[s->nstack++] = s->clip; double x1 = snap(x + w, s->k), y1 = snap(y + h, s->k); Rect r = {(int)floor(snap(x, s->k)), (int)floor(snap(y, s->k)), (int)ceil(x1), (int)ceil(y1)}; r.x0 = MAXI(r.x0, s->clip.x0); r.y0 = MAXI(r.y0, s->clip.y0); r.x1 = MAXI(r.x0, MINI(r.x1, s->clip.x1)); r.y1 = MAXI(r.y0, MINI(r.y1, s->clip.y1)); s->clip = r; return V_NULL; }
FN(g_unclip) { SURF; if (s->nstack) s->clip = s->stack[--s->nstack]; return V_NULL; }
FN(g_noclip) { SURF; s->nstack = 0; s->clip = (Rect){0, 0, s->w, s->h}; return V_NULL; }
FN(g_get) { SURF; INT(0, x); INT(1, y); x = topx(x, s->k); y = topx(y, s->k); return V_NUM(x >= 0 && y >= 0 && x < s->w && y < s->h ? s->px[(size_t)y * s->w + x] : 0); }
FN(g_resize) { SURF; INT(0, w); INT(1, h); if (s->borrowed) return wv_error("cannot resize the screen surface"); int lw = MAXI(1, w), lh = MAXI(1, h); Surface *n = surface_new(topx(w, s->k), topx(h, s->k)); s->lw = lw; s->lh = lh; int cw = MINI(n->w, s->w); for (int y = 0; y < MINI(n->h, s->h); y++) memcpy(n->px + (size_t)y * n->w, s->px + (size_t)y * s->w, cw * 4); int ow = s->w, oh = s->h; free(s->seen); s->seen = NULL; free(s->px); s->px = n->px; s->w = n->w; s->h = n->h; n->w = ow; n->h = oh; s->nstack = 0; s->clip = (Rect){0, 0, s->w, s->h}; n->borrowed = true; surface_free(n); return V_NULL; }
FN(g_save) { SURF; STR(0, p); uint8_t *b = malloc((size_t)s->w * s->h * 3); if (!b) return V_FALSE; for (size_t i = 0; i < (size_t)s->w * s->h; i++) { b[3 * i] = s->px[i] >> 16; b[3 * i + 1] = s->px[i] >> 8; b[3 * i + 2] = s->px[i]; } int ok = stbi_write_png(p->s, s->w, s->h, 3, b, s->w * 3); free(b); return V_BOOL(ok); }
// changed(): the part of the picture that differs from the last call, as [x, y, w, h] in units, or null when nothing does.
// Every tile is remembered as one 64-bit number, so a window that draws itself again costs the screen only what moved.
#define TW 64
#define TH 16
typedef struct { const Surface *s; int cols, rows; uint64_t *now; } Tiles;
static void tile_row(int j, void *p) {
  const Tiles *t = p; const Surface *s = t->s;
  for (int i = 0; i < t->cols; i++) { int x0 = i * TW, n = MINI(TW, s->w - x0); uint64_t a = 0x9e3779b97f4a7c15u + n, b = 0xc2b2ae3d27d4eb4fu;
    for (int y = j * TH; y < MINI(s->h, (j + 1) * TH); y++) { const uint32_t *r = s->px + (size_t)y * s->w + x0; int k = 0; for (; k + 4 <= n; k += 4) { uint64_t u, v; memcpy(&u, r + k, 8); memcpy(&v, r + k + 2, 8); a = (a ^ u) * 0x9fb21c651e98df25u; a ^= a >> 32; b = (b ^ v) * 0xd6e8feb86659fd93u; b ^= b >> 32; } for (; k < n; k++) { a = (a ^ r[k]) * 0x9fb21c651e98df25u; a ^= a >> 32; } }
    t->now[(size_t)j * t->cols + i] = (a ^ (b << 17 | b >> 47)) * 0x9e3779b97f4a7c15u; }
}
FN(g_changed) {
  SURF; Tiles t = {s, (s->w + TW - 1) / TW, (s->h + TH - 1) / TH, NULL}; size_t n = (size_t)t.cols * t.rows; t.now = malloc(n * 8); if (!t.now) abort();
  if ((int64_t)s->w * s->h > 200000) pool_run(t.rows, tile_row, &t); else for (int j = 0; j < t.rows; j++) tile_row(j, &t);
  int x0 = t.cols, y0 = t.rows, x1 = -1, y1 = -1; if (!s->seen) { x0 = y0 = 0; x1 = t.cols - 1; y1 = t.rows - 1; }
  else for (int j = 0; j < t.rows; j++) for (int i = 0; i < t.cols; i++) if (s->seen[(size_t)j * t.cols + i] != t.now[(size_t)j * t.cols + i]) { x0 = MINI(x0, i); x1 = MAXI(x1, i); y0 = MINI(y0, j); y1 = j; }
  free(s->seen); s->seen = t.now; if (x1 < 0) return V_NULL;
  int l = (int)floorf(x0 * TW / s->k), u = (int)floorf(y0 * TH / s->k), r = MINI(s->lw, (int)ceilf((x1 + 1) * TW / s->k)), d = MINI(s->lh, (int)ceilf((y1 + 1) * TH / s->k));
  ObjList *o = wv_list(); wv_push_item(o, V_NUM(l)); wv_push_item(o, V_NUM(u)); wv_push_item(o, V_NUM(r - l)); wv_push_item(o, V_NUM(d - u)); return V_OBJ(o);
}
// ---- the picture of an X server: a file in XWD format (big-endian header) that the server draws into
typedef struct { uint8_t *map; size_t size, off; int w, h, stride; } Shared;
static void shared_free(void *p) { Shared *s = p; munmap(s->map, s->size); free(s); }
static HandleKind K_SHARED = {.name = "shared picture", .free = shared_free};
static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }
FN(x_shared) {
  STR(0, p); int f = open(p->s, O_RDONLY | O_CLOEXEC | O_NOFOLLOW); struct stat st; if (f < 0) return V_NULL; if (fstat(f, &st) || !S_ISREG(st.st_mode) || st.st_size < 100) { close(f); return V_NULL; } size_t size = (size_t)st.st_size; uint8_t *m = mmap(NULL, size, PROT_READ, MAP_SHARED, f, 0); close(f); if (m == MAP_FAILED) return V_NULL;
  uint32_t head = be32(m), w = be32(m + 16), h = be32(m + 20), bpp = be32(m + 44), stride = be32(m + 48), colors = be32(m + 76); uint64_t off = (uint64_t)head + (uint64_t)colors * 12;
  if (be32(m + 4) != 7 || bpp != 32 || !w || !h || w > 8192 || h > 8192 || stride < w * 4 || stride > 65536 || off & 3 || off + (uint64_t)stride * h > size) { munmap(m, size); return V_NULL; }
  Shared *s = malloc(sizeof *s); if (!s) abort(); *s = (Shared){m, size, (size_t)off, (int)w, (int)h, (int)stride}; return wv_handle(&K_SHARED, s);
}
FN(g_blit) { // blit(shared, sx, sy, w, h, x, y): copy without blending; all numbers are pixels
  SURF; Shared *q = wv_unhandle(args[0], &K_SHARED); if (!q) return wv_error("blit: first argument must come from gfx.shared"); INT(1, sx); INT(2, sy); INT(3, w); INT(4, h); INT(5, x); INT(6, y);
  int64_t x0 = MAXI(x, s->clip.x0), y0 = MAXI(y, s->clip.y0), x1 = MINI((int64_t)x + w, s->clip.x1), y1 = MINI((int64_t)y + h, s->clip.y1), dx = (int64_t)sx - x, dy = (int64_t)sy - y; if (x0 + dx < 0) x0 = -dx; if (y0 + dy < 0) y0 = -dy; if (x1 + dx > q->w) x1 = q->w - dx; if (y1 + dy > q->h) y1 = q->h - dy; if (x1 <= x0) return V_NULL;
  for (int64_t r = y0; r < y1; r++) { const uint32_t *a = (const uint32_t *)(q->map + q->off + (size_t)(r + dy) * q->stride) + x0 + dx; uint32_t *d = s->px + (size_t)r * s->w + x0; for (int64_t i = 0; i < x1 - x0; i++) d[i] = a[i] | 0xff000000u; }
  return V_NULL;
}
FN(x_surface) { INT(0, w); INT(1, h); return wv_handle(&K_SURFACE, surface_new(w, h)); }
FN(x_canvas) { INT(0, w); INT(1, h); OPTNUM(2, k, ui_scale); return wv_handle(&K_SURFACE, canvas_new(w, h, k < .1 || k != k ? .1f : k > 8 ? 8 : (float)k)); } // canvas(w, h, scale of the screen): drawn in units
FN(x_load) {
  STR(0, p); size_t n; char *b = wv_readfile(p->s, &n, 48 << 20); if (!b) return V_NULL; int w, h, c; uint8_t *d = stbi_load_from_memory((uint8_t *)b, (int)n, &w, &h, &c, 4); free(b); if (!d) return V_NULL;
  if (w > 8192 || h > 8192) { stbi_image_free(d); return V_NULL; } Surface *s = surface_new(w, h); for (size_t i = 0; i < (size_t)w * h; i++) { uint8_t *q = d + 4 * i; s->px[i] = q[3] ? premul((uint32_t)q[3] << 24 | q[0] << 16 | q[1] << 8 | q[2]) : 0; } stbi_image_free(d); return wv_handle(&K_SURFACE, s);
}
FN(x_alpha) { NUM(0, c); NUM(1, a); int v = (int)(a * 255 + .5); return V_NUM(((uint32_t)(int64_t)c & 0xffffff) | (uint32_t)(v < 1 ? 1 : v > 255 ? 255 : v) << 24); }
FN(x_mix) { NUM(0, a); NUM(1, b); NUM(2, t); uint32_t x = (uint32_t)(int64_t)a, y = (uint32_t)(int64_t)b; if (!(x >> 24)) x |= 0xff000000; if (!(y >> 24)) y |= 0xff000000; return V_NUM(lerpc(x, y, (float)t)); }
void gfx_open(void) {
#define M(n, f, a, b) wv_method(&K_SURFACE, n, f, a, b)
  M("w", g_w, 0, 0); M("h", g_h, 0, 0); M("clear", g_clear, 0, 0); M("fill", g_fill, 5, 5); M("rect", g_rect, 6, 6); M("grad", g_grad, 7, 8); M("border", g_border, 7, 7); M("circle", g_circle, 4, 4); M("line", g_line, 6, 6); M("path", g_path, 5, 6); M("stroke", g_stroke, 6, 6);
  M("image", g_image, 3, 7); M("blit", g_blit, 7, 7); M("genie", g_genie, 9, 9); M("blur", g_blur, 7, 7); M("shadow", g_shadow, 7, 8); M("clip", g_clip, 4, 4); M("unclip", g_unclip, 0, 0); M("noclip", g_noclip, 0, 0); M("get", g_get, 2, 2); M("resize", g_resize, 2, 2); M("save", g_save, 1, 1); M("changed", g_changed, 0, 0);
  ObjMap *m = wv_module("gfx"); wv_def(m, "surface", x_surface, 2, 2); wv_def(m, "canvas", x_canvas, 2, 3); wv_def(m, "load", x_load, 1, 1); wv_def(m, "shared", x_shared, 1, 1); wv_def(m, "alpha", x_alpha, 2, 2); wv_def(m, "mix", x_mix, 3, 3);
  text_open();
}
