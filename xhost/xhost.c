// Shows one X11 program (the web browser) inside a window of the Wavy desktop.
// Usage: wavy-xhost WIDTH HEIGHT MAX_WIDTH MAX_HEIGHT PROGRAM [ARG...]
// It starts a private X server that draws into a memory-mapped file, plays the window manager for it, and speaks
// lines of text with the desktop. Out: ready, d(amage), title, cur(sor), clip, move, zoom, full. In: see command().
// It runs as the user. The X server listens on a private socket with a random cookie, never on the network.
#include <X11/Xatom.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/extensions/XTest.h>
#include <X11/extensions/Xdamage.h>
#include <X11/extensions/Xfixes.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/prctl.h>
#include <sys/random.h>
#include <sys/stat.h>
#include <dirent.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

static Display *dpy; static Window root, me; static Damage damage; static XserverRegion region; static int W, H, damage_ev, fixes_ev;
static char dir[40], auth[64], screen_file[64]; static pid_t server, child; static char **prog;
static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec / 1e9; }
// ---- pointer shapes: the desktop draws the pointer itself, so programs get a cursor theme whose pictures are
// one line high and as wide as the number of the shape
#define NSHAPE 5
static const struct { int id; const char *name; } shapes[] = {{1, "default"}, {2, "text"}, {3, "hand"}, {4, "hresize"}, {5, "resize"},
  {1, "left_ptr"}, {2, "xterm"}, {2, "ibeam"}, {3, "pointer"}, {3, "hand1"}, {3, "hand2"}, {4, "ew-resize"}, {4, "col-resize"}, {4, "e-resize"}, {4, "w-resize"}, {4, "sb_h_double_arrow"}, {5, "nwse-resize"}, {5, "se-resize"}, {5, "nw-resize"}, {5, "ns-resize"}, {5, "row-resize"}, {5, "sb_v_double_arrow"}};
static void theme(bool make) {
  char p[96]; if (make) { snprintf(p, sizeof p, "%s/default", dir); mkdir(p, 0700); snprintf(p, sizeof p, "%s/default/cursors", dir); mkdir(p, 0700); }
  for (size_t i = 0; i < sizeof shapes / sizeof *shapes; i++) { snprintf(p, sizeof p, "%s/default/cursors/%s", dir, shapes[i].name); if (!make) { unlink(p); continue; }
    uint32_t v[16 + 5] = {0x72756358, 16, 0x10000, 1, 0xfffd0002, 24, 28, 36, 0xfffd0002, 24, 1, (uint32_t)shapes[i].id, 1, 0, 0, 0}; for (int k = 0; k < shapes[i].id; k++) v[16 + k] = 0xff000000; FILE *f = fopen(p, "wb"); if (f) { fwrite(v, 4, 16 + (size_t)shapes[i].id, f); fclose(f); } }
  if (!make) { snprintf(p, sizeof p, "%s/default/cursors", dir); rmdir(p); snprintf(p, sizeof p, "%s/default", dir); rmdir(p); } else { setenv("XCURSOR_PATH", dir, 1); setenv("XCURSOR_THEME", "default", 1); setenv("XCURSOR_SIZE", "24", 1); }
}
static void cleanup(void) { theme(false); if (server > 0) kill(server, SIGTERM); if (auth[0]) unlink(auth); if (screen_file[0]) unlink(screen_file); rmdir(dir); }
static void sweep(void) { // folders left by a run that was stopped without warning: only our own, and only the files named here
  DIR *d = opendir("/tmp"); if (!d) return; struct dirent *e; struct stat st; char x[7]; int pid;
  while ((e = readdir(d))) { if (strlen(e->d_name) > 30 || sscanf(e->d_name, "wavy-x-%d-%6s", &pid, x) != 2 || !kill(pid, 0) || errno != ESRCH) continue;
    snprintf(dir, sizeof dir, "/tmp/%s", e->d_name); if (lstat(dir, &st) || !S_ISDIR(st.st_mode) || st.st_uid != getuid()) continue;
    snprintf(auth, sizeof auth, "%s/auth", dir); snprintf(screen_file, sizeof screen_file, "%s/Xvfb_screen0", dir); cleanup(); auth[0] = screen_file[0] = 0; }
  closedir(d);
}
static _Noreturn void quit(int code) { fflush(stdout); cleanup(); _exit(code); }
static int on_error(Display *d, XErrorEvent *e) { (void)d; (void)e; return 0; } // windows may vanish at any time
static int on_lost(Display *d) { (void)d; quit(1); }

