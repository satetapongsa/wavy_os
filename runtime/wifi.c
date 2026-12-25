#include "wifi.h"
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

#define CONF "/etc/wpa_supplicant/wavy.conf"
#define OFF "/etc/wpa_supplicant/wavy.off"
#define DIRS "/run/wavy-wpa"
static char card[16]; static pid_t daemon_pid, events_pid; static int ctl = -1, tries; // the wireless card in use, its programs, and the line to them

static pid_t run(char *const argv[]) {
  pid_t p = fork(); if (p) return p;
  for (int i = 1; i < 32; i++) signal(i, SIG_DFL);
  setsid(); int n = open("/dev/null", O_RDWR); dup2(n, 0); dup2(n, 1); dup2(n, 2);
  clearenv(); setenv("PATH", "/usr/sbin:/usr/bin:/sbin:/bin", 1); execv(argv[0], argv); _exit(127);
}
static bool find_card(char *name, size_t max) {
  DIR *d = opendir("/sys/class/net"); if (!d) return false; struct dirent *e; bool ok = false; char p[300];
  while (!ok && (e = readdir(d))) { if (e->d_name[0] == '.' || strlen(e->d_name) >= max) continue; snprintf(p, sizeof p, "/sys/class/net/%s/phy80211", e->d_name); if (!access(p, F_OK)) { strcpy(name, e->d_name); ok = true; } }
  closedir(d); return ok;
}
static void hang_up(void) { if (ctl >= 0) { close(ctl); ctl = -1; } unlink(DIRS "/me"); }
static void stop(void) { hang_up(); if (events_pid > 0) kill(events_pid, SIGTERM); if (daemon_pid > 0) kill(daemon_pid, SIGTERM); if (card[0]) { char *a[] = {"/system/bin/wavy-wifi-event", card, "DISCONNECTED", NULL}; run(a); } card[0] = 0; tries = 0; }
static bool dial(void) { // connect to the control socket of wpa_supplicant
  if (ctl >= 0) return true; if (!card[0]) return false;
  int s = socket(AF_UNIX, SOCK_DGRAM | SOCK_CLOEXEC, 0); if (s < 0) return false; struct sockaddr_un me = {AF_UNIX, DIRS "/me"}, it = {.sun_family = AF_UNIX}; unlink(me.sun_path); snprintf(it.sun_path, sizeof it.sun_path, DIRS "/%s", card);
  if (bind(s, (void *)&me, sizeof me) || connect(s, (void *)&it, sizeof it)) { close(s); unlink(me.sun_path); return false; }
  ctl = s; return true;
}
static size_t tell(const char *line, char *out, size_t max) { // one command, one answer
  out[0] = 0; if (!dial()) return 0; char junk[512]; while (recv(ctl, junk, sizeof junk, MSG_DONTWAIT) >= 0) {}
  if (send(ctl, line, strlen(line), MSG_DONTWAIT | MSG_NOSIGNAL) < 0) { hang_up(); return 0; }
  struct pollfd f = {ctl, POLLIN, 0}; if (poll(&f, 1, 700) <= 0) return 0; ssize_t n = recv(ctl, out, max - 1, MSG_DONTWAIT); if (n < 0) n = 0; out[n] = 0; return (size_t)n;
}
static bool okay(const char *line) { char b[256]; tell(line, b, sizeof b); return !strncmp(b, "OK", 2); }

void wifi_ended(pid_t p) { if (p == daemon_pid) { daemon_pid = 0; hang_up(); } if (p == events_pid) events_pid = 0; }
void wifi_watch(void) {
  char name[16]; if (!find_card(name, sizeof name) || !access(OFF, F_OK)) { if (card[0]) stop(); return; }
  if (card[0] && strcmp(card, name)) stop();
  if (daemon_pid <= 0) { if (tries > 5) return; tries++; strcpy(card, name); mkdir(DIRS, 0700); chmod(DIRS, 0700); mkdir("/etc/wpa_supplicant", 0755);
    int fd = open(CONF, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC | O_NOFOLLOW, 0600); if (fd >= 0) { dprintf(fd, "ctrl_interface=" DIRS "\nupdate_config=1\nsae_pwe=2\n"); close(fd); }
    char *a[] = {"/sbin/wpa_supplicant", "-i", card, "-D", "nl80211", "-c", CONF, NULL}; daemon_pid = run(a); return; }
  if (events_pid <= 0 && dial()) { char *a[] = {"/sbin/wpa_cli", "-p", DIRS, "-i", card, "-a", "/system/bin/wavy-wifi-event", NULL}; events_pid = run(a); }
}

