// Screen and input: DRM/KMS + evdev on the machine, or a scripted headless mode for tests.
#include "../gfx/gfx.h"
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/input.h>
#include <linux/kd.h>
#include <linux/netlink.h>
#include <math.h>
#include <poll.h>
#include <signal.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <unistd.h>
#include <drm/drm.h>
#include <drm/drm_mode.h>

#define FN(name) static Value name(int argc, Value *args)
int sys_pollfds(struct pollfd *p, int max); // proc.c: running programs we listen to
void sys_reap(void);
void sys_collect(const struct pollfd *f, int n);
static Surface *back; static Value backv = V_NULL;
static int W, H; static bool headless, opened;
static double mx, my; static volatile sig_atomic_t quit;

// ---------------------------------------------------------------- DRM
static int drm = -1, tty = -1, uev = -1; static uint32_t conn, crtc, fbid, dumbh, pitch; static uint64_t mapsize; static uint8_t *scan; static bool dirtyok = true;
static struct drm_mode_modeinfo modes[64]; static int nmodes, curmode; static bool hwcursor; static uint32_t curh; static uint32_t *curpx; static int cpitch;
static int xio(unsigned long r, void *a) { int e; do e = ioctl(drm, r, a); while (e < 0 && (errno == EINTR || errno == EAGAIN)); return e; }
static bool probe(void) { // connected output and its modes
  uint32_t cs[32], crs[32]; struct drm_mode_card_res r = {0}; if (xio(DRM_IOCTL_MODE_GETRESOURCES, &r) || !r.count_connectors) return false;
  r.count_fbs = r.count_encoders = 0; r.count_connectors = r.count_connectors > 32 ? 32 : r.count_connectors; r.count_crtcs = r.count_crtcs > 32 ? 32 : r.count_crtcs; r.connector_id_ptr = (uintptr_t)cs; r.crtc_id_ptr = (uintptr_t)crs;
  if (xio(DRM_IOCTL_MODE_GETRESOURCES, &r) || !r.count_crtcs) return false;
  for (uint32_t i = 0; i < r.count_connectors && i < 32; i++) {
    struct drm_mode_get_connector c = {.connector_id = cs[i]}; if (xio(DRM_IOCTL_MODE_GETCONNECTOR, &c) || c.connection != 1 || !c.count_modes) continue;
    struct drm_mode_modeinfo *m = calloc(c.count_modes, sizeof *m); if (!m) abort(); uint32_t want = c.count_modes; uint32_t enc[16]; if (c.count_encoders > 16) c.count_encoders = 16; c.count_props = 0; c.modes_ptr = (uintptr_t)m; c.encoders_ptr = (uintptr_t)enc;
    if (xio(DRM_IOCTL_MODE_GETCONNECTOR, &c)) { free(m); continue; }
    if (c.count_modes < want) want = c.count_modes;
    conn = cs[i]; nmodes = 0; for (uint32_t k = 0; k < want && nmodes < 64; k++) if (m[k].hdisplay >= 800 && m[k].vdisplay >= 600) modes[nmodes++] = m[k];
    free(m); struct drm_mode_get_encoder e = {.encoder_id = c.encoder_id ? c.encoder_id : enc[0]}; crtc = crs[0];
    if (!xio(DRM_IOCTL_MODE_GETENCODER, &e)) { if (e.crtc_id) crtc = e.crtc_id; else for (uint32_t k = 0; k < r.count_crtcs; k++) if (e.possible_crtcs & 1u << k) { crtc = crs[k]; break; } }
    if (nmodes) return true;
  }
  return false;
}
static int preferred(void) { // the size VirtualBox suggests, unless it is just the small default
  int best = -1; for (int i = 0; i < nmodes; i++) if (modes[i].type & DRM_MODE_TYPE_PREFERRED && modes[i].hdisplay > 1024) return i;
  const int want[][2] = {{1440, 900}, {1600, 900}, {1280, 800}, {1280, 720}, {1366, 768}, {1920, 1080}};
  for (size_t k = 0; k < sizeof want / sizeof *want; k++) for (int i = 0; i < nmodes; i++) if (modes[i].hdisplay == want[k][0] && modes[i].vdisplay == want[k][1]) return i;
  for (int i = 0; i < nmodes; i++) if (best < 0 || modes[i].hdisplay > modes[best].hdisplay) best = i;
  return best;
}
static double again; static int agains; // when to move the picture once more, see setagain
static bool setmode(int i) {
  struct drm_mode_modeinfo m = modes[i]; struct drm_mode_create_dumb d = {.width = m.hdisplay, .height = m.vdisplay, .bpp = 32};
  if (xio(DRM_IOCTL_MODE_CREATE_DUMB, &d)) return false;
  struct drm_mode_fb_cmd f = {.width = m.hdisplay, .height = m.vdisplay, .pitch = d.pitch, .bpp = 32, .depth = 24, .handle = d.handle}; struct drm_mode_map_dumb mp = {.handle = d.handle}; struct drm_mode_destroy_dumb dd = {.handle = d.handle};
  if (xio(DRM_IOCTL_MODE_ADDFB, &f)) { xio(DRM_IOCTL_MODE_DESTROY_DUMB, &dd); return false; }
  uint8_t *p = xio(DRM_IOCTL_MODE_MAP_DUMB, &mp) ? MAP_FAILED : mmap(NULL, d.size, PROT_READ | PROT_WRITE, MAP_SHARED, drm, mp.offset);
  struct drm_mode_crtc c = {.crtc_id = crtc, .fb_id = f.fb_id, .set_connectors_ptr = (uintptr_t)&conn, .count_connectors = 1, .mode = m, .mode_valid = 1};
  if (p != MAP_FAILED) { if (scan && back && m.hdisplay == W && m.vdisplay == H) for (int y = 0; y < H; y++) memcpy(p + (size_t)y * d.pitch, back->px + (size_t)y * W, (size_t)W * 4); else memset(p, 0, d.size); }
  if (p == MAP_FAILED || xio(DRM_IOCTL_MODE_SETCRTC, &c)) { if (p != MAP_FAILED) munmap(p, d.size); xio(DRM_IOCTL_MODE_RMFB, &f.fb_id); xio(DRM_IOCTL_MODE_DESTROY_DUMB, &dd); return false; }
  if (scan) { munmap(scan, mapsize); xio(DRM_IOCTL_MODE_RMFB, &fbid); dd.handle = dumbh; xio(DRM_IOCTL_MODE_DESTROY_DUMB, &dd); }
  scan = p; mapsize = d.size; fbid = f.fb_id; dumbh = d.handle; pitch = d.pitch; W = m.hdisplay; H = m.vdisplay; curmode = i; dirtyok = true; again = wv_now() + .4; agains = 2; return true;
}
static void setupcursor(void) {
  struct drm_mode_create_dumb d = {.width = 64, .height = 64, .bpp = 32}; if (xio(DRM_IOCTL_MODE_CREATE_DUMB, &d)) return;
  struct drm_mode_map_dumb mp = {.handle = d.handle}; if (xio(DRM_IOCTL_MODE_MAP_DUMB, &mp)) return;
  void *p = mmap(NULL, d.size, PROT_READ | PROT_WRITE, MAP_SHARED, drm, mp.offset); if (p == MAP_FAILED) return;
  curpx = p; cpitch = d.pitch; curh = d.handle; hwcursor = true;
}
static bool told; // the screen driver cannot learn the size of the VirtualBox window itself; the desktop is told by wavy-hostclip
static bool opendrm(void) {
  for (int i = 0; i < 4; i++) { char p[32]; snprintf(p, sizeof p, "/dev/dri/card%d", i); drm = open(p, O_RDWR | O_CLOEXEC); if (drm < 0) continue; if (probe()) { char n[16] = {0}; struct drm_version v = {.name = n, .name_len = sizeof n - 1}; told = !xio(DRM_IOCTL_VERSION, &v) && (!strcmp(n, "vboxvideo") || !strcmp(n, "vmwgfx")); return true; } close(drm); drm = -1; }
  return false;
}