// ---- atoms
enum { NAME, UTF8, PROTOCOLS, DELETE, TAKE_FOCUS, WMSTATE, STATE, FULL, MAXV, MAXH, SUPPORTED, CHECK, ACTIVE, WORKAREA, DESKTOPS, DESKTOP, GEOMETRY, MOVERESIZE, EXTENTS, TYPE, DIALOG, CLIPBOARD, TARGETS, PLAIN, PROP, INCR, CLOSE, NATOM };
static Atom A[NATOM]; static char *names[] = {"_NET_WM_NAME", "UTF8_STRING", "WM_PROTOCOLS", "WM_DELETE_WINDOW", "WM_TAKE_FOCUS", "WM_STATE", "_NET_WM_STATE", "_NET_WM_STATE_FULLSCREEN", "_NET_WM_STATE_MAXIMIZED_VERT", "_NET_WM_STATE_MAXIMIZED_HORZ", "_NET_SUPPORTED", "_NET_SUPPORTING_WM_CHECK", "_NET_ACTIVE_WINDOW", "_NET_WORKAREA", "_NET_NUMBER_OF_DESKTOPS", "_NET_CURRENT_DESKTOP", "_NET_DESKTOP_GEOMETRY", "_NET_WM_MOVERESIZE", "_NET_FRAME_EXTENTS", "_NET_WM_WINDOW_TYPE", "_NET_WM_WINDOW_TYPE_DIALOG", "CLIPBOARD", "TARGETS", "text/plain;charset=utf-8", "WAVY_CLIP", "INCR", "_NET_CLOSE_WINDOW"};
static void put(Window w, int a, Atom type, const long *v, int n) { XChangeProperty(dpy, w, A[a], type, 32, PropModeReplace, (const unsigned char *)v, n); }

// ---- windows: full-size ones fill the view, dialogs are centred on it
typedef struct { Window w; bool dialog, full; } Win;
static Win wins[64]; static int nwins;
static Win *find(Window w) { for (int i = 0; i < nwins; i++) if (wins[i].w == w) return &wins[i]; return NULL; }
static bool speaks(Window w, int a) { Atom *p; int n; bool r = false; if (XGetWMProtocols(dpy, w, &p, &n)) { for (int i = 0; i < n; i++) r |= p[i] == A[a]; XFree(p); } return r; }
static void tell(Window w, int a) { XEvent e = {.xclient = {.type = ClientMessage, .window = w, .message_type = A[PROTOCOLS], .format = 32}}; e.xclient.data.l[0] = (long)A[a]; e.xclient.data.l[1] = CurrentTime; XSendEvent(dpy, w, False, NoEventMask, &e); }
static void title(Window w) { Atom t; int f; unsigned long n, left; unsigned char *p = NULL; if (XGetWindowProperty(dpy, w, A[NAME], 0, 256, False, A[UTF8], &t, &f, &n, &left, &p) || !p) return; for (unsigned long i = 0; i < n; i++) if (p[i] < 32) p[i] = ' '; printf("title %.*s\n", (int)n, p); XFree(p); }
static void states(Win *q) { long v[3]; int n = 0; if (!q->dialog) { v[n++] = (long)A[MAXV]; v[n++] = (long)A[MAXH]; } if (q->full) v[n++] = (long)A[FULL]; put(q->w, STATE, XA_ATOM, v, n); }
static void place(Win *q, int w, int h) { if (!q->dialog) XMoveResizeWindow(dpy, q->w, 0, 0, W, H); else { if (w > W - 8) w = W - 8; if (h > H - 8) h = H - 8; XMoveResizeWindow(dpy, q->w, (W - w) / 2, (H - h) / 2, w < 1 ? 1 : w, h < 1 ? 1 : h); } }
static void focus(void) { if (!nwins) return; Win *q = &wins[nwins - 1]; XRaiseWindow(dpy, q->w); XSetInputFocus(dpy, q->w, RevertToPointerRoot, CurrentTime); if (speaks(q->w, TAKE_FOCUS)) tell(q->w, TAKE_FOCUS); long v = (long)q->w; put(root, ACTIVE, XA_WINDOW, &v, 1); for (int i = nwins - 1; i >= 0; i--) if (!wins[i].dialog) { title(wins[i].w); break; } }
static void manage(Window w) {
  if (find(w)) { XMapWindow(dpy, w); return; } if (nwins == 64) return; XWindowAttributes a; if (!XGetWindowAttributes(dpy, w, &a) || a.override_redirect) return; Win q = {.w = w}; Window parent; q.dialog = XGetTransientForHint(dpy, w, &parent);
  Atom t; int f; unsigned long n, left; unsigned char *p = NULL; if (!XGetWindowProperty(dpy, w, A[TYPE], 0, 8, False, XA_ATOM, &t, &f, &n, &left, &p) && p) { for (unsigned long i = 0; i < n; i++) q.dialog |= ((Atom *)p)[i] == A[DIALOG]; XFree(p); }
  wins[nwins++] = q; XSelectInput(dpy, w, PropertyChangeMask); XSetWindowBorderWidth(dpy, w, 0); long zero[4] = {0}, st[2] = {NormalState, 0}; put(w, EXTENTS, XA_CARDINAL, zero, 4); put(w, WMSTATE, A[WMSTATE], st, 2); states(&wins[nwins - 1]); place(&wins[nwins - 1], a.width, a.height); XMapWindow(dpy, w); focus();
}
static void forget(Window w) { Win *q = find(w); if (!q) return; memmove(q, q + 1, (size_t)(wins + nwins - q - 1) * sizeof *q); nwins--; focus(); }
static void area(void) { long v[4] = {0, 0, W, H}; put(root, WORKAREA, XA_CARDINAL, v, 4); put(root, GEOMETRY, XA_CARDINAL, v + 2, 2); }

