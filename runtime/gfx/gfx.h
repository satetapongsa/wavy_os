// Software renderer: 32-bit premultiplied ARGB surfaces.
#ifndef GFX_H
#define GFX_H
#include "../lang/wavy.h"
typedef struct { int x0, y0, x1, y1; } Rect;
typedef struct Surface { int w, h; uint32_t *px; Rect clip; Rect stack[32]; int nstack; bool borrowed; } Surface;
extern HandleKind K_SURFACE;
Surface *surface_new(int w, int h);
void surface_free(void *s);
uint32_t premul(uint32_t c);       // 0xAARRGGBB -> premultiplied; alpha 0 means opaque
void blend_row(uint32_t *d, const uint32_t *s, int n);
void fill_row(uint32_t *d, uint32_t c, int n); // c is premultiplied
void fill_rect(Surface *s, int x, int y, int w, int h, uint32_t c);
void draw_mask(Surface *s, int x, int y, const uint8_t *m, int w, int h, int stride, uint32_t c);
void fill_path(Surface *s, const char *d, double ox, double oy, double sc, double stroke, uint32_t c1, uint32_t c2, bool grad);
float draw_text(Surface *s, double x, double y, const char *str, int len, double size, uint32_t color, int weight); // y is the baseline; s may be NULL to measure
void draw_cell(Surface *s, int x, int y, int cw, const uint32_t *cps, int n, double size, uint32_t color, bool bold);
void text_open(void);
void gfx_open(void);
static inline uint32_t mul255(uint32_t c, uint32_t a) { // scale all four channels by a/255
  uint32_t rb = (c & 0xff00ff) * a + 0x800080, ag = (c >> 8 & 0xff00ff) * a + 0x800080;
  rb = (rb + (rb >> 8 & 0xff00ff)) >> 8 & 0xff00ff; ag = (ag + (ag >> 8 & 0xff00ff)) & 0xff00ff00; return rb | ag;
}
static inline uint32_t over(uint32_t d, uint32_t s) { return s + mul255(d, 255 - (s >> 24)); }
#endif