// ---------------------------------------------------------------- cursor
static struct { Surface *s; int hx, hy; } cursors[5]; static int cur; static int lastx = -1, lasty; // software cursor position
static void drawcursors(void) {
  static const char *arrow = "M4 2 L4 21 L8.6 16.8 L11.6 23.6 L14.8 22.2 L11.8 15.6 L18 15.2 Z", *hand = "M9 3 C10.6 3 11.4 4 11.4 5.4 L11.4 11 C12 10 14.4 10 14.8 11.6 C15.6 10.8 17.6 11.2 17.8 12.6 C18.8 12.2 20.4 12.8 20.4 14.4 L20.4 18 C20.4 22 18 24.6 14.4 24.6 C10.8 24.6 9.6 23 8 20.4 L4.4 14.8 C3.4 13 5.4 11.8 6.6 13 L7 13.6 L7 5.4 C7 4 7.6 3 9 3 Z", *beam = "M8 3 L11 4.4 L14 3 L14 4.6 L11.9 5.6 L11.9 20.4 L14 21.4 L14 23 L11 21.6 L8 23 L8 21.4 L10.1 20.4 L10.1 5.6 L8 4.6 Z", *diag = "M4 4 L11 4 L8.6 6.4 L17.6 15.4 L20 13 L20 20 L13 20 L15.4 17.6 L6.4 8.6 L4 11 Z", *horiz = "M2 12 L7 7 L7 10.6 L17 10.6 L17 7 L22 12 L17 17 L17 13.4 L7 13.4 L7 17 Z";
  const char *d[5] = {arrow, hand, beam, diag, horiz}; const int hot[5][2] = {{4, 2}, {9, 3}, {11, 13}, {12, 12}, {12, 12}};
  for (int i = 0; i < 5; i++) { Surface *s = surface_new(64, 64); fill_path(s, d[i], 0, 1, 1, 3.6, 0x30000000, 0x30000000, false); fill_path(s, d[i], 0, 0, 1, 2.6, i ? 0xffffffff : 0xffffffff, 0xffffffff, false); fill_path(s, d[i], 0, 0, 1, 0, 0xff111111, 0xff111111, false); cursors[i].s = s; cursors[i].hx = hot[i][0]; cursors[i].hy = hot[i][1]; }
}
static void dirty(int x0, int y0, int x1, int y1) { if (!dirtyok) return; struct drm_clip_rect r = {x0, y0, x1, y1}; struct drm_mode_fb_dirty_cmd d = {.fb_id = fbid, .num_clips = 1, .clips_ptr = (uintptr_t)&r}; if (xio(DRM_IOCTL_MODE_DIRTYFB, &d) && errno != EINTR) dirtyok = false; }
static void copyout(int x0, int y0, int x1, int y1) { // back buffer -> screen
  if (x0 < 0) x0 = 0;
  if (y0 < 0) y0 = 0;
  if (x1 > W) x1 = W;
  if (y1 > H) y1 = H;
  if (x0 >= x1 || y0 >= y1 || !scan) return;
  for (int y = y0; y < y1; y++) memcpy(scan + (size_t)y * pitch + x0 * 4, back->px + (size_t)y * W + x0, (x1 - x0) * 4);
}
static void softcursor(bool force) {
  if (hwcursor || headless || !scan) return;
  int x = (int)mx - cursors[cur].hx, y = (int)my - cursors[cur].hy; if (!force && x == lastx && y == lasty) return;
  if (lastx > -100) { copyout(lastx, lasty, lastx + 28, lasty + 28); dirty(lastx < 0 ? 0 : lastx, lasty < 0 ? 0 : lasty, lastx + 28 > W ? W : lastx + 28, lasty + 28 > H ? H : lasty + 28); }
  for (int j = 0; j < 28; j++) for (int i = 0; i < 28; i++) { int px = x + i, py = y + j; if (px < 0 || py < 0 || px >= W || py >= H) continue; uint32_t s = cursors[cur].s->px[j * 64 + i]; if (s >> 24) ((uint32_t *)(scan + (size_t)py * pitch))[px] = over(back->px[(size_t)py * W + px], s); }
  lastx = x; lasty = y; dirty(x < 0 ? 0 : x, y < 0 ? 0 : y, x + 28 > W ? W : x + 28, y + 28 > H ? H : y + 28);
}
static void showcursor(void) {
  if (!hwcursor) { softcursor(true); return; }
  for (int j = 0; j < 64; j++) memcpy((uint8_t *)curpx + j * cpitch, cursors[cur].s->px + j * 64, 256);
  struct drm_mode_cursor2 c = {.flags = DRM_MODE_CURSOR_BO, .crtc_id = crtc, .width = 64, .height = 64, .handle = curh, .hot_x = cursors[cur].hx, .hot_y = cursors[cur].hy};
  if (xio(DRM_IOCTL_MODE_CURSOR2, &c)) { hwcursor = false; softcursor(true); }
}
static void movecursor(void) {
  if (headless) return;
  if (!hwcursor) { softcursor(false); return; }
  struct drm_mode_cursor2 c = {.flags = DRM_MODE_CURSOR_MOVE, .crtc_id = crtc, .x = (int)mx - cursors[cur].hx, .y = (int)my - cursors[cur].hy}; xio(DRM_IOCTL_MODE_CURSOR2, &c);
}