// ---- keyboard: letters of the US layout keep their usual key codes, Thai letters get codes that no key uses
static const struct { const char *name; int code; KeySym sym; } keys[] = {{"esc", 1, XK_Escape}, {"backspace", 14, XK_BackSpace}, {"tab", 15, XK_Tab}, {"enter", 28, XK_Return}, {"ctrl", 29, XK_Control_L}, {"shift", 42, XK_Shift_L}, {"alt", 56, XK_Alt_L}, {"space", 57, XK_space}, {"f1", 59, XK_F1}, {"f2", 60, XK_F2}, {"f3", 61, XK_F3}, {"f4", 62, XK_F4}, {"f5", 63, XK_F5}, {"f6", 64, XK_F6}, {"f7", 65, XK_F7}, {"f8", 66, XK_F8}, {"f9", 67, XK_F9}, {"f10", 68, XK_F10}, {"f11", 87, XK_F11}, {"f12", 88, XK_F12}, {"home", 102, XK_Home}, {"up", 103, XK_Up}, {"pageup", 104, XK_Page_Up}, {"left", 105, XK_Left}, {"right", 106, XK_Right}, {"end", 107, XK_End}, {"down", 108, XK_Down}, {"pagedown", 109, XK_Page_Down}, {"insert", 110, XK_Insert}, {"delete", 111, XK_Delete}};
static const char *rows[] = {"1234567890-=", "qwertyuiop[]", "asdfghjkl;'`", "\\zxcvbnm,./"}, *upper[] = {"!@#$%^&*()_+", "QWERTYUIOP{}", "ASDFGHJKL:\"~", "|ZXCVBNM<>?"}; static const int first[] = {2, 16, 30, 43};
#define THAI 150
static struct { char name[16]; int code; } held[32]; static int nheld; static bool shift, chord;
static void keymap(void) {
  KeySym s[2]; for (size_t i = 0; i < sizeof keys / sizeof *keys; i++) { s[0] = s[1] = keys[i].sym; if (keys[i].code == 15) s[1] = XK_ISO_Left_Tab; XChangeKeyboardMapping(dpy, keys[i].code + 8, 2, s, 1); }
  for (int r = 0; r < 4; r++) for (int i = 0; rows[r][i]; i++) { s[0] = (KeySym)rows[r][i]; s[1] = (KeySym)upper[r][i]; XChangeKeyboardMapping(dpy, first[r] + i + 8, 2, s, 1); }
  for (int c = 1; c < 0x5c; c++) { s[0] = s[1] = 0x1000e00 + (KeySym)c; XChangeKeyboardMapping(dpy, THAI + c, 2, s, 1); }
  XAutoRepeatOff(dpy); XSync(dpy, False);
}
static int named(const char *n) { for (size_t i = 0; i < sizeof keys / sizeof *keys; i++) if (!strcmp(keys[i].name, n)) return keys[i].code + 8; return 0; }
static int ascii(int c, bool *up) { for (int r = 0; r < 4; r++) { const char *p = strchr(rows[r], c), *q = strchr(upper[r], c); if (c && (p || q)) { *up = !p; return first[r] + (int)(p ? p - rows[r] : q - upper[r]) + 8; } } return 0; }
static void fake(int code, bool down) { XTestFakeKeyEvent(dpy, (unsigned)code, down, CurrentTime); }
static void key(int how, const char *name, int cp) { // how: 0 up, 1 down, 2 repeated
  int at = 0; while (at < nheld && strcmp(held[at].name, name)) at++;
  if (how == 0) { if (at < nheld) { fake(held[at].code, false); held[at] = held[--nheld]; } if (!strcmp(name, "shift")) shift = false; else if (!strcmp(name, "ctrl") || !strcmp(name, "alt")) chord = false; return; }
  bool up = shift; int code = named(name); if (!strcmp(name, "shift")) shift = true; else if (!strcmp(name, "ctrl") || !strcmp(name, "alt")) chord = true;
  if (!code) { if (!chord && cp >= 0xe01 && cp < 0xe5c) code = THAI + cp - 0xe00; else if (!chord && cp > 32 && cp < 127) code = ascii(cp, &up); else if (chord && name[0] && !name[1]) { bool ignore; code = ascii(name[0], &ignore); } }
  if (!code || (at == nheld && nheld == 32)) return; if (at < nheld) fake(held[at].code, false); else { snprintf(held[nheld].name, sizeof held[0].name, "%s", name); nheld++; } held[at].code = code;
  if (up != shift && code < THAI) { fake(50, up); fake(code, true); fake(50, shift); } else fake(code, true);
}
static void release(void) { while (nheld) fake(held[--nheld].code, false); shift = chord = false; }

