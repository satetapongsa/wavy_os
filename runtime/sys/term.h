#ifndef TERM_H
#define TERM_H
#include "../gfx/gfx.h"
typedef struct { uint32_t ch; uint16_t mark[2]; uint32_t fg, bg; uint8_t attr; } Cell; // fg/bg: 0 default, 1..256 palette, 0xff...... RGB
typedef struct Term {
  int cols, rows, cx, cy, sx, sy, top, bot; Cell *grid, *alt; Cell **hist; int *histw, nhist, chist; int view;
  uint32_t fg, bg; uint8_t attr; bool hide, onalt, wrapnext, appkeys, bracket, linegfx, nowrap, origin; int mouse; bool mousesgr; uint32_t last, sfg, sbg; uint8_t sattr; int state, np, par[16]; char osc[256]; int nosc; char priv; char title[128]; uint32_t u; int ulen;
  char reply[256]; int nreply; char *out; size_t nout, capout; int sel[4]; bool selon; int pid, fd; bool dead; int code;
} Term;
Term *term_new(int cols, int rows);
void term_free(void *t);
void term_feed(Term *t, const char *s, int n);
void term_resize(Term *t, int cols, int rows);
bool term_send(Term *t, const char *s, size_t n); // queue bytes for the program; false when it stopped reading
void term_flush(Term *t);
void term_open(void);
extern HandleKind K_TERM;
#endif