// ---------------------------------------------------------------- input
#define MAXDEV 24
static struct { int fd; char name[24]; int xmin, xmax, ymin, ymax; bool abs; } dev[MAXDEV]; static int ndev; static double lastscan;
static bool shiftk, ctrlk, altk, cmdk, caps, numlock = true, thai; static ObjList *queue; static bool moved; static double wheel, wheelx;
#define BIT(a, n) (a[(n) / 8] >> ((n) % 8) & 1)
// the lights on the keyboard; a virtual machine passes them on to the keyboard of the host
static void lights(int fd) {
  uint8_t b[LED_MAX / 8 + 1] = {0}; if (ioctl(fd, EVIOCGBIT(EV_LED, sizeof b), b) <= 0 || !BIT(b, LED_CAPSL)) return;
  struct input_event e[3] = {{.type = EV_LED, .code = LED_NUML, .value = numlock}, {.type = EV_LED, .code = LED_CAPSL, .value = caps}, {.type = EV_SYN, .code = SYN_REPORT}}; if (write(fd, e, sizeof e) < 0) return;
}
static void alllights(void) { for (int i = 0; i < ndev; i++) lights(dev[i].fd); }
static void scandev(void) {
  DIR *d = opendir("/dev/input"); if (!d) return;
  struct dirent *e;
  while ((e = readdir(d))) {
    if (strncmp(e->d_name, "event", 5) || ndev == MAXDEV) continue;
    bool have = false; for (int i = 0; i < ndev; i++) if (!strcmp(dev[i].name, e->d_name)) have = true;
    if (have) continue;
    char p[300]; snprintf(p, sizeof p, "/dev/input/%s", e->d_name); int fd = open(p, O_RDWR | O_NONBLOCK | O_CLOEXEC); if (fd < 0) fd = open(p, O_RDONLY | O_NONBLOCK | O_CLOEXEC); if (fd < 0) continue;
    dev[ndev].fd = fd; snprintf(dev[ndev].name, sizeof dev[ndev].name, "%.23s", e->d_name); dev[ndev].abs = false;
    uint8_t ab[8] = {0}; struct input_absinfo ax, ay; if (ioctl(fd, EVIOCGBIT(EV_ABS, sizeof ab), ab) > 0 && BIT(ab, ABS_X) && !ioctl(fd, EVIOCGABS(ABS_X), &ax) && !ioctl(fd, EVIOCGABS(ABS_Y), &ay) && ax.maximum > ax.minimum && ay.maximum > ay.minimum) { dev[ndev].abs = true; dev[ndev].xmin = ax.minimum; dev[ndev].xmax = ax.maximum; dev[ndev].ymin = ay.minimum; dev[ndev].ymax = ay.maximum; }
    lights(fd); ndev++;
  }
  closedir(d);
}
static const char *usl = "\0\0" "1234567890-=\0\0qwertyuiop[]\0\0asdfghjkl;'`\0\\zxcvbnm,./", *usu = "\0\0!@#$%^&*()_+\0\0QWERTYUIOP{}\0\0ASDFGHJKL:\"~\0|ZXCVBNM<>?";
static const char *th[54][2] = { // Kedmanee, by key code
  [2] = {"ๅ", "+"}, {"/", "๑"}, {"-", "๒"}, {"ภ", "๓"}, {"ถ", "๔"}, {"ุ", "ู"}, {"ึ", "฿"}, {"ค", "๕"}, {"ต", "๖"}, {"จ", "๗"}, {"ข", "๘"}, {"ช", "๙"},
  [16] = {"ๆ", "๐"}, {"ไ", "\""}, {"ำ", "ฎ"}, {"พ", "ฑ"}, {"ะ", "ธ"}, {"ั", "ํ"}, {"ี", "๊"}, {"ร", "ณ"}, {"น", "ฯ"}, {"ย", "ญ"}, {"บ", "ฐ"}, {"ล", ","},
  [30] = {"ฟ", "ฤ"}, {"ห", "ฆ"}, {"ก", "ฏ"}, {"ด", "โ"}, {"เ", "ฌ"}, {"้", "็"}, {"่", "๋"}, {"า", "ษ"}, {"ส", "ศ"}, {"ว", "ซ"}, {"ง", "."}, {"_", "%"},
  [43] = {"ฃ", "ฅ"}, {"ผ", "("}, {"ป", ")"}, {"แ", "ฉ"}, {"อ", "ฮ"}, {"ิ", "ฺ"}, {"ื", "์"}, {"ท", "?"}, {"ม", "ฒ"}, {"ใ", "ฬ"}, {"ฝ", "ฦ"}};