// ---- clipboard shared with the desktop
static char *clip; static size_t nclip; static char *incoming; static size_t nincoming; static bool pieces;
static void deliver(void) { printf("clip %zu\n", nincoming); fwrite(incoming, 1, nincoming, stdout); putchar('\n'); free(incoming); incoming = NULL; nincoming = 0; }
static bool take(void) { Atom t; int f; unsigned long n, left; unsigned char *p = NULL; if (XGetWindowProperty(dpy, me, A[PROP], 0, 1 << 20, True, AnyPropertyType, &t, &f, &n, &left, &p) || !p) return false; bool more = false; if (t == A[INCR]) { pieces = more = true; } else if (f == 8 && nincoming + n < 4u << 20) { char *q = realloc(incoming, nincoming + n + 1); if (q) { memcpy(q + nincoming, p, n); incoming = q; nincoming += n; more = pieces && n; } } XFree(p); return more; }
static void serve(XSelectionRequestEvent *r) {
  XEvent e = {.xselection = {.type = SelectionNotify, .requestor = r->requestor, .selection = r->selection, .target = r->target, .time = r->time, .property = r->property ? r->property : r->target}};
  if (r->target == A[TARGETS]) { long v[4] = {(long)A[TARGETS], (long)A[UTF8], (long)A[PLAIN], (long)XA_STRING}; XChangeProperty(dpy, r->requestor, e.xselection.property, XA_ATOM, 32, PropModeReplace, (unsigned char *)v, 4); }
  else if (clip && (r->target == A[UTF8] || r->target == A[PLAIN] || r->target == XA_STRING)) XChangeProperty(dpy, r->requestor, e.xselection.property, r->target, 8, PropModeReplace, (unsigned char *)clip, (int)nclip);
  else e.xselection.property = None;
  XSendEvent(dpy, r->requestor, False, NoEventMask, &e);
}

