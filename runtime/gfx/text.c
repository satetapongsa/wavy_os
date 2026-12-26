// Text: FreeType glyphs positioned by HarfBuzz, with Latin and Thai fonts mixed per run.
#include "gfx.h"
#include <math.h>
#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_MULTIPLE_MASTERS_H
#include FT_OUTLINE_H
#include <hb.h>
#include <hb-ft.h>

// faces: [script][weight]  script 0 Latin, 1 Thai, 2 mono;  weight 0 regular, 1 medium, 2 semibold, 3 bold
typedef struct { FT_Face ft; hb_font_t *hb; double size; } Face;
static FT_Library lib; static Face faces[3][4]; static bool ready;
static const char *files[3][4] = {{"InterVariable.ttf", "InterVariable.ttf", "InterVariable.ttf", "InterVariable.ttf"}, {"NotoSansThai-Regular.ttf", "NotoSansThai-Medium.ttf", "NotoSansThai-SemiBold.ttf", "NotoSansThai-Bold.ttf"}, {"JetBrainsMono-Regular.ttf", "JetBrainsMono-Regular.ttf", "JetBrainsMono-Bold.ttf", "JetBrainsMono-Bold.ttf"}};
static Face *face(int sc, int w) {
  Face *f = &faces[sc][w]; if (f->ft) return f;
  if (!ready) { if (FT_Init_FreeType(&lib)) { fprintf(stderr, "wavy: FreeType failed to start\n"); exit(1); } ready = true; }
  const char *dir = getenv("WAVY_FONTS"); char p[600]; snprintf(p, sizeof p, "%s/%s", dir ? dir : "/system/fonts", files[sc][w]);
  if (FT_New_Face(lib, p, 0, &f->ft)) { fprintf(stderr, "wavy: missing font %s\n", p); exit(1); }
  if (sc == 0) { // Inter is variable: optical size, weight
    FT_MM_Var *mm; if (!FT_Get_MM_Var(f->ft, &mm)) { FT_Fixed c[8] = {0}; for (unsigned i = 0; i < mm->num_axis && i < 8; i++) c[i] = mm->axis[i].tag == FT_MAKE_TAG('w', 'g', 'h', 't') ? (400 + 100 * w) << 16 : mm->axis[i].def; FT_Set_Var_Design_Coordinates(f->ft, mm->num_axis, c); FT_Done_MM_Var(lib, mm); }
  }
  f->hb = hb_ft_font_create_referenced(f->ft); hb_ft_font_set_load_flags(f->hb, FT_LOAD_NO_HINTING); return f;
}
static void setsize(Face *f, double size) { if (f->size == size) return; f->size = size; FT_Set_Char_Size(f->ft, 0, (FT_F26Dot6)(size * 64 + .5), 72, 72); hb_ft_font_changed(f->hb); }

// ---- rasterized glyph cache
typedef struct { uint32_t face, gid; float size; int sub; int w, h, left, top; uint8_t *px; } Glyph;
#define GCACHE 4096
static Glyph gc[GCACHE];
static Glyph *glyph(int sc, int w, uint32_t gid, double size, int sub) {
  uint32_t id = sc * 4 + w + 1, h = (gid * 2654435761u ^ id * 40503u ^ (uint32_t)(size * 8) * 2246822519u ^ sub * 97u) >> 7;
  for (int i = 0; i < 4; i++) { Glyph *g = &gc[(h + i) % GCACHE]; if (g->face == id && g->gid == gid && g->size == (float)size && g->sub == sub) return g; }
  Glyph *g = NULL; for (int i = 0; i < 4 && !g; i++) if (!gc[(h + i) % GCACHE].face) g = &gc[(h + i) % GCACHE];
  if (!g) g = &gc[(h + (h >> 13) % 4) % GCACHE];
  free(g->px); memset(g, 0, sizeof *g); g->face = id; g->gid = gid; g->size = (float)size; g->sub = sub;
  Face *f = face(sc, w); setsize(f, size);
  if (FT_Load_Glyph(f->ft, gid, FT_LOAD_NO_HINTING | FT_LOAD_NO_BITMAP)) return g;
  FT_Outline_Translate(&f->ft->glyph->outline, sub * 16, 0);
  if (FT_Render_Glyph(f->ft->glyph, FT_RENDER_MODE_NORMAL)) return g;
  FT_Bitmap *b = &f->ft->glyph->bitmap; g->w = b->width; g->h = b->rows; g->left = f->ft->glyph->bitmap_left; g->top = f->ft->glyph->bitmap_top;
  if (g->w && g->h) { g->px = malloc((size_t)g->w * g->h); if (!g->px) abort(); for (int y = 0; y < g->h; y++) for (int x = 0; x < g->w; x++) { int v = b->buffer[y * b->pitch + x]; g->px[y * g->w + x] = v ? (uint8_t)(255 * powf(v / 255.f, .82f) + .5f) : 0; } } // slightly heavier stems read better at 1x
  return g;
}