static const struct { int code; const char *name; } named[] = {{KEY_ESC, "esc"}, {KEY_BACKSPACE, "backspace"}, {KEY_TAB, "tab"}, {KEY_ENTER, "enter"}, {KEY_KPENTER, "enter"}, {KEY_SPACE, "space"}, {KEY_UP, "up"}, {KEY_DOWN, "down"}, {KEY_LEFT, "left"}, {KEY_RIGHT, "right"}, {KEY_HOME, "home"}, {KEY_END, "end"}, {KEY_PAGEUP, "pageup"}, {KEY_PAGEDOWN, "pagedown"}, {KEY_DELETE, "delete"}, {KEY_INSERT, "insert"},
  {KEY_LEFTSHIFT, "shift"}, {KEY_RIGHTSHIFT, "shift"}, {KEY_LEFTCTRL, "ctrl"}, {KEY_RIGHTCTRL, "ctrl"}, {KEY_LEFTALT, "alt"}, {KEY_RIGHTALT, "alt"}, {KEY_LEFTMETA, "cmd"}, {KEY_RIGHTMETA, "cmd"}, {KEY_CAPSLOCK, "capslock"}, {KEY_NUMLOCK, "numlock"}, {KEY_SYSRQ, "print"}, {KEY_MUTE, "mute"}, {KEY_VOLUMEDOWN, "volumedown"}, {KEY_VOLUMEUP, "volumeup"},
  {KEY_F1, "f1"}, {KEY_F2, "f2"}, {KEY_F3, "f3"}, {KEY_F4, "f4"}, {KEY_F5, "f5"}, {KEY_F6, "f6"}, {KEY_F7, "f7"}, {KEY_F8, "f8"}, {KEY_F9, "f9"}, {KEY_F10, "f10"}, {KEY_F11, "f11"}, {KEY_F12, "f12"}};