// ---- starting programs
static void run(char *const extra) { // the program itself, or once more with an address to open
  pid_t p = fork(); if (p) { if (!extra) child = p; return; } prctl(PR_SET_PDEATHSIG, SIGKILL); int n = open("/dev/null", O_RDWR); dup2(n, 0); dup2(n, 1); dup2(n, 2); char *a[64]; int c = 0; for (; prog[c] && c < 60; c++) a[c] = prog[c]; if (extra) { a[c++] = "--new-tab"; a[c++] = extra; } a[c] = NULL; execvp(a[0], a); _exit(127);
}
static void begin(int mw, int mh) {
  sweep(); snprintf(dir, sizeof dir, "/tmp/wavy-x-%d-XXXXXX", (int)getpid()); if (!mkdtemp(dir)) { perror(dir); exit(1); } snprintf(auth, sizeof auth, "%s/auth", dir); uint8_t c[16], rec[4 + 2 + 2 + 18 + 2 + 16] = {255, 255, 0, 0, 0, 0, 0, 18}; if (getrandom(c, 16, 0) != 16) exit(1);
  memcpy(rec + 8, "MIT-MAGIC-COOKIE-1", 18); rec[27] = 16; memcpy(rec + 28, c, 16); int f = open(auth, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600); if (f < 0 || write(f, rec, 44) != 44) quit(1); close(f);
  theme(true); int p[2]; if (pipe(p)) quit(1); server = fork(); if (!server) { prctl(PR_SET_PDEATHSIG, SIGKILL); close(p[0]); int n = open("/dev/null", O_RDWR); dup2(n, 0); dup2(n, 1); dup2(n, 2); char num[12], size[40]; snprintf(num, sizeof num, "%d", p[1]); snprintf(size, sizeof size, "%dx%dx24", mw, mh);
    execlp("Xvfb", "Xvfb", "-displayfd", num, "-screen", "0", size, "-fbdir", dir, "-auth", auth, "-nolisten", "tcp", "-nolisten", "local", "-noreset", "-s", "0", "-dpi", "96", "-extension", "GLX", (char *)NULL); _exit(127); }
  close(p[1]); char num[16] = {0}; size_t n = 0; while (n < sizeof num - 1 && !strchr(num, '\n')) { ssize_t r = read(p[0], num + n, 1); if (r <= 0) { puts("error Xvfb did not start"); quit(1); } n += (size_t)r; } close(p[0]); num[strcspn(num, "\n")] = 0;
  char d[24]; snprintf(d, sizeof d, ":%s", num); setenv("DISPLAY", d, 1); setenv("XAUTHORITY", auth, 1); unsetenv("WAYLAND_DISPLAY"); setenv("GDK_BACKEND", "x11", 1); setenv("NO_AT_BRIDGE", "1", 1); setenv("LIBGL_ALWAYS_SOFTWARE", "1", 1);
  snprintf(screen_file, sizeof screen_file, "%s/Xvfb_screen0", dir); if (!(dpy = XOpenDisplay(NULL))) { puts("error no display"); quit(1); } fcntl(ConnectionNumber(dpy), F_SETFD, FD_CLOEXEC);
}
static void command(char *l, size_t n) { // one line from the desktop
  int a, b, c; char s[16]; static double wheel;
  if (sscanf(l, "m %d %d", &a, &b) == 2) XTestFakeMotionEvent(dpy, 0, a, b, CurrentTime);
  else if (sscanf(l, "b %d %d", &a, &b) == 2 && a >= 0 && a < 3) XTestFakeButtonEvent(dpy, (unsigned[]){1, 3, 2}[a], b, CurrentTime);
  else if (l[0] == 'w' && l[1] == ' ') { wheel += atof(l + 2); for (int i = 0; i < 20 && (wheel >= 1 || wheel <= -1); i++) { unsigned k = wheel > 0 ? 5 : 4; XTestFakeButtonEvent(dpy, k, True, CurrentTime); XTestFakeButtonEvent(dpy, k, False, CurrentTime); wheel += wheel > 0 ? -1 : 1; } }
  else if (sscanf(l, "k %d %15s %d %d", &a, s, &c, &b) == 4) { static const char *m[] = {"shift", "ctrl", "alt"}; for (int i = 0; a && i < 3; i++) if (strcmp(s, m[i])) { int at = 0; while (at < nheld && strcmp(held[at].name, m[i])) at++; if ((at < nheld) != !!(b & 1 << i)) key(b & 1 << i ? 1 : 0, m[i], 0); } key(a, s, c); } // modifiers first follow the desktop
  else if (sscanf(l, "s %d %d", &a, &b) == 2 && a >= 50 && b >= 50 && a <= DisplayWidth(dpy, 0) && b <= DisplayHeight(dpy, 0)) { W = a; H = b; area(); for (int i = 0; i < nwins; i++) if (!wins[i].dialog) place(&wins[i], 0, 0); }
  else if (!strcmp(l, "leave")) release();
  else if (!strcmp(l, "focus")) focus();
  else if ((!strncmp(l, "open http", 9) || !strncmp(l, "open file", 9))) run(l + 5);
  else if (!strcmp(l, "all")) printf("d 0 0 %d %d\n", W, H);
}
static void shape(void) { XFixesCursorImage *c = XFixesGetCursorImage(dpy); if (!c) return; int w = c->width; XFree(c); printf("cur %s\n", w > 0 && w <= NSHAPE && shapes[w - 1].id == w ? shapes[w - 1].name : "default"); }
static double closing;
static void event(XEvent *e) {
  if (e->type == damage_ev + XDamageNotify) return;
  if (e->type == fixes_ev + XFixesSelectionNotify) { XFixesSelectionNotifyEvent *q = (void *)e; if (q->owner != me && q->owner != None) { free(incoming); incoming = NULL; nincoming = 0; pieces = false; XConvertSelection(dpy, A[CLIPBOARD], A[UTF8], A[PROP], me, CurrentTime); } return; }
  if (e->type == fixes_ev + XFixesCursorNotify) { shape(); return; }
  Win *q; switch (e->type) {
    case MapRequest: manage(e->xmaprequest.window); break;
    case UnmapNotify: if (e->xunmap.event == root) forget(e->xunmap.window); break;
    case DestroyNotify: forget(e->xdestroywindow.window); break;
    case ConfigureRequest: { XConfigureRequestEvent *r = &e->xconfigurerequest; if ((q = find(r->window))) { XWindowAttributes a; if (XGetWindowAttributes(dpy, r->window, &a)) place(q, r->value_mask & CWWidth ? r->width : a.width, r->value_mask & CWHeight ? r->height : a.height);
        XEvent s = {.xconfigure = {.type = ConfigureNotify, .event = r->window, .window = r->window}}; if (XGetWindowAttributes(dpy, r->window, &a)) { s.xconfigure.x = a.x; s.xconfigure.y = a.y; s.xconfigure.width = a.width; s.xconfigure.height = a.height; XSendEvent(dpy, r->window, False, StructureNotifyMask, &s); } }
      else { XWindowChanges c = {r->x, r->y, r->width, r->height, 0, r->above, r->detail}; XConfigureWindow(dpy, r->window, (unsigned)r->value_mask, &c); } break; }
    case ClientMessage: { XClientMessageEvent *m = &e->xclient; if (!(q = find(m->window))) break;
      if (m->message_type == A[STATE]) for (int i = 1; i < 3; i++) { Atom a = (Atom)m->data.l[i]; if (a == A[FULL]) { q->full = m->data.l[0] == 1 || (m->data.l[0] == 2 && !q->full); states(q); printf("full %d\n", q->full); } else if (a == A[MAXV]) puts("zoom"); }
      else if (m->message_type == A[MOVERESIZE] && m->data.l[2] == 8) { XTestFakeButtonEvent(dpy, 1, False, CurrentTime); puts("move"); }
      else if (m->message_type == A[ACTIVE]) { Win t = *q; memmove(q, q + 1, (size_t)(wins + nwins - q - 1) * sizeof *q); wins[nwins - 1] = t; focus(); } break; }
    case PropertyNotify: if (e->xproperty.window == me) { if (pieces && e->xproperty.atom == A[PROP] && e->xproperty.state == PropertyNewValue && !take()) { pieces = false; deliver(); } } else if (e->xproperty.atom == A[NAME] && (q = find(e->xproperty.window)) && !q->dialog) title(q->w); break;
    case SelectionNotify: if (e->xselection.property && !take() && !pieces) deliver(); break;
    case SelectionRequest: serve(&e->xselectionrequest); break;
  }
}
static void repaint(void) { XDamageSubtract(dpy, damage, None, region); int n; XRectangle all, *r = XFixesFetchRegionAndBounds(dpy, region, &n, &all); if (n > 8) printf("d %d %d %d %d\n", all.x, all.y, all.width, all.height); else for (int i = 0; i < n; i++) printf("d %d %d %d %d\n", r[i].x, r[i].y, r[i].width, r[i].height); if (r) XFree(r); }