// ---- shaped line cache
typedef struct { uint32_t gid; uint8_t sc; float x, y; int cluster; } Pos;
typedef struct { char *s; int len, weight; double size; Pos *p; int n; float width; } Line;
#define LCACHE 2048
static Line lc[LCACHE];
static int script(uint32_t c, int w, bool mono) { if (c >= 0xe00 && c < 0xe80) return 1; if (mono) return 2; (void)w; return 0; }
static Line *shape(const char *s, int len, double size, int weight) { // weight >= 10 selects mono
  uint32_t h = 2166136261u; for (int i = 0; i < len; i++) { h ^= (uint8_t)s[i]; h *= 16777619; } h ^= (uint32_t)(size * 16) * 31 + weight * 7919; h ^= h >> 15;
  Line *l = &lc[h % LCACHE]; if (l->s && l->len == len && l->size == size && l->weight == weight && !memcmp(l->s, s, len)) return l;
  free(l->s); free(l->p); memset(l, 0, sizeof *l); l->s = malloc(len + 1); if (!l->s) abort(); memcpy(l->s, s, len); l->s[len] = 0; l->len = len; l->size = size; l->weight = weight;
  bool mono = weight >= 10; int w = weight % 10; if (w > 3) w = 3; static hb_buffer_t *buf; if (!buf) buf = hb_buffer_create();
  int i = 0, cap = 0; float x = 0;
  while (i < len) {
    uint32_t c; int j = i + utf8_decode(s + i, len - i, &c), sc = script(c, w, mono);
    while (j < len) { int n = utf8_decode(s + j, len - j, &c), t = c == ' ' ? sc : script(c, w, mono); if (t != sc) break; j += n; }
    Face *f = face(sc, w); setsize(f, size); hb_buffer_clear_contents(buf); hb_buffer_add_utf8(buf, s, len, i, j - i); hb_buffer_guess_segment_properties(buf);
    hb_feature_t nolig = {HB_TAG('c', 'a', 'l', 't'), 0, 0, (unsigned)-1}; hb_shape(f->hb, buf, &nolig, mono ? 1 : 0);
    unsigned n; hb_glyph_info_t *gi = hb_buffer_get_glyph_infos(buf, &n); hb_glyph_position_t *gp = hb_buffer_get_glyph_positions(buf, &n);
    if (l->n + (int)n > cap) { cap = (l->n + n) * 2; l->p = realloc(l->p, cap * sizeof(Pos)); if (!l->p) abort(); }
    for (unsigned k = 0; k < n; k++) { if (s[gi[k].cluster] == '\t') { gi[k].codepoint = FT_Get_Char_Index(f->ft, ' '); gp[k].x_offset = gp[k].y_offset = 0; gp[k].x_advance = 4 * hb_font_get_glyph_h_advance(f->hb, gi[k].codepoint); } // a tab is four spaces wide
      l->p[l->n++] = (Pos){gi[k].codepoint, sc, x + gp[k].x_offset / 64.f, gp[k].y_offset / 64.f, gi[k].cluster}; x += gp[k].x_advance / 64.f; }
    i = j;
  }
  l->width = x; return l;
}
float draw_text(Surface *s, double x, double y, const char *str, int len, double size, uint32_t color, int weight) {
  if (len <= 0 || size < 1 || size > 400) return 0;
  Line *l = shape(str, len, size, weight); if (!s) return l->width;
  if (y + size < s->clip.y0 || y - size * 1.4 > s->clip.y1) return l->width;
  int by = (int)floor(y + .5);
  for (int i = 0; i < l->n; i++) { Pos *p = &l->p[i]; double gx = x + p->x; if (gx > s->clip.x1) continue; int ix = (int)floor(gx), sub = (int)((gx - ix) * 4) & 3; if (size > 40) sub = 0; Glyph *g = glyph(p->sc, weight % 10 > 3 ? 3 : weight % 10, p->gid, size, sub); if (g->px) draw_mask(s, ix + g->left, by - g->top - (int)lrintf(p->y), g->px, g->w, g->h, g->w, color); }
  return l->width;
}
void draw_cell(Surface *s, int x, int y, int cw, const uint32_t *cps, int n, double size, uint32_t color, bool bold) {
  int w = bold ? 2 : 0, sc = cps[0] >= 0xe00 && cps[0] < 0xe80 ? 1 : 2;
  if (n == 1 && sc == 2) { Face *f = face(sc, w); uint32_t gid = FT_Get_Char_Index(f->ft, cps[0]); if (!gid) { fill_path(s, "R0 0 6 9 1 r1 1 4 7 1", x + 1, y - 9, 1, 0, color, color, false); return; } Glyph *g = glyph(sc, w, gid, size, 0); if (g->px) draw_mask(s, x + g->left, y - g->top, g->px, g->w, g->h, g->w, color); return; }
  char b[32]; int len = 0; for (int i = 0; i < n && len < 24; i++) len += utf8_encode(cps[i], b + len); float tw = draw_text(NULL, 0, 0, b, len, size, 0, 10 + w); draw_text(s, x + (cw - tw) / 2, y, b, len, size, color, 10 + w);
}