// the number pad: what a key types, and what it does while Num Lock is off
static const struct { int code; const char *t, *off; } pad[] = {{KEY_KP0, "0", "insert"}, {KEY_KP1, "1", "end"}, {KEY_KP2, "2", "down"}, {KEY_KP3, "3", "pagedown"}, {KEY_KP4, "4", "left"}, {KEY_KP5, "5", ""}, {KEY_KP6, "6", "right"}, {KEY_KP7, "7", "home"}, {KEY_KP8, "8", "up"}, {KEY_KP9, "9", "pageup"}, {KEY_KPDOT, ".", "delete"}, {KEY_KPPLUS, "+"}, {KEY_KPMINUS, "-"}, {KEY_KPASTERISK, "*"}, {KEY_KPSLASH, "/"}};
static ObjMap *event(const char *type) { ObjMap *m = wv_map(); wv_set(m, "type", wv_cstr(type)); wv_set(m, "x", V_NUM(floor(mx / ui_scale))); wv_set(m, "y", V_NUM(floor(my / ui_scale))); wv_push_item(queue, V_OBJ(m)); return m; }
static void flushmove(void) { if (moved) { moved = false; event("move"); } }
static void mods(ObjMap *m) { wv_set(m, "shift", V_BOOL(shiftk)); wv_set(m, "ctrl", V_BOOL(ctrlk)); wv_set(m, "alt", V_BOOL(altk)); wv_set(m, "cmd", V_BOOL(cmdk)); }
static void keyevent(int code, int val) {
  const char *name = NULL; char k[8] = {0}, txt[8] = {0};
  switch (code) { case KEY_LEFTSHIFT: case KEY_RIGHTSHIFT: shiftk = val; break; case KEY_LEFTCTRL: case KEY_RIGHTCTRL: ctrlk = val; break; case KEY_LEFTALT: case KEY_RIGHTALT: altk = val; break; case KEY_LEFTMETA: case KEY_RIGHTMETA: cmdk = val; break; case KEY_CAPSLOCK: if (val == 1) { caps = !caps; alllights(); } break; case KEY_NUMLOCK: if (val == 1) { numlock = !numlock; alllights(); } break; }
  for (size_t i = 0; i < sizeof named / sizeof *named; i++) if (named[i].code == code) name = named[i].name;
  if (code == KEY_SPACE) strcpy(txt, " ");
  for (size_t i = 0; i < sizeof pad / sizeof *pad; i++) if (pad[i].code == code) { if (pad[i].off && !numlock) { if (pad[i].off[0]) name = pad[i].off; } else { strcpy(k, pad[i].t); strcpy(txt, k); name = k; } }
  if (!name && code >= 2 && code <= 53 && usl[code]) {
    k[0] = usl[code]; name = k;
    if (thai) strcpy(txt, th[code][shiftk != caps] ? th[code][shiftk != caps] : ""); else { bool up = shiftk != (caps && isalpha((uint8_t)usl[code])); txt[0] = up ? usu[code] : usl[code]; }
  }
  if (!name) return;
  flushmove(); ObjMap *m = event(val ? "key" : "keyup"); wv_set(m, "key", wv_cstr(name)); mods(m); if (!val) return;
  wv_set(m, "text", wv_cstr(txt)); wv_set(m, "repeat", V_BOOL(val == 2));
}
static void button(int b, int val) { flushmove(); ObjMap *m = event(val ? "down" : "up"); wv_set(m, "button", V_NUM(b)); mods(m); }
static void clampmouse(void) { if (mx < 0) mx = 0; if (my < 0) my = 0; if (mx > W - 1) mx = W - 1; if (my > H - 1) my = H - 1; moved = true; }
static void readdev(int i) {
  struct input_event e[64]; ssize_t n; static double rx, ry;
  while ((n = read(dev[i].fd, e, sizeof e)) > 0) for (int k = 0; k < (int)(n / sizeof *e); k++) {
    int c = e[k].code, v = e[k].value;
    switch (e[k].type) {
      case EV_KEY: if (c >= BTN_LEFT && c <= BTN_MIDDLE) button(c - BTN_LEFT, v); else if (c < 256) keyevent(c, v); break;
      case EV_REL: if (c == REL_X) rx += v; else if (c == REL_Y) ry += v; else if (c == REL_WHEEL) wheel += v; else if (c == REL_HWHEEL) wheelx += v; break;
      case EV_ABS: if (!dev[i].abs) break; if (c == ABS_X) { mx = (double)(v - dev[i].xmin) * W / (dev[i].xmax - dev[i].xmin + 1); clampmouse(); } else if (c == ABS_Y) { my = (double)(v - dev[i].ymin) * H / (dev[i].ymax - dev[i].ymin + 1); clampmouse(); } break;
      case EV_SYN: if (rx || ry) { double sp = hypot(rx, ry), k2 = sp > 12 ? 1.7 : sp > 4 ? 1.3 : 1; mx += rx * k2; my += ry * k2; rx = ry = 0; clampmouse(); } break;
    }
  }
  if (n < 0 && errno == ENODEV) { close(dev[i].fd); dev[i] = dev[--ndev]; }
}

