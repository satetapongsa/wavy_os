// wavy-hostclip: shares copied text with the computer that runs VirtualBox, through the clipboard service of the
// virtual machine. No screen is needed, so it takes well under a megabyte.
// Out: "clip LEN\n" and the text, whenever something was copied on the host; "size W H\n" when the window of the
// virtual machine changed. In: "p LEN\n" and the text copied here.
#include <errno.h>
#include <fcntl.h>
#include <linux/vboxguest.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

enum { GET_MSG = 1, REPORT = 2, READ = 3, WRITE = 4 };      // what a guest may ask the service
enum { M_QUIT = 1, M_READ = 2, M_FORMATS = 3 };             // what the host tells a guest
#define UNICODE_TEXT 1u
#define MOST (4u << 20)
#define FOLLOWS_WINDOW 4u                                   // the "graphics" bit in what a guest can do
#define WINDOW_CHANGED 4u                                   // the event that the host sends with a new size
static int dev; static uint32_t client; static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER; static uint16_t *mine; static size_t mine_n; // text copied here, as UTF-16

typedef struct vmmdev_hgcm_function_parameter Parm;
static Parm u32(uint32_t v) { Parm p = {.type = VMMDEV_HGCM_PARM_TYPE_32BIT}; p.u.value32 = v; return p; }
static Parm mem(void *b, uint32_t n, bool in) { Parm p = {.type = in ? VMMDEV_HGCM_PARM_TYPE_LINADDR_IN : VMMDEV_HGCM_PARM_TYPE_LINADDR_OUT}; p.u.pointer.size = n; p.u.pointer.u.linear_addr = (uintptr_t)b; return p; }
static int call(uint32_t fn, Parm *p, int n) { // 0 and up is success, below is an error of VirtualBox
  struct { struct vbg_ioctl_hgcm_call c; Parm p[4]; } __attribute__((packed)) q; memset(&q, 0, sizeof q); uint32_t size = (uint32_t)(sizeof q.c + n * sizeof *p);
  q.c.hdr = (struct vbg_ioctl_hdr){size, VBG_IOCTL_HDR_VERSION, VBG_IOCTL_HDR_TYPE_DEFAULT, -1, 0, 0}; q.c.client_id = client; q.c.function = fn; q.c.timeout_ms = UINT32_MAX; q.c.parm_count = (uint16_t)n; memcpy((char *)&q + sizeof q.c, p, n * sizeof *p);
  int r = ioctl(dev, VBG_IOCTL_HGCM_CALL_64(size), &q); if (r < 0) return errno == EINTR ? 0 : -1; memcpy(p, (char *)&q + sizeof q.c, n * sizeof *p); return q.c.hdr.rc;
}