// Network names come from the air in printf style (\xe0\xb8...); turn one into hexadecimal digits
static bool hexname(const char *s, char *out) {
  int n = 0; while (*s) { unsigned c = (unsigned char)*s++; if (c == '\\') { c = (unsigned char)*s++; unsigned v; int used = 0; switch (c) { case '\\': case '"': break; case 'n': c = '\n'; break; case 'r': c = '\r'; break; case 't': c = '\t'; break; case 'e': c = 27; break; case 'x': if (sscanf(s, "%2x%n", &v, &used) != 1 || used != 2) return false; c = v; s += 2; break; default: return false; } }
    if (n >= 32) return false; sprintf(out + n * 2, "%02x", c); n++; }
  return n > 0;
}
static int known(const char *hex) { // the number of a saved network, or -1
  char l[8192], q[64], v[256], h[80]; tell("LIST_NETWORKS", l, sizeof l); char *save, *t = strtok_r(l, "\n", &save);
  while ((t = strtok_r(NULL, "\n", &save))) { int id = atoi(t); snprintf(q, sizeof q, "GET_NETWORK %d ssid", id); tell(q, v, sizeof v);
    if (v[0] == '"') { size_t n = strlen(v); if (n < 2 || n > 34) continue; for (size_t i = 1; i + 1 < n; i++) sprintf(h + (i - 1) * 2, "%02x", (unsigned char)v[i]); if (!strcmp(h, hex)) return id; } else if (!strcmp(v, hex)) return id; }
  return -1;
}
static bool join(const char *name, const char *pw) {
  char hex[80], q[256], b[64]; size_t n = strlen(pw); if (!hexname(name, hex)) return false;
  if (n && (n < 8 || n > 63)) return false; for (size_t i = 0; i < n; i++) if (pw[i] < 32 || pw[i] > 126) return false;
  int id = known(hex); bool fresh = id < 0;
  if (fresh) { tell("ADD_NETWORK", b, sizeof b); char *e; id = (int)strtol(b, &e, 10); if (e == b) return false; snprintf(q, sizeof q, "SET_NETWORK %d ssid %s", id, hex); if (!okay(q)) goto bad; snprintf(q, sizeof q, "SET_NETWORK %d scan_ssid 1", id); okay(q); }
  if (n) { snprintf(q, sizeof q, "SET_NETWORK %d psk \"%s\"", id, pw); bool ok = okay(q); explicit_bzero(q, sizeof q); if (!ok) goto bad; snprintf(q, sizeof q, "SET_NETWORK %d key_mgmt WPA-PSK WPA-PSK-SHA256 SAE", id); if (!okay(q)) { snprintf(q, sizeof q, "SET_NETWORK %d key_mgmt WPA-PSK", id); okay(q); } snprintf(q, sizeof q, "SET_NETWORK %d ieee80211w 1", id); okay(q); }
  else if (fresh) { snprintf(q, sizeof q, "SET_NETWORK %d key_mgmt NONE", id); if (!okay(q)) goto bad; }
  snprintf(q, sizeof q, "SELECT_NETWORK %d", id); if (!okay(q)) goto bad; okay("ENABLE_NETWORK all"); okay("SAVE_CONFIG"); return true;
bad: if (fresh) { snprintf(q, sizeof q, "REMOVE_NETWORK %d", id); okay(q); } return false;
}
size_t wifi_ask(const char *what, const char *a, const char *b, char *out, size_t max) {
  const char *r = "no"; char name[16];
  if (!strcmp(what, "state")) { if (!find_card(name, sizeof name)) r = "none"; else if (!access(OFF, F_OK)) r = "off"; else { size_t n = tell("STATUS", out, max); if (n) return n; r = "starting"; } }
  else if (!strcmp(what, "scan")) r = okay("SCAN") ? "yes" : "no";
  else if (!strcmp(what, "list")) { size_t n = tell("SCAN_RESULTS", out, max); if (n) return n; }
  else if (!strcmp(what, "saved")) { size_t n = tell("LIST_NETWORKS", out, max); if (n) return n; }
  else if (!strcmp(what, "join")) r = join(a, b) ? "yes" : "no";
  else if (!strcmp(what, "leave")) r = okay("DISCONNECT") ? "yes" : "no";
  else if (!strcmp(what, "forget")) { char hex[80]; int id = hexname(a, hex) ? known(hex) : -1; if (id >= 0) { char q[64]; snprintf(q, sizeof q, "REMOVE_NETWORK %d", id); if (okay(q)) { okay("SAVE_CONFIG"); r = "yes"; } } }
  else if (!strcmp(what, "off")) { mkdir("/etc/wpa_supplicant", 0755); int fd = open(OFF, O_WRONLY | O_CREAT | O_CLOEXEC | O_NOFOLLOW, 0644); if (fd >= 0) { close(fd); r = "yes"; } wifi_watch(); }
  else if (!strcmp(what, "on")) { unlink(OFF); tries = 0; wifi_watch(); r = "yes"; }
  else if (!strcmp(what, "lan")) { char *v[] = {"/system/bin/wavy-wifi-event", "eth0", "RENEW", NULL}; run(v); r = "yes"; }
  size_t n = strlen(r); memcpy(out, r, n + 1); return n;
}