// ---- scripted input: one command per line on standard input
static char hbuf[65536]; static int hlen; static double hwait;
static int codeof(const char *n) { if (!strncmp(n, "kp", 2)) for (size_t i = 0; i < sizeof pad / sizeof *pad; i++) if (!strcmp(pad[i].t, !strcmp(n + 2, "plus") ? "+" : n + 2)) return pad[i].code; for (size_t i = 0; i < sizeof named / sizeof *named; i++) if (!strcmp(named[i].name, n)) return named[i].code; if (n[0] && !n[1]) for (int i = 2; i < 54; i++) if (usl[i] == n[0]) return i; return 0; }
static void hcommand(char *l) {
  char a[1000] = {0}; double x = mx, y = my; int n = 0;
  if (sscanf(l, "move %lf %lf", &x, &y) == 2) { mx = x; my = y; moved = true; }
  else if (!strncmp(l, "click", 5) || !strncmp(l, "rclick", 6)) { int b = l[0] == 'r'; if (sscanf(l + 5 + b, "%lf %lf", &x, &y) == 2) { mx = x; my = y; moved = true; } button(b, 1); button(b, 0); }
  else if (!strcmp(l, "down")) button(0, 1); else if (!strcmp(l, "up")) button(0, 0);
  else if (sscanf(l, "scroll %lf", &x) == 1) wheel += x;
  else if (sscanf(l, "wait %lf", &x) == 1) hwait = wv_now() + x / 1000;
  else if (!strncmp(l, "type ", 5)) { ObjMap *m; uint32_t c; for (char *p = l + 5; *p; p += n) { n = utf8_decode(p, (int)strlen(p), &c); flushmove(); m = event("key"); mods(m); char t[8] = {0}; memcpy(t, p, n); wv_set(m, "key", wv_cstr(c == ' ' ? "space" : t)); wv_set(m, "text", wv_cstr(t)); wv_set(m, "repeat", V_FALSE); m = event("keyup"); mods(m); wv_set(m, "key", wv_cstr(c == ' ' ? "space" : t)); } }
  else if (sscanf(l, "key %999s", a) == 1) { char *part = strtok(a, "+"); int codes[6], c = 0; while (part && c < 6) { codes[c++] = codeof(part); part = strtok(NULL, "+"); } for (int i = 0; i < c; i++) keyevent(codes[i], 1); for (int i = c - 1; i >= 0; i--) keyevent(codes[i], 0); }
  else if (sscanf(l, "press %999s", a) == 1) keyevent(codeof(a), 1); else if (sscanf(l, "release %999s", a) == 1) keyevent(codeof(a), 0);
  else if (sscanf(l, "size %lf %lf", &x, &y) == 2) { W = (int)x; H = (int)y; event("resize"); }
  else if (sscanf(l, "shot %999s", a) == 1) { ObjMap *m = event("shot"); wv_set(m, "path", wv_cstr(a)); }
  else if (!strcmp(l, "quit")) event("quit");
  else if (l[0] && l[0] != '#') fprintf(stderr, "headless: unknown command: %s\n", l);
}
static void hread(void) {
  if (hlen < (int)sizeof hbuf - 1) { ssize_t n = read(0, hbuf + hlen, sizeof hbuf - 1 - hlen); if (n > 0) hlen += n; }
  while (hlen && wv_now() >= hwait) { char *nl = memchr(hbuf, '\n', hlen); if (!nl) break; *nl = 0; int used = (int)(nl - hbuf) + 1; char line[1200]; snprintf(line, sizeof line, "%s", hbuf); memmove(hbuf, hbuf + used, hlen - used); hlen -= used; hcommand(line); if (!strncmp(line, "shot", 4)) break; }
}