static void from_host(void) {
  uint32_t room = 65536; uint16_t *b = NULL; uint32_t got = 0;
  for (int i = 0; i < 3; i++) { b = realloc(b, room); if (!b) exit(1); Parm p[3] = {u32(UNICODE_TEXT), mem(b, room, false), u32(0)}; if (call(READ, p, 3) < 0) { free(b); return; } got = p[2].u.value32; if (got <= room) break; if (got > MOST) { free(b); return; } room = got; got = 0; }
  size_t n = got / 2, k = 0; char *out = malloc(n * 3 + 1); if (!out) exit(1);
  for (size_t i = 0; i < n && b[i]; i++) { uint32_t c = b[i]; if (c == '\r' && i + 1 < n && b[i + 1] == '\n') continue;
    if (c >= 0xd800 && c < 0xdc00 && i + 1 < n && b[i + 1] >= 0xdc00 && b[i + 1] < 0xe000) c = 0x10000 + ((c - 0xd800) << 10) + (b[++i] - 0xdc00); else if (c >= 0xd800 && c < 0xe000) c = 0xfffd;
    if (c < 0x80) out[k++] = (char)c; else if (c < 0x800) { out[k++] = (char)(0xc0 | c >> 6); out[k++] = (char)(0x80 | (c & 63)); } else if (c < 0x10000) { out[k++] = (char)(0xe0 | c >> 12); out[k++] = (char)(0x80 | (c >> 6 & 63)); out[k++] = (char)(0x80 | (c & 63)); }
    else { out[k++] = (char)(0xf0 | c >> 18); out[k++] = (char)(0x80 | (c >> 12 & 63)); out[k++] = (char)(0x80 | (c >> 6 & 63)); out[k++] = (char)(0x80 | (c & 63)); } }
  if (k) { flockfile(stdout); printf("clip %zu\n", k); fwrite(out, 1, k, stdout); putchar('\n'); fflush(stdout); funlockfile(stdout); }
  free(out); free(b);
}
static void to_host(uint32_t format) { pthread_mutex_lock(&lock); uint16_t none = 0; bool ok = format == UNICODE_TEXT && mine; Parm p[2] = {u32(ok ? UNICODE_TEXT : 0), mem(ok ? mine : &none, ok ? (uint32_t)(mine_n * 2) : 0, true)}; call(WRITE, p, 2); pthread_mutex_unlock(&lock); }
static void *listen_host(void *a) {
  (void)a; int bad = 0;
  for (;;) { Parm p[2] = {u32(0), u32(0)}; int r = call(GET_MSG, p, 2); if (r < 0) { if (++bad > 20) exit(1); usleep(500000); continue; } bad = 0;
    uint32_t m = p[0].u.value32, f = p[1].u.value32; if (m == M_QUIT) exit(0); if (m == M_READ) to_host(f); if (m == M_FORMATS && f & UNICODE_TEXT) from_host(); }
}
static void *listen_size(void *a) { // the size of the window on the host
  struct { struct vbg_ioctl_hdr hdr; uint32_t w, h, bpp, ack, display, x, y; uint8_t on, moved, pad[2]; } q; (void)a; int bad = 0;
  struct { struct vbg_ioctl_hdr hdr; uint32_t or_mask, not_mask; } f = {{sizeof f, VBG_IOCTL_HDR_VERSION, VBG_IOCTL_HDR_TYPE_DEFAULT, -1, sizeof f.hdr, 0}, WINDOW_CHANGED, 0}; if (ioctl(dev, VBG_IOCTL_CHANGE_FILTER_MASK, &f) < 0) return NULL;
  for (;;) { memset(&q, 0, sizeof q); q.hdr = (struct vbg_ioctl_hdr){sizeof q, VBG_IOCTL_HDR_VERSION, VMMDEVREQ_GET_DISPLAY_CHANGE_REQEX, -1, sizeof q, 0}; q.ack = WINDOW_CHANGED;
    if (ioctl(dev, VBG_IOCTL_VMMDEV_REQUEST(sizeof q), &q) >= 0 && q.hdr.rc >= 0 && !q.display && q.w && q.h) { flockfile(stdout); printf("size %u %u\n", q.w, q.h); fflush(stdout); funlockfile(stdout); }
    struct vbg_ioctl_wait_for_events w; memset(&w, 0, sizeof w); w.hdr = (struct vbg_ioctl_hdr){sizeof w.hdr + sizeof w.u.in, VBG_IOCTL_HDR_VERSION, VBG_IOCTL_HDR_TYPE_DEFAULT, -1, sizeof w.hdr + sizeof w.u.out, 0}; w.u.in.timeout_ms = UINT32_MAX; w.u.in.events = WINDOW_CHANGED;
    if (ioctl(dev, VBG_IOCTL_WAIT_FOR_EVENTS, &w) < 0 || w.hdr.rc < 0) { if (++bad > 20) return NULL; usleep(500000); } else bad = 0; }
}
static void copied(const unsigned char *s, size_t n) { // keep the text ready for the host, with its line ends
  uint16_t *w = malloc((n * 2 + 1) * 2); if (!w) exit(1); size_t k = 0;
  for (size_t i = 0; i < n;) { uint32_t c = s[i++]; int more = c >= 0xf0 ? 3 : c >= 0xe0 ? 2 : c >= 0xc0 ? 1 : 0; if (more) { c &= 0x3f >> more; while (more-- && i < n && (s[i] & 0xc0) == 0x80) c = c << 6 | (s[i++] & 63); } else if (c >= 0x80) c = 0xfffd;
    if (c == '\n' && (!k || w[k - 1] != '\r')) w[k++] = '\r';
    if (c >= 0x10000) { c -= 0x10000; w[k++] = (uint16_t)(0xd800 + (c >> 10 & 0x3ff)); w[k++] = (uint16_t)(0xdc00 + (c & 0x3ff)); } else w[k++] = (uint16_t)c; }
  w[k++] = 0; pthread_mutex_lock(&lock); free(mine); mine = w; mine_n = k; pthread_mutex_unlock(&lock);
  Parm p[1] = {u32(UNICODE_TEXT)}; call(REPORT, p, 1);
}
int main(void) {
  dev = open("/dev/vboxuser", O_RDWR | O_CLOEXEC); if (dev < 0) return 2;
  // the host only sends the size of its window to guests that say they can follow it
  struct vbg_ioctl_set_guest_caps g; memset(&g, 0, sizeof g); g.hdr = (struct vbg_ioctl_hdr){sizeof g.hdr + sizeof g.u.in, VBG_IOCTL_HDR_VERSION, VBG_IOCTL_HDR_TYPE_DEFAULT, -1, sizeof g.hdr + sizeof g.u.out, 0};
  g.u.in.or_mask = FOLLOWS_WINDOW; ioctl(dev, VBG_IOCTL_CHANGE_GUEST_CAPABILITIES, &g);
  struct vbg_ioctl_hgcm_connect c; memset(&c, 0, sizeof c); c.hdr = (struct vbg_ioctl_hdr){sizeof c.hdr + sizeof c.u.in, VBG_IOCTL_HDR_VERSION, VBG_IOCTL_HDR_TYPE_DEFAULT, -1, sizeof c.hdr + sizeof c.u.out, 0};
  c.u.in.loc.type = VMMDEV_HGCM_LOC_LOCALHOST_EXISTING; strcpy(c.u.in.loc.u.localhost.service_name, "VBoxSharedClipboard");
  if (ioctl(dev, VBG_IOCTL_HGCM_CONNECT, &c) < 0 || c.hdr.rc < 0) return 3;
  client = c.u.out.client_id; pthread_t t; if (pthread_create(&t, NULL, listen_host, NULL) || pthread_create(&t, NULL, listen_size, NULL)) return 4;
  char line[64]; while (fgets(line, sizeof line, stdin)) { unsigned long n; if (sscanf(line, "p %lu", &n) != 1 || n > MOST) return 5; unsigned char *b = malloc(n + 1); if (!b || fread(b, 1, n, stdin) != n) return 0; copied(b, n); free(b); }
  return 0;
}
