// Terminal emulator (VT100/xterm subset): escape parser, grid, scrollback and drawing.
#include "term.h"
#include <errno.h>
#include <math.h>
#include <signal.h>
#include <sys/ioctl.h>
#include <unistd.h>

HandleKind K_TERM = {.name = "terminal", .free = term_free};
enum { A_BOLD = 1, A_DIM = 2, A_UL = 4, A_INV = 8, A_WIDE = 16 };
#define HIST 3000
static void clearcells(Term *t, int y, int x0, int x1) { Cell b = {.ch = ' ', .bg = t->bg}; for (int x = x0; x < x1; x++) t->grid[y * t->cols + x] = b; }
Term *term_new(int cols, int rows) {
  Term *t = calloc(1, sizeof *t); if (!t) abort();
  t->cols = cols; t->rows = rows; t->bot = rows - 1; t->fd = -1; t->grid = calloc((size_t)cols * rows, sizeof(Cell)); t->alt = calloc((size_t)cols * rows, sizeof(Cell)); if (!t->grid || !t->alt) abort();
  for (int y = 0; y < rows; y++) clearcells(t, y, 0, cols);
  return t;
}
void term_free(void *p) { Term *t = p; if (t->fd >= 0) close(t->fd); if (t->pid > 0 && !t->dead) kill(-t->pid, SIGHUP); for (int i = 0; i < t->nhist; i++) free(t->hist[i]); free(t->hist); free(t->histw); free(t->grid); free(t->alt); free(t->out); free(t); }
// Input is queued, so pasting a lot of text into a slow program never blocks the desktop
void term_flush(Term *t) { size_t o = 0; while (t->fd >= 0 && o < t->nout) { ssize_t r = write(t->fd, t->out + o, t->nout - o); if (r > 0) o += r; else if (r < 0 && errno == EINTR) continue; else break; } if (o) { memmove(t->out, t->out + o, t->nout - o); t->nout -= o; } }
bool term_send(Term *t, const char *s, size_t n) {
  if (t->fd < 0 || t->nout + n > 16 << 20) return false;
  if (t->nout + n > t->capout) { t->capout = (t->nout + n) * 2; t->out = realloc(t->out, t->capout); if (!t->out) abort(); }
  memcpy(t->out + t->nout, s, n); t->nout += n; term_flush(t); return true;
}
static void tohist(Term *t, int y) {
  if (t->nhist == HIST) { free(t->hist[0]); memmove(t->hist, t->hist + 1, (HIST - 1) * sizeof *t->hist); memmove(t->histw, t->histw + 1, (HIST - 1) * sizeof(int)); t->nhist--; }
  if (t->nhist == t->chist) { t->chist = t->chist ? t->chist * 2 : 128; t->hist = realloc(t->hist, t->chist * sizeof *t->hist); t->histw = realloc(t->histw, t->chist * sizeof(int)); if (!t->hist || !t->histw) abort(); }
  Cell *r = t->grid + y * t->cols; int w = t->cols; while (w && r[w - 1].ch == ' ' && !r[w - 1].bg) w--;
  Cell *c = malloc((w ? w : 1) * sizeof(Cell)); if (!c) abort(); memcpy(c, r, w * sizeof(Cell)); t->hist[t->nhist] = c; t->histw[t->nhist++] = w; if (t->view) t->view = t->view < t->nhist ? t->view + 1 : t->nhist;
}
static void scrollup(Term *t, int a, int b, int n) { if (n > b - a + 1) n = b - a + 1; if (a == 0 && !t->onalt) for (int i = 0; i < n; i++) tohist(t, i); memmove(t->grid + a * t->cols, t->grid + (a + n) * t->cols, (size_t)(b - a + 1 - n) * t->cols * sizeof(Cell)); for (int y = b - n + 1; y <= b; y++) clearcells(t, y, 0, t->cols); }
static void scrolldown(Term *t, int a, int b, int n) { if (n > b - a + 1) n = b - a + 1; memmove(t->grid + (a + n) * t->cols, t->grid + a * t->cols, (size_t)(b - a + 1 - n) * t->cols * sizeof(Cell)); for (int y = a; y < a + n; y++) clearcells(t, y, 0, t->cols); }
static void newline(Term *t) { if (t->cy == t->bot) scrollup(t, t->top, t->bot, 1); else if (t->cy < t->rows - 1) t->cy++; }
static bool mark(uint32_t c) { return c == 0xe31 || (c >= 0xe34 && c <= 0xe3a) || (c >= 0xe47 && c <= 0xe4e) || (c >= 0x300 && c < 0x370); }
static bool wide(uint32_t c) { return c >= 0x1100 && (c < 0x1160 || (c >= 0x2e80 && c < 0xa4d0 && c != 0x303f) || (c >= 0xac00 && c < 0xd7a4) || (c >= 0xf900 && c < 0xfb00) || (c >= 0xfe30 && c < 0xfe70) || (c >= 0xff00 && c < 0xff61) || (c >= 0xffe0 && c < 0xffe7) || (c >= 0x1f300 && c < 0x1f650) || (c >= 0x1f680 && c < 0x1f700) || (c >= 0x1f900 && c < 0x1fa00) || (c >= 0x20000 && c < 0x3fffe)); }
static void put(Term *t, uint32_t c) {
  if (mark(c)) { int x = t->wrapnext ? t->cx : t->cx - 1; if (x < 0) return; Cell *k = &t->grid[t->cy * t->cols + x]; if (!k->mark[0]) k->mark[0] = c; else if (!k->mark[1]) k->mark[1] = c; return; }
  if (t->linegfx && c >= 0x60 && c < 0x7f) { static const uint16_t g[] = {0x25c6, 0x2592, 0x2409, 0x240c, 0x240d, 0x240a, 0xb0, 0xb1, 0x2424, 0x240b, 0x2518, 0x2510, 0x250c, 0x2514, 0x253c, 0x23ba, 0x23bb, 0x2500, 0x23bc, 0x23bd, 0x251c, 0x2524, 0x2534, 0x252c, 0x2502, 0x2264, 0x2265, 0x3c0, 0x2260, 0xa3, 0xb7}; c = g[c - 0x60]; }
  if ((c >= 0x200b && c < 0x2010) || (c >= 0xfe00 && c < 0xfe10) || c == 0xfeff) return;
  int w = wide(c) && t->cols > 1 ? 2 : 1; t->last = c;
  if (t->wrapnext || (w == 2 && t->cx == t->cols - 1 && !t->nowrap)) { t->cx = 0; newline(t); t->wrapnext = false; }
  if (t->cx + w > t->cols) t->cx = t->cols - w;
  Cell *k = t->grid + t->cy * t->cols + t->cx; if (!k->ch && t->cx) k[-1] = (Cell){.ch = ' ', .bg = k[-1].bg}; // half of a wide character was overwritten
  if (t->cx + w < t->cols && !k[w].ch) k[w].ch = ' ';
  k[0] = (Cell){c, {0, 0}, t->fg, t->bg, t->attr | (w == 2 ? A_WIDE : 0)}; if (w == 2) k[1] = (Cell){.ch = 0, .bg = t->bg, .attr = t->attr};
  if (t->cx + w >= t->cols) { t->cx = t->cols - 1; t->wrapnext = !t->nowrap; } else t->cx += w;
}
static void swapalt(Term *t, bool on) { if (t->onalt == on) return; Cell *g = t->grid; t->grid = t->alt; t->alt = g; t->onalt = on; t->view = 0; if (on) for (int y = 0; y < t->rows; y++) clearcells(t, y, 0, t->cols); }
static void sgr(Term *t) {
  for (int i = 0; i < t->np; i++) {
    int p = t->par[i];
    if (p == 0) { t->fg = t->bg = 0; t->attr = 0; } else if (p == 1) t->attr |= A_BOLD; else if (p == 2) t->attr |= A_DIM; else if (p == 4) t->attr |= A_UL; else if (p == 7) t->attr |= A_INV; else if (p == 22) t->attr &= ~(A_BOLD | A_DIM); else if (p == 24) t->attr &= ~A_UL; else if (p == 27) t->attr &= ~A_INV;
    else if (p >= 30 && p < 38) t->fg = p - 30 + 1; else if (p >= 90 && p < 98) t->fg = p - 90 + 9; else if (p == 39) t->fg = 0; else if (p >= 40 && p < 48) t->bg = p - 40 + 1; else if (p >= 100 && p < 108) t->bg = p - 100 + 9; else if (p == 49) t->bg = 0;
    else if ((p == 38 || p == 48) && i + 2 < t->np && t->par[i + 1] == 5) { uint32_t c = (t->par[i + 2] & 255) + 1; if (p == 38) t->fg = c; else t->bg = c; i += 2; }
    else if ((p == 38 || p == 48) && i + 4 < t->np && t->par[i + 1] == 2) { uint32_t c = 0xff000000 | (t->par[i + 2] & 255) << 16 | (t->par[i + 3] & 255) << 8 | (t->par[i + 4] & 255); if (p == 38) t->fg = c; else t->bg = c; i += 4; }
  }
}
static void reply(Term *t, const char *s) { int n = strlen(s); if (t->nreply + n < (int)sizeof t->reply) { memcpy(t->reply + t->nreply, s, n); t->nreply += n; } }
static void savecur(Term *t);
static int lim(int v, int a, int b) { return v < a ? a : v > b ? b : v; }
static void savecur(Term *t) { t->sx = t->cx; t->sy = t->cy; t->sfg = t->fg; t->sbg = t->bg; t->sattr = t->attr; }
static void loadcur(Term *t) { t->cx = lim(t->sx, 0, t->cols - 1); t->cy = lim(t->sy, 0, t->rows - 1); t->fg = t->sfg; t->bg = t->sbg; t->attr = t->sattr; t->wrapnext = false; }
static void softreset(Term *t) { t->fg = t->bg = t->attr = 0; t->top = 0; t->bot = t->rows - 1; t->hide = t->appkeys = t->bracket = t->linegfx = t->nowrap = t->origin = t->mousesgr = false; t->mouse = 0; }
static void csi(Term *t, char c) {
  int p = t->np ? t->par[0] : 0, n = lim(p, 1, 9999), q = t->np > 1 ? t->par[1] : 0; if (c != 'm') t->wrapnext = false;
  if (t->priv == '?') { if (c == 'h' || c == 'l') for (int i = 0; i < t->np; i++) { bool on = c == 'h'; switch (t->par[i]) { case 1: t->appkeys = on; break; case 25: t->hide = !on; break; case 47: case 1047: swapalt(t, on); break; case 1048: if (on) savecur(t); else loadcur(t); break; case 1049: if (on == t->onalt) break; if (on) savecur(t); swapalt(t, on); if (!on) loadcur(t); break; case 6: t->origin = on; t->cx = 0; t->cy = on ? t->top : 0; break; case 7: t->nowrap = !on; break; case 1000: case 1002: case 1003: t->mouse = on ? t->par[i] : 0; break; case 1006: t->mousesgr = on; break; case 2004: t->bracket = on; break; } } return; }
  if (t->priv == '!' && c == 'p') { softreset(t); return; }
  if (t->priv == '>' && c == 'c') { reply(t, "\033[>41;354;0c"); return; }
  if (t->priv) return;
  switch (c) {
    case 'A': t->cy = lim(t->cy - n, t->cy >= t->top ? t->top : 0, t->rows - 1); break; case 'B': case 'e': t->cy = lim(t->cy + n, 0, t->cy <= t->bot ? t->bot : t->rows - 1); break; case 'C': case 'a': t->cx = lim(t->cx + n, 0, t->cols - 1); break; case 'D': t->cx = lim(t->cx - n, 0, t->cols - 1); break;
    case 'E': t->cx = 0; t->cy = lim(t->cy + n, 0, t->rows - 1); break; case 'F': t->cx = 0; t->cy = lim(t->cy - n, 0, t->rows - 1); break; case 'G': case '`': t->cx = lim(n - 1, 0, t->cols - 1); break; case 'd': t->cy = lim(n - 1 + (t->origin ? t->top : 0), 0, t->rows - 1); break;
    case 'b': if (t->last) for (int i = 0; i < n && i < t->cols * t->rows; i++) put(t, t->last); break; case 'I': while (n--) t->cx = lim((t->cx / 8 + 1) * 8, 0, t->cols - 1); break; case 'Z': while (n-- && t->cx) t->cx = (t->cx - 1) / 8 * 8; break;
    case 'H': case 'f': t->cy = lim((p ? p : 1) - 1 + (t->origin ? t->top : 0), 0, t->origin ? t->bot : t->rows - 1); t->cx = lim(q - 1, 0, t->cols - 1); break;
    case 'J': if (p == 0) { clearcells(t, t->cy, t->cx, t->cols); for (int y = t->cy + 1; y < t->rows; y++) clearcells(t, y, 0, t->cols); } else if (p == 1) { for (int y = 0; y < t->cy; y++) clearcells(t, y, 0, t->cols); clearcells(t, t->cy, 0, t->cx + 1); } else { for (int y = 0; y < t->rows; y++) clearcells(t, y, 0, t->cols); if (p == 3) { for (int i = 0; i < t->nhist; i++) free(t->hist[i]); t->nhist = 0; t->view = 0; } } break;
    case 'K': clearcells(t, t->cy, p == 0 ? t->cx : 0, p == 1 ? t->cx + 1 : t->cols); break;
    case 'L': if (t->cy >= t->top && t->cy <= t->bot) scrolldown(t, t->cy, t->bot, n); break;
    case 'M': if (t->cy >= t->top && t->cy <= t->bot) { bool a = t->onalt; t->onalt = true; scrollup(t, t->cy, t->bot, n); t->onalt = a; } break;
    case 'P': { Cell *r = t->grid + t->cy * t->cols; n = lim(n, 1, t->cols - t->cx); memmove(r + t->cx, r + t->cx + n, (t->cols - t->cx - n) * sizeof(Cell)); clearcells(t, t->cy, t->cols - n, t->cols); break; }
    case '@': { Cell *r = t->grid + t->cy * t->cols; n = lim(n, 1, t->cols - t->cx); memmove(r + t->cx + n, r + t->cx, (t->cols - t->cx - n) * sizeof(Cell)); clearcells(t, t->cy, t->cx, t->cx + n); break; }
    case 'X': clearcells(t, t->cy, t->cx, lim(t->cx + n, 0, t->cols)); break; case 'S': scrollup(t, t->top, t->bot, n); break; case 'T': scrolldown(t, t->top, t->bot, n); break;
    case 'm': if (!t->np) t->np = 1; sgr(t); break; case 'n': if (p == 6) { char b[32]; snprintf(b, sizeof b, "\033[%d;%dR", t->cy + 1, t->cx + 1); reply(t, b); } else if (p == 5) reply(t, "\033[0n"); break; case 'c': reply(t, "\033[?62;22c"); break;
    case 'r': t->top = lim(p - 1, 0, t->rows - 1); t->bot = q ? lim(q - 1, 0, t->rows - 1) : t->rows - 1; if (t->top >= t->bot) { t->top = 0; t->bot = t->rows - 1; } t->cx = 0; t->cy = t->origin ? t->top : 0; break; case 's': savecur(t); break; case 'u': loadcur(t); break;
  }
}
void term_feed(Term *t, const char *s, int n) {
  for (int i = 0; i < n; i++) {
    uint8_t c = s[i];
    if (t->state == 3) { if (c == 7 || c == 27) { t->osc[t->nosc] = 0; if ((t->osc[0] == '0' || t->osc[0] == '2') && t->osc[1] == ';') snprintf(t->title, sizeof t->title, "%.120s", t->osc + 2); t->state = c == 27 ? 4 : 0; } else if (t->nosc < 255) t->osc[t->nosc++] = c; continue; }
    if (t->state == 4) { t->state = 0; if (c == '\\') continue; }
    if (t->state == 7) { if (c == 27) t->state = 4; else if (c == 7 || c == 24) t->state = 0; continue; } // device strings are not used
    if (t->state == 8) { t->state = 0; if (t->nosc == '#' && c == '8') for (int k = 0; k < t->cols * t->rows; k++) t->grid[k] = (Cell){.ch = 'E'}; continue; }
    if (c < 32 || c == 127) { t->ulen = 0; switch (c) { case 27: t->state = 1; break; case '\n': case 11: case 12: t->wrapnext = false; newline(t); break; case '\r': t->cx = 0; t->wrapnext = false; break; case 8: if (t->cx) t->cx--; t->wrapnext = false; break; case 9: t->cx = lim((t->cx / 8 + 1) * 8, 0, t->cols - 1); break; case 14: t->linegfx = true; break; case 15: t->linegfx = false; break; case 24: case 26: t->state = 0; break; } continue; }
    if (t->state == 1) {
      t->state = 0;
      switch (c) { case '[': t->state = 2; t->np = 0; t->priv = 0; memset(t->par, 0, sizeof t->par); break; case ']': t->state = 3; t->nosc = 0; break; case '(': t->state = 5; break; case ')': t->state = 6; break; case '7': savecur(t); break; case '8': loadcur(t); break; case 'P': case 'X': case '^': case '_': t->state = 7; break; case '#': case '%': case ' ': case '*': case '+': t->state = 8; t->nosc = c; break;
        case 'D': newline(t); break; case 'E': t->cx = 0; newline(t); break; case 'M': if (t->cy == t->top) scrolldown(t, t->top, t->bot, 1); else if (t->cy) t->cy--; break; case 'c': swapalt(t, false); softreset(t); t->cx = t->cy = 0; for (int y = 0; y < t->rows; y++) clearcells(t, y, 0, t->cols); break; }
      continue;
    }
    if (t->state == 5 || t->state == 6) { if (t->state == 5) t->linegfx = c == '0'; t->state = 0; continue; }
    if (t->state == 2) {
      if (c >= '0' && c <= '9') { if (!t->np) t->np = 1; int *p = &t->par[t->np - 1]; if (*p < 100000) *p = *p * 10 + c - '0'; } else if (c == ';' || c == ':') { if (!t->np) t->np = 1; if (t->np < 16) t->np++; } else if ((c >= '<' && c <= '?') || (c >= ' ' && c < '0')) t->priv = c; else if (c >= 0x40) { t->state = 0; csi(t, c); }
      continue;
    }
    if (c < 0x80) { t->ulen = 0; put(t, c); continue; }
    if (c >= 0xc0) { t->ulen = c >= 0xf0 ? 3 : c >= 0xe0 ? 2 : 1; t->u = c & (c >= 0xf0 ? 7 : c >= 0xe0 ? 15 : 31); } else if (t->ulen) { t->u = t->u << 6 | (c & 63); if (!--t->ulen) put(t, t->u); }
  }
}
void term_resize(Term *t, int cols, int rows) {
  cols = lim(cols, 2, 500); rows = lim(rows, 2, 300); if (cols == t->cols && rows == t->rows) return;
  if (!t->onalt) while (t->cy >= rows) { int b = t->bot; t->bot = t->rows - 1; scrollup(t, 0, t->rows - 1, 1); t->bot = b; t->cy--; }
  for (int k = 0; k < 2; k++) { Cell **g = k ? &t->alt : &t->grid; Cell *o = *g, *n = calloc((size_t)cols * rows, sizeof(Cell)); if (!n) abort(); for (int i = 0; i < cols * rows; i++) n[i].ch = ' '; for (int y = 0; y < rows && y < t->rows; y++) memcpy(n + y * cols, o + y * t->cols, (cols < t->cols ? cols : t->cols) * sizeof(Cell)); free(o); *g = n; }
  t->cols = cols; t->rows = rows; t->top = 0; t->bot = rows - 1; t->cx = lim(t->cx, 0, cols - 1); t->cy = lim(t->cy, 0, rows - 1); t->wrapnext = false; t->selon = false;
  if (t->fd >= 0) { struct winsize w = {rows, cols, 0, 0}; ioctl(t->fd, TIOCSWINSZ, &w); }
}
static const uint32_t pal16[16] = {0xff2b303b, 0xffff6b68, 0xff5fd38d, 0xffffc857, 0xff5aa9ff, 0xffc792ea, 0xff4fd6d2, 0xffd8dee9, 0xff6b7280, 0xffff8a80, 0xff8ae6ae, 0xffffd97d, 0xff8cc4ff, 0xffd9b3f5, 0xff84e8e4, 0xffffffff};
static uint32_t color(uint32_t c, uint32_t def) { if (!c) return def; if (c > 256) return c; c--; if (c < 16) return pal16[c]; if (c < 232) { static const uint8_t v[6] = {0, 95, 135, 175, 215, 255}; c -= 16; return 0xff000000 | v[c / 36] << 16 | v[c / 6 % 6] << 8 | v[c % 6]; } c = 8 + (c - 232) * 10; return 0xff000000 | c << 16 | c << 8 | c; }
static Cell *rowat(Term *t, int y, int *w) { int a = t->nhist - t->view + y; if (a < t->nhist) { *w = t->histw[a]; return t->hist[a]; } *w = t->cols; return t->grid + (a - t->nhist) * t->cols; }
static bool selected(Term *t, int x, int y) { if (!t->selon) return false; int a = t->sel[1] * 10000 + t->sel[0], b = t->sel[3] * 10000 + t->sel[2], p = (y + t->nhist - t->view) * 10000 + x; if (a > b) { int k = a; a = b; b = k; } return p >= a && p < b; }