// ---------------------------------------------------------------- Wavy API
#define FN(name) static Value name(int argc, Value *args)
// measuring uses the size that will be on the screen, so carets and lines fit the drawn glyphs; results are in units
static bool styleargs(int argc, Value *args, int i, double *size, int *weight) { // size, weight ("regular" 400 .. 700, or "mono"/"mono bold" as 1400/1700)
  if (!arg_num(args, i, size)) return false;
  double w = 400; if (argc > i + 1 && !IS_NULL(args[i + 1]) && !arg_num(args, i + 1, &w)) return false;
  *size *= ui_scale; int m = w >= 1000; if (m) w -= 1000; int k = (int)((w - 400) / 100); *weight = m * 10 + (k < 0 ? 0 : k > 3 ? 3 : k); return true;
}
// g.text(x, y, text, size, color, weight = 400, align = 0): y is the vertical middle of the line
FN(g_text) { // drawn in pixels: the glyphs are made for the scale of the surface, never stretched
  Surface *s = ((ObjHandle *)AS_OBJ(args[-1]))->ptr; NUM(0, x); NUM(1, y); Value sv = wv_tostr(args[2]); ObjString *t = AS_STR(sv); NUM(3, size); NUM(4, col); double wt = 400; if (argc > 5 && !IS_NULL(args[5]) && !arg_num(args, 5, &wt)) return V_NULL; OPTNUM(6, al, 0);
  int m = wt >= 1000; if (m) wt -= 1000; int k = (int)((wt - 400) / 100), w = m * 10 + (k < 0 ? 0 : k > 3 ? 3 : k); x *= s->k; y *= s->k; size *= s->k; if (al) x -= draw_text(NULL, 0, 0, t->s, t->len, size, 0, w) * (al == 1 ? .5 : 1);
  return V_NUM(draw_text(s, x, y + size * .355, t->s, t->len, size, premul((uint32_t)(int64_t)col), w) / s->k);
}
FN(x_measure) { Value v = wv_tostr(args[0]); double size; int w; if (!styleargs(argc, args, 1, &size, &w)) return V_NULL; return V_NUM(draw_text(NULL, 0, 0, AS_CSTR(v), AS_STR(v)->len, size, 0, w) / ui_scale); }
static bool combining(uint32_t c) { return c == 0xe31 || (c >= 0xe34 && c <= 0xe3a) || (c >= 0xe47 && c <= 0xe4e) || (c >= 0x300 && c < 0x370) || c == 0x200d || (c >= 0xfe00 && c <= 0xfe0f); }
// xs(text, size, weight): list of caret x positions, one per character plus the end
FN(x_xs) {
  STR(0, t); double size; int w; if (!styleargs(argc, args, 1, &size, &w)) return V_NULL; ObjList *o = wv_list(); if (!t->len) { wv_push_item(o, V_NUM(0)); return V_OBJ(o); }
  Line *l = shape(t->s, t->len, size, w); int k = 0; float last = 0; uint32_t c;
  for (int i = 0; i < t->len;) { int n = utf8_decode(t->s + i, t->len - i, &c); while (k < l->n && l->p[k].cluster < i) k++; if (k < l->n && l->p[k].cluster == i && !combining(c)) last = l->p[k].x; else if (k >= l->n && !combining(c)) last = l->width; wv_push_item(o, V_NUM(last / ui_scale)); i += n; }
  wv_push_item(o, V_NUM(l->width / ui_scale)); return V_OBJ(o);
}
FN(x_fit) { // shorten with an ellipsis so the text fits
  Value v = wv_tostr(args[0]); ObjString *t = AS_STR(v); NUM(1, max); double size; int w; if (!styleargs(argc, args, 2, &size, &w)) return V_NULL; max *= ui_scale; if (draw_text(NULL, 0, 0, t->s, t->len, size, 0, w) <= max) return v;
  float room = max - draw_text(NULL, 0, 0, "…", 3, size, 0, w); Line *l = shape(t->s, t->len, size, w); int cut = 0; for (int k = 0; k < l->n; k++) { if (l->p[k].x > room) break; cut = l->p[k].cluster; }
  uint32_t c; while (cut > 0) { utf8_decode(t->s + cut, t->len - cut, &c); if (!combining(c)) break; do cut--; while (cut > 0 && (t->s[cut] & 0xc0) == 0x80); } char *b = malloc(cut + 4); if (!b) abort(); memcpy(b, t->s, cut); memcpy(b + cut, "…", 3); Value r = V_OBJ(wv_str(b, cut + 3)); free(b); return r;
}
// wrap(text, width, size, weight): list of lines. Thai has no spaces, so a line may
// also break before a leading vowel (with a fifth argument: list of character positions where lines start)
// or a consonant that starts a new cluster.
FN(x_wrap) {
  STR(0, t); NUM(1, max); double size; int w; if (!styleargs(argc, args, 2, &size, &w)) return V_NULL; max *= ui_scale; bool starts = argc > 4 && !IS_FALSEY(args[4]); ObjList *o = wv_list(); int ls = 0;
#define LINE(p, n) wv_push_item(o, starts ? V_NUM(utf8_len(t->s, (int)((p) - t->s))) : V_OBJ(wv_str(p, n)))
  for (int i = 0; i <= t->len; i++) if (i == t->len || t->s[i] == '\n') {
    int a = ls;
    while (a < i) {
      if (i - a > 4000) { int q = a + 4000; while ((t->s[q] & 0xc0) == 0x80) q--; i = q; } // very long lines are shaped in pieces
      Line *l = shape(t->s + a, i - a, size, w); if (l->width <= max) { LINE(t->s + a, i - a); a = i; break; }
      int lim = 0; for (int k = 0; k < l->n; k++) { float end = k + 1 < l->n ? l->p[k + 1].x : l->width; if (end > max) { lim = l->p[k].cluster; break; } }
      int cut = -1, soft = -1, p = 0; uint32_t c, prev = 0; const char *z = t->s + a;
      while (p <= lim && p < i - a) { int n = utf8_decode(z + p, i - a - p, &c); if (p > 0 && prev == ' ') cut = p; bool thai = c >= 0xe01 && c <= 0xe44 && !combining(c) && c != 0xe30 && c != 0xe32 && c != 0xe33, lead = prev >= 0xe40 && prev <= 0xe44; uint32_t next; utf8_decode(z + p + n, i - a - p - n, &next); bool stuck = prev == 0xe31 || prev == 0xe47 || next == 0xe4c; // a final consonant stays with its syllable
        if (p > 0 && !stuck && ((thai && !lead) || c >= 0x2e80)) soft = p; if (thai && c >= 0xe40 && p > 0) cut = p; prev = c; p += n; }
      if (cut < 1 || (soft > cut && draw_text(NULL, 0, 0, z, cut, size, 0, w) < max * .7f)) cut = cut > soft ? cut : soft; if (cut < 1) cut = lim; if (cut < 1) { cut = utf8_decode(z, i - a, &c); }
      int e = cut; while (e > 0 && z[e - 1] == ' ') e--; LINE(z, e); a += cut;
    }
    if (ls == i) LINE(t->s + i, 0);
    ls = i + (i < t->len && t->s[i] == '\n');
    if (ls == i && i < t->len) i--; // continued a long line
  }
  return V_OBJ(o);
}
FN(x_combining) { STR(0, t); uint32_t c; utf8_decode(t->s, t->len, &c); return V_BOOL(combining(c)); }
void text_open(void) {
  wv_method(&K_SURFACE, "text", g_text, 5, 7); ObjMap *m = wv_module("gfx");
  wv_def(m, "measure", x_measure, 2, 3); wv_def(m, "xs", x_xs, 2, 3); wv_def(m, "fit", x_fit, 3, 4); wv_def(m, "wrap", x_wrap, 3, 5); wv_def(m, "combining", x_combining, 1, 1);
}
