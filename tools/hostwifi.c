// wavy-hostwifi: prints the list of Wi-Fi networks that the helper on the host computer left in the properties of the
// virtual machine, as "NAME=VALUE" lines. VBoxControl can only do this as root; this asks for these few names as the user.
#include <fcntl.h>
#include <linux/vboxguest.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

enum { GET_PROP = 1, LONGEST = 1024, PARTS = 40 };
typedef struct vmmdev_hgcm_function_parameter Parm;
static int dev; static uint32_t client;
static Parm mem(void *b, uint32_t n, int in) { Parm p = {.type = in ? VMMDEV_HGCM_PARM_TYPE_LINADDR_IN : VMMDEV_HGCM_PARM_TYPE_LINADDR_OUT}; p.u.pointer.size = n; p.u.pointer.u.linear_addr = (uintptr_t)b; return p; }
static int get(const char *name, char *out, size_t max) { // 0 when there is such a property
  char path[64], b[LONGEST + 256] = ""; int n = snprintf(path, sizeof path, "/Wavy/Wifi/%s", name) + 1;
  struct { struct vbg_ioctl_hgcm_call c; Parm p[4]; } __attribute__((packed)) q; memset(&q, 0, sizeof q);
  q.c.hdr = (struct vbg_ioctl_hdr){sizeof q, VBG_IOCTL_HDR_VERSION, VBG_IOCTL_HDR_TYPE_DEFAULT, -1, 0, 0}; q.c.client_id = client; q.c.function = GET_PROP; q.c.timeout_ms = 3000; q.c.parm_count = 4;
  q.p[0] = mem(path, (uint32_t)n, 1); q.p[1] = mem(b, sizeof b, 0); q.p[2].type = VMMDEV_HGCM_PARM_TYPE_64BIT; q.p[3].type = VMMDEV_HGCM_PARM_TYPE_32BIT;
  if (ioctl(dev, VBG_IOCTL_HGCM_CALL_64(sizeof q), &q) < 0 || q.c.hdr.rc < 0) return -1;
  b[sizeof b - 1] = 0; size_t k = 0; for (char *s = b; *s && k + 1 < max; s++) if (*s >= 32 && *s < 127) out[k++] = *s; // one line of plain characters, whatever was in it
  out[k] = 0; return 0;
}
int main(void) {
  dev = open("/dev/vboxuser", O_RDWR | O_CLOEXEC); if (dev < 0) return 2;
  struct vbg_ioctl_hgcm_connect c; memset(&c, 0, sizeof c); c.hdr = (struct vbg_ioctl_hdr){sizeof c.hdr + sizeof c.u.in, VBG_IOCTL_HDR_VERSION, VBG_IOCTL_HDR_TYPE_DEFAULT, -1, sizeof c.hdr + sizeof c.u.out, 0};
  c.u.in.loc.type = VMMDEV_HGCM_LOC_LOCALHOST_EXISTING; strcpy(c.u.in.loc.u.localhost.service_name, "VBoxGuestPropSvc");
  if (ioctl(dev, VBG_IOCTL_HGCM_CONNECT, &c) < 0 || c.hdr.rc < 0) return 3;
  client = c.u.out.client_id; char v[LONGEST + 1], name[16]; if (get("Info", v, sizeof v)) return 4;
  printf("Info=%s\n", v); const char *bar = strchr(v, '|'); int n = bar ? atoi(bar + 1) : 0; if (n > PARTS) n = PARTS;
  for (int i = 0; i < n; i++) { snprintf(name, sizeof name, "%d", i); if (!get(name, v, sizeof v)) printf("%s=%s\n", name, v); }
  return 0;
}