int main(int argc, char **argv) {
  if (argc < 6) { fprintf(stderr, "usage: %s WIDTH HEIGHT MAX_WIDTH MAX_HEIGHT PROGRAM [ARG...]\n", argv[0]); return 2; } W = atoi(argv[1]); H = atoi(argv[2]); int mw = atoi(argv[3]), mh = atoi(argv[4]); if (W < 50 || H < 50 || mw < W || mh < H || mw > 8192 || mh > 8192) return 2;
  prog = argv + 5; signal(SIGPIPE, SIG_IGN); umask(077); begin(mw, mh); XSetErrorHandler(on_error); XSetIOErrorHandler(on_lost); root = DefaultRootWindow(dpy); me = XCreateSimpleWindow(dpy, root, -9, -9, 1, 1, 0, 0, 0); XSelectInput(dpy, me, PropertyChangeMask); XInternAtoms(dpy, names, NATOM, False, A);
  int x; if (!XDamageQueryExtension(dpy, &damage_ev, &x) || !XFixesQueryExtension(dpy, &fixes_ev, &x) || !XTestQueryExtension(dpy, &x, &x, &x, &x)) { puts("error missing extension"); quit(1); } int ma = 6, mi = 0; XFixesQueryVersion(dpy, &ma, &mi); XDamageQueryVersion(dpy, &ma, &mi);
  XSelectInput(dpy, root, SubstructureRedirectMask | SubstructureNotifyMask); long v[NATOM], one = (long)me, zero = 0, desks = 1; for (int i = 0; i < NATOM; i++) v[i] = (long)A[i]; put(root, SUPPORTED, XA_ATOM, v, NATOM); put(root, CHECK, XA_WINDOW, &one, 1); put(me, CHECK, XA_WINDOW, &one, 1); XChangeProperty(dpy, me, A[NAME], A[UTF8], 8, PropModeReplace, (unsigned char *)"Wavy", 4); put(root, DESKTOPS, XA_CARDINAL, &desks, 1); put(root, DESKTOP, XA_CARDINAL, &zero, 1); area();
  keymap(); XFixesSelectSelectionInput(dpy, root, A[CLIPBOARD], XFixesSetSelectionOwnerNotifyMask); XFixesSelectCursorInput(dpy, root, XFixesDisplayCursorNotifyMask); XFixesHideCursor(dpy, root); damage = XDamageCreate(dpy, root, XDamageReportNonEmpty); region = XFixesCreateRegion(dpy, NULL, 0); XSync(dpy, False);
  printf("ready %s\n", screen_file); fflush(stdout); run(NULL);
  static char in[1 << 17]; size_t len = 0; double painted = 0; bool dirty = false, open = true;
  for (;;) {
    while (XPending(dpy)) { XEvent e; XNextEvent(dpy, &e); if (e.type == damage_ev + XDamageNotify) dirty = true; else event(&e); }
    double t = now(); if (dirty && t - painted >= 0.015) { repaint(); dirty = false; painted = t; } fflush(stdout); XFlush(dpy);
    int st; pid_t p; while ((p = waitpid(-1, &st, WNOHANG)) > 0) { if (p == child) quit(0); if (p == server) { server = 0; quit(1); } } if (closing && now() > closing) quit(0); if (XPending(dpy)) continue;
    struct pollfd f[2] = {{ConnectionNumber(dpy), POLLIN, 0}, {open ? 0 : -1, POLLIN, 0}}; poll(f, 2, dirty ? (int)((painted + 0.015 - now()) * 1000) + 1 : 250);
    if (f[1].revents) { ssize_t n = read(0, in + len, sizeof in - len - 1); if (n <= 0) { open = false; if (!closing) { closing = now() + 6; for (int i = 0; i < nwins; i++) tell(wins[i].w, DELETE); } continue; } len += (size_t)n; size_t at = 0;
      for (;;) { char *nl = memchr(in + at, '\n', len - at); if (!nl) break; *nl = 0; char *l = in + at; size_t size; if (sscanf(l, "p %zu", &size) == 1 && size < sizeof in - 64) { size_t body = (size_t)(nl - in) + 1; if (len - body < size) { *nl = '\n'; break; } char *c = malloc(size + 1); if (c) { memcpy(c, in + body, size); free(clip); clip = c; nclip = size; XSetSelectionOwner(dpy, A[CLIPBOARD], me, CurrentTime); } at = body + size; continue; } command(l, strlen(l)); at = (size_t)(nl - in) + 1; }
      memmove(in, in + at, len -= at); if (len > sizeof in - 2) len = 0; }
  }
}