// ---------------------------------------------------------------- Wavy API: screen
static void onsig(int s) { (void)s; quit = 1; }
static void restore(void) { if (tty >= 0) { ioctl(tty, KDSKBMODE, K_UNICODE); ioctl(tty, KDSETMODE, KD_TEXT); } }
static int unitsof(int px) { return (int)ceil(px / ui_scale - 1e-4); }
static void units(void) { back->k = ui_scale; back->lw = unitsof(W); back->lh = unitsof(H); }
static void newback(void) { if (IS_NULL(backv)) { back = surface_new(W, H); backv = wv_handle(&K_SURFACE, back); wv_keep(backv); } else { free(back->px); wv_bytes -= (size_t)back->w * back->h * 4; back->px = calloc((size_t)W * H, 4); if (!back->px) abort(); back->w = W; back->h = H; back->nstack = 0; back->clip = (Rect){0, 0, W, H}; wv_bytes += (size_t)W * H * 4; } units(); }
FN(s_open) {
  if (opened) return backv;
  const char *h = getenv("WAVY_HEADLESS"); drawcursors(); signal(SIGTERM, onsig); signal(SIGINT, onsig); signal(SIGPIPE, SIG_IGN);
  if (h) { headless = true; if (sscanf(h, "%dx%d", &W, &H) != 2) { W = 1440; H = 900; } fcntl(0, F_SETFL, O_NONBLOCK); }
  else {
    for (int i = 0; i < 50 && !opendrm(); i++) usleep(100000);
    if (drm < 0) return wv_error("ไม่พบจอภาพ (no display found)");
    int want = -1; if (argc > 1 && IS_NUM(args[0]) && IS_NUM(args[1])) for (int i = 0; i < nmodes; i++) if (modes[i].hdisplay == AS_NUM(args[0]) && modes[i].vdisplay == AS_NUM(args[1])) { want = i; break; }
    if ((want < 0 || !setmode(want)) && !setmode(preferred())) return wv_error("ตั้งค่าจอภาพไม่ได้ (cannot set a display mode): %s", strerror(errno));
    tty = open("/dev/tty1", O_RDWR | O_CLOEXEC | O_NOCTTY); if (tty >= 0) { ioctl(tty, KDSETMODE, KD_GRAPHICS); ioctl(tty, KDSKBMODE, K_OFF); atexit(restore); } // keys go to the desktop only, never to the console
    setupcursor(); scandev(); lastscan = wv_now();
    uev = socket(AF_NETLINK, SOCK_DGRAM | SOCK_NONBLOCK | SOCK_CLOEXEC, NETLINK_KOBJECT_UEVENT); struct sockaddr_nl a = {.nl_family = AF_NETLINK, .nl_groups = 1}; if (uev >= 0 && bind(uev, (void *)&a, sizeof a)) { close(uev); uev = -1; }
  }
  opened = true; mx = W / 2; my = H / 2; newback(); if (!headless) { showcursor(); movecursor(); } return backv;
}
FN(s_size) { ObjMap *m = wv_map(); wv_set(m, "w", V_NUM(unitsof(W))); wv_set(m, "h", V_NUM(unitsof(H))); wv_set(m, "pw", V_NUM(W)); wv_set(m, "ph", V_NUM(H)); return V_OBJ(m); } // w, h in units; pw, ph in pixels
FN(s_scale) { if (argc) { NUM(0, k); ui_scale = k < .5 || k != k ? .5f : k > 3 ? 3 : (float)k; if (back) units(); } return V_NUM(ui_scale); } // scale(k): pixels per unit for everything drawn on the screen
FN(s_modes) { ObjList *l = wv_list(); for (int i = 0; i < nmodes; i++) { bool dup = false; for (int j = 0; j < i; j++) if (modes[j].hdisplay == modes[i].hdisplay && modes[j].vdisplay == modes[i].vdisplay) dup = true; if (dup) continue; ObjMap *m = wv_map(); wv_set(m, "w", V_NUM(modes[i].hdisplay)); wv_set(m, "h", V_NUM(modes[i].vdisplay)); wv_push_item(l, V_OBJ(m)); } return V_OBJ(l); }
static void afterresize(void) { newback(); clampmouse(); lastx = -1000; if (!headless) { showcursor(); movecursor(); } }
FN(s_setmode) { INT(0, w); INT(1, h); if (headless) return V_FALSE; for (int i = 0; i < nmodes; i++) if (modes[i].hdisplay == w && modes[i].vdisplay == h) { if (w == W && h == H) return V_TRUE; if (!setmode(i)) return V_FALSE; afterresize(); return V_TRUE; } return V_FALSE; }
FN(s_follow) { // follow(w, h): take the size the window of the virtual machine asks for; lines must be a multiple of 8 wide
  INT(0, w); INT(1, h); w &= ~7; if (headless || !told || w < 640 || h < 480 || w > 7680 || h > 4320 || (w == W && h == H)) return V_FALSE;
  int i = nmodes < 64 ? nmodes : 63; struct drm_mode_modeinfo m = {.hdisplay = w, .hsync_start = w + 48, .hsync_end = w + 80, .htotal = w + 160, .vdisplay = h, .vsync_start = h + 3, .vsync_end = h + 9, .vtotal = h + 30, .vrefresh = 60};
  m.clock = (uint32_t)((w + 160) * (h + 30) * 60 / 1000); snprintf(m.name, sizeof m.name, "%dx%d", w, h); modes[i] = m;
  if (!setmode(i)) return V_FALSE; afterresize(); return V_TRUE;
}
FN(s_present) { // present([x, y, w, h, ...]): copy these areas of the back buffer to the screen
  if (!IS_LIST(args[0])) return wv_error("present needs a list");
  if (headless || !scan) return V_NULL;
  ObjList *l = AS_LIST(args[0]);
  for (int i = 0; i + 3 < l->count; i += 4) {
    int r[4]; for (int k = 0; k < 4; k++) if (!arg_int(l->v, i + k, &r[k])) return V_NULL;
    int x1 = topx(r[0] + r[2], ui_scale), y1 = topx(r[1] + r[3], ui_scale); r[0] = topx(r[0], ui_scale); r[1] = topx(r[1], ui_scale); if (r[0] < 0) r[0] = 0; if (r[1] < 0) r[1] = 0; if (x1 > W) x1 = W; if (y1 > H) y1 = H; if (r[0] >= x1 || r[1] >= y1) continue;
    copyout(r[0], r[1], x1, y1); dirty(r[0], r[1], x1, y1);
  }
  if (l->count) softcursor(true);
  return V_NULL;
}
FN(s_cursor) { STR(0, n); const char *k[5] = {"arrow", "hand", "text", "resize", "hresize"}; for (int i = 0; i < 5; i++) if (!strcmp(k[i], n->s) && i != cur) { cur = i; if (!headless) { showcursor(); movecursor(); } } return V_NULL; }
FN(s_layout) { if (argc) { STR(0, l); thai = !strcmp(l->s, "th"); } return wv_cstr(thai ? "th" : "us"); }
FN(s_caps) { return V_BOOL(caps); }
FN(s_num) { return V_BOOL(numlock); }
// A new size reaches VirtualBox on two ways. Now and then one of them combines the new line length with the old place of the
// picture, which then stays skewed; sending the same values again is ignored. Moving to another piece of screen memory of
// the same size is not, so that is done shortly after every change.
static void setagain(void) {
  if (!again || wv_now() < again) return;
  int left = agains - 1; if (setmode(curmode)) { showcursor(); movecursor(); dirty(0, 0, W, H); }
  agains = left; again = left > 0 ? wv_now() + 1 : 0;
}
FN(s_poll) { // wait up to `ms` for input or program output; returns a list of events
  NUM(0, ms); queue = wv_list(); struct pollfd p[MAXDEV + 80]; int n = 0;
  if (headless) { p[n++] = (struct pollfd){0, POLLIN, 0}; hread(); if (hlen) { double left = (hwait - wv_now()) * 1000; if (left < 0) left = 0; if (left < ms) ms = left + .5; n = 0; } }
  else { if (wv_now() - lastscan > 2) { lastscan = wv_now(); scandev(); } for (int i = 0; i < ndev; i++) p[n++] = (struct pollfd){dev[i].fd, POLLIN, 0}; if (uev >= 0) p[n++] = (struct pollfd){uev, POLLIN, 0}; }
  if (again) { double left = (again - wv_now()) * 1000; if (left < ms) ms = left < 0 ? 0 : left; }
  sys_reap(); n += sys_pollfds(p + n, 64); if (AS_LIST(V_OBJ(queue))->count || moved) ms = 0;
  poll(p, n, ms < 0 ? 0 : ms > 2000 ? 2000 : (int)ceil(ms)); sys_collect(p, n);
  if (headless) hread();
  else {
    for (int i = ndev - 1; i >= 0; i--) readdev(i);
    if (uev >= 0) { char b[4096]; ssize_t k; bool hot = false; while ((k = recv(uev, b, sizeof b - 1, 0)) > 0) { b[k] = 0; if (memmem(b, k, "SUBSYSTEM=drm", 13)) hot = true; }
      if (hot && !told) { int ow = W, oh = H; if (probe()) { int i = -1; for (int j = 0; j < nmodes; j++) if (modes[j].type & DRM_MODE_TYPE_PREFERRED) { i = j; break; } if (i >= 0 && (modes[i].hdisplay != ow || modes[i].vdisplay != oh) && setmode(i)) { afterresize(); event("resize"); } } } }
    if (moved) movecursor();
    setagain();
  }
  if (headless) for (int i = 0; i < queue->count; i++) if (wv_equal(wv_get(AS_MAP(queue->v[i]), "type"), wv_cstr("resize"))) afterresize();
  flushmove(); if (wheel || wheelx) { ObjMap *m = event("scroll"); wv_set(m, "dy", V_NUM(-wheel)); wv_set(m, "dx", V_NUM(wheelx)); mods(m); wheel = wheelx = 0; }
  if (quit) event("quit");
  return V_OBJ(queue);
}
void platform_open(void) {
  gfx_open(); ObjMap *m = wv_module("screen");
  wv_def(m, "open", s_open, 0, 2); wv_def(m, "size", s_size, 0, 0); wv_def(m, "scale", s_scale, 0, 1); wv_def(m, "modes", s_modes, 0, 0); wv_def(m, "set_mode", s_setmode, 2, 2); wv_def(m, "follow", s_follow, 2, 2); wv_def(m, "present", s_present, 1, 1); wv_def(m, "cursor", s_cursor, 1, 1); wv_def(m, "layout", s_layout, 0, 1); wv_def(m, "caps", s_caps, 0, 0); wv_def(m, "numlock", s_num, 0, 0); wv_def(m, "poll", s_poll, 1, 1);
}