#define FN(name) static Value name(int argc, Value *args)
#define TERM Term *t = ((ObjHandle *)AS_OBJ(args[-1]))->ptr
// g.term(terminal, x, y, cell_w, cell_h, font_size, fg, show_cursor, cursor_color, selection_color)
FN(g_term) {
  Surface *s = ((ObjHandle *)AS_OBJ(args[-1]))->ptr; Term *t = wv_unhandle(args[0], &K_TERM); if (!t) return wv_error("term: needs a terminal"); INT(1, x); INT(2, y); NUM(3, cw); NUM(4, lh); NUM(5, size); NUM(6, f); NUM(8, cc); NUM(9, sc); uint32_t fg = premul((uint32_t)(int64_t)f), selc = premul((uint32_t)(int64_t)sc); float z = s->k; x = topx(x, z); y = topx(y, z); cw *= z; lh *= z; size *= z; int thin = z < 1.5f ? 1 : (int)(z + .5f); // cells are laid out in pixels
  for (int r = 0; r < t->rows; r++) { int w; Cell *row = rowat(t, r, &w); int py = y + (int)(r * lh + .5), ch = y + (int)((r + 1) * lh + .5) - py, base = (int)(ch / 2 + size * .355 + .5); if (py + ch < s->clip.y0 || py > s->clip.y1) continue;
    for (int c = 0; c < t->cols; c++) {
      Cell k = c < w ? row[c] : (Cell){.ch = ' '}; int px = x + (int)(c * cw + .5), pw = x + (int)((c + 1) * cw + .5) - px; uint32_t cf = color(k.fg, fg), cb = color(k.bg, 0); if (k.attr & A_BOLD && k.fg >= 1 && k.fg <= 8) cf = pal16[k.fg + 7]; if (k.attr & A_INV) { uint32_t q = cf; cf = cb ? cb : 0xff10141c; cb = q; } if (k.attr & A_DIM) cf = mul255(cf, 150);
      if (cb) fill_rect(s, px, py, pw, ch, cb);
      if (selected(t, c, r)) fill_rect(s, px, py, pw, ch, selc);
      if (!t->hide && !t->view && r == t->cy && c == t->cx && !t->dead) { uint32_t q = premul((uint32_t)(int64_t)cc); if (!IS_FALSEY(args[7])) { fill_rect(s, px, py, pw, ch, q); cf = 0xff10141c; } else { fill_rect(s, px, py, pw, thin, q); fill_rect(s, px, py + ch - thin, pw, thin, q); fill_rect(s, px, py, thin, ch, q); fill_rect(s, px + pw - thin, py, thin, ch, q); } }
      if (k.attr & A_UL) fill_rect(s, px, py + ch - 2 * thin, pw, thin, cf);
      if (k.ch == ' ' || !k.ch) continue;
      if (k.attr & A_WIDE) { pw = x + (int)((c + 2) * cw + .5) - px; if (cb) fill_rect(s, px, py, pw, ch, cb); }
      if (k.ch >= 0x2500 && k.ch < 0x2580) { static const struct { uint16_t c; uint8_t m; } bx[] = {{0x2500, 3}, {0x2502, 12}, {0x250c, 10}, {0x2510, 9}, {0x2514, 6}, {0x2518, 5}, {0x251c, 14}, {0x2524, 13}, {0x252c, 11}, {0x2534, 7}, {0x253c, 15}}; int m = 0; for (size_t i = 0; i < sizeof bx / sizeof *bx; i++) if (bx[i].c == k.ch) m = bx[i].m; if (m) { int hx = px + pw / 2, hy = py + ch / 2; if (m & 1) fill_rect(s, px, hy, pw / 2 + thin, thin, cf); if (m & 2) fill_rect(s, hx, hy, pw - pw / 2, thin, cf); if (m & 4) fill_rect(s, hx, py, thin, ch / 2 + thin, cf); if (m & 8) fill_rect(s, hx, hy, thin, ch - ch / 2, cf); continue; } }
      if (k.ch == 0x2588) { fill_rect(s, px, py, pw, ch, cf); continue; }
      uint32_t cp[3] = {k.ch, k.mark[0], k.mark[1]}; draw_cell(s, px, py + base, pw, cp, k.mark[1] ? 3 : k.mark[0] ? 2 : 1, size, cf, k.attr & A_BOLD);
    } }
  return V_NULL;
}
FN(t_resize) { TERM; INT(0, c); INT(1, r); term_resize(t, c, r); return V_NULL; }
FN(t_scroll) { TERM; INT(0, n); if (t->onalt) return V_FALSE; t->view = lim(t->view + n, 0, t->nhist); return V_TRUE; }
FN(t_info) { TERM; ObjMap *m = wv_map(); wv_set(m, "title", wv_cstr(t->title)); wv_set(m, "alive", V_BOOL(!t->dead)); wv_set(m, "appkeys", V_BOOL(t->appkeys)); wv_set(m, "bracket", V_BOOL(t->bracket)); wv_set(m, "alt", V_BOOL(t->onalt)); wv_set(m, "cols", V_NUM(t->cols)); wv_set(m, "rows", V_NUM(t->rows)); wv_set(m, "history", V_NUM(t->nhist)); wv_set(m, "view", V_NUM(t->view)); wv_set(m, "mouse", V_NUM(t->mouse)); return V_OBJ(m); }
FN(t_mouse) { // mouse(kind, button, x, y, held): kind 0 press, 1 release, 2 move; true when the program wanted it
  TERM; INT(0, kind); INT(1, b); INT(2, x); INT(3, y); bool held = !IS_FALSEY(args[4]); if (!t->mouse || t->fd < 0) return V_FALSE; if (kind == 2 && (t->mouse == 1000 || (t->mouse == 1002 && !held))) return V_TRUE;
  x = lim(x, 0, t->cols - 1) + 1; y = lim(y, 0, t->rows - 1) + 1; int code = b + (kind == 2 ? 32 + (held ? 0 : 3) : 0); char s[40]; int n;
  if (t->mousesgr) n = snprintf(s, sizeof s, "\033[<%d;%d;%d%c", code, x, y, kind == 1 ? 'm' : 'M'); else { if (x > 223 || y > 223) return V_TRUE; n = snprintf(s, sizeof s, "\033[M%c%c%c", 32 + (kind == 1 ? 3 : code), 32 + x, 32 + y); }
  term_send(t, s, n); return V_TRUE;
}
FN(t_select) { TERM; if (!argc) { t->selon = false; return V_NULL; } INT(0, x); INT(1, y); INT(2, start); x = lim(x, 0, t->cols); y = lim(y, 0, t->rows - 1) + t->nhist - t->view; if (start) { t->sel[0] = x; t->sel[1] = y; } t->sel[2] = x; t->sel[3] = y; t->selon = t->sel[0] != t->sel[2] || t->sel[1] != t->sel[3]; return V_NULL; }
FN(t_selected) {
  TERM; if (!t->selon) return V_NULL; int a0 = t->sel[0], a1 = t->sel[1], b0 = t->sel[2], b1 = t->sel[3]; if (a1 > b1 || (a1 == b1 && a0 > b0)) { int k = a0; a0 = b0; b0 = k; k = a1; a1 = b1; b1 = k; }
  size_t cap = 256, n = 0; char *o = malloc(cap); if (!o) abort();
  for (int y = a1; y <= b1; y++) { int w; Cell *r; if (y < t->nhist) { r = t->hist[y]; w = t->histw[y]; } else if (y - t->nhist < t->rows) { r = t->grid + (y - t->nhist) * t->cols; w = t->cols; } else break; int e = y == b1 ? (b0 < w ? b0 : w) : w; size_t keep = n; for (int x = y == a1 ? a0 : 0; x < e; x++) { if (n + 16 > cap) { cap *= 2; o = realloc(o, cap); if (!o) abort(); } if (!r[x].ch) continue; n += utf8_encode(r[x].ch, o + n); for (int k = 0; k < 2; k++) if (r[x].mark[k]) n += utf8_encode(r[x].mark[k], o + n); if (r[x].ch != ' ') keep = n; } if (y != b1) { n = keep; o[n++] = '\n'; } }
  Value v = V_OBJ(wv_str(o, (int)n)); free(o); return v;
}
void term_open(void) {
  wv_method(&K_SURFACE, "term", g_term, 10, 10);
#define M(n, f, a, b) wv_method(&K_TERM, n, f, a, b)
  M("resize", t_resize, 2, 2); M("scroll", t_scroll, 1, 1); M("info", t_info, 0, 0); M("mouse", t_mouse, 5, 5); M("select", t_select, 0, 3); M("selected", t_selected, 0, 0);
}
