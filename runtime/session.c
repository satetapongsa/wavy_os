// wavy-session: starts the desktop as the normal user on the first console, restarts it if it
// ever stops, accepts two words ("poweroff", "reboot") from it, looks after Wi-Fi, and checks and changes the password of the
// desktop user. Runs as root, so it stays small.
#include <sys/resource.h>
#include <sys/prctl.h>
#include <sys/mman.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <grp.h>
#include <crypt.h>
#include <linux/kd.h>
#include <poll.h>
#include <pwd.h>
#include <shadow.h>
#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/random.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>
#include "wifi.h"

#define CTL "/run/wavy.ctl"
#define LOG "/var/log/wavy.log"
static const char *user = "wavy";
static int wire = -1; static bool greet; // our end of the private socket to the desktop; show the sign-in screen next time

static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec / 1e9; }
static void say(const char *s) { int fd = open(LOG, O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC | O_NOFOLLOW, 0644); if (fd < 0) return; dprintf(fd, "[%ld] %s\n", (long)time(NULL), s); close(fd); }

static void console_text(void) { // give the screen and keyboard back to the text console
  int fd = open("/dev/tty1", O_RDWR | O_CLOEXEC | O_NOCTTY); if (fd < 0) return;
  ioctl(fd, KDSKBMODE, K_UNICODE); ioctl(fd, KDSETMODE, KD_TEXT); close(fd);
}

static void keep_alive(const char *score) { int f = open("/proc/self/oom_score_adj", O_WRONLY | O_CLOEXEC); if (f >= 0) { if (write(f, score, strlen(score)) < 0) say("oom_score_adj"); close(f); } } // when memory runs out other programs go first
static void become_user(const struct passwd *p) {
  if (initgroups(p->pw_name, p->pw_gid) || setgid(p->pw_gid) || setuid(p->pw_uid) || setuid(0) == 0) _exit(126);
  clearenv(); setenv("HOME", p->pw_dir, 1); setenv("USER", p->pw_name, 1); setenv("LOGNAME", p->pw_name, 1); setenv("SHELL", p->pw_shell, 1);
  setenv("PATH", "/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin", 1); setenv("LANG", "C.UTF-8", 1); setenv("EDITOR", "nano", 1);
  setenv("WAVY_LIB", "/system/lib", 1); setenv("WAVY_SYS", "/system", 1); setenv("WAVY_BIN", "/system/bin/wavy", 1);
  if (chdir(p->pw_dir) && chdir("/")) _exit(126);
}

// ---- passwords
static bool has_password(void) { struct spwd *s = getspnam(user); return s && s->sp_pwdp && s->sp_pwdp[0] && s->sp_pwdp[0] != '!' && s->sp_pwdp[0] != '*'; }
static bool same(const char *a, const char *b) { size_t n = strlen(a), m = strlen(b); unsigned d = n != m; for (size_t i = 0; i < n && i < m; i++) d |= (unsigned char)a[i] ^ (unsigned char)b[i]; return !d; }
static bool check(const char *pw) { // wrong tries make the next ones wait longer
  static int fails; static double until; if (!has_password()) return true; if (now() < until) return false;
  struct spwd *s = getspnam(user); char *h = s ? crypt(pw, s->sp_pwdp) : NULL; bool ok = h && h[0] != '*' && same(h, s->sp_pwdp);
  if (ok) fails = 0; else if (++fails >= 5) until = now() + (fails >= 10 ? 60 : 10);
  return ok;
}
static bool run_with(char *const argv[], const char *input) {
  int p[2]; if (pipe2(p, O_CLOEXEC)) return false; pid_t c = fork(); if (c < 0) { close(p[0]); close(p[1]); return false; }
  if (!c) { dup2(p[0], 0); int n = open("/dev/null", O_WRONLY); dup2(n, 1); dup2(n, 2); execv(argv[0], argv); _exit(127); }
  close(p[0]); size_t n = strlen(input); bool ok = write(p[1], input, n) == (ssize_t)n; close(p[1]);
  int st; pid_t r; while ((r = waitpid(c, &st, 0)) < 0 && errno == EINTR) {} return ok && r == c && WIFEXITED(st) && !WEXITSTATUS(st);
}
static void sudo_rule(bool ask) { // sudo asks for the password once there is one; a file edited by hand is left alone
  static const char *head = "# Written by the session: sudo asks for the password as soon as one is set.\n%wheel ALL=(ALL:ALL) ";
  const char *path = "/etc/sudoers.d/wavy", *tmp = "/etc/sudoers.d/wavy.new"; char b[1024] = {0}; int fd = open(path, O_RDONLY | O_CLOEXEC); if (fd >= 0) { if (read(fd, b, sizeof b - 1) < 0) b[0] = 0; close(fd); if (strncmp(b, head, strlen(head)) || !strstr(b, "NOPASSWD") == ask) return; } else return;
  fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW | O_CLOEXEC, 0440); if (fd < 0) return; bool ok = dprintf(fd, "%s%sALL\n", head, ask ? "" : "NOPASSWD: ") > 0 && !fchmod(fd, 0440) && !fsync(fd); close(fd); if (!ok || rename(tmp, path)) unlink(tmp);
}
static bool set_password(const char *pw) {
  if (!*pw) { char *a[] = {"/usr/sbin/usermod", "-p", "!", (char *)user, NULL}; if (!run_with(a, "")) return false; sudo_rule(false); return true; }
  size_t n = strlen(pw); if (n < 4 || n > 72) return false; for (size_t i = 0; i < n; i++) if ((unsigned char)pw[i] < 32) return false;
  static const char set[] = "./ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789"; unsigned char r[22]; if (getrandom(r, sizeof r, 0) != sizeof r) return false;
  char salt[32] = "$2b$12$", in[256]; for (int i = 0; i < 22; i++) salt[7 + i] = set[r[i] & 63]; salt[28] = ".Oeu"[r[21] & 3]; // the last character carries only two bits
  char *h = crypt(pw, salt); if (!h || strncmp(h, "$2b$12$", 7)) return false; snprintf(in, sizeof in, "%s:%s\n", user, h);
  char *a[] = {"/usr/sbin/chpasswd", "-e", NULL}; if (!run_with(a, in)) return false; sudo_rule(true); return true;
}
static void serve(void) { // one request from the desktop: words that end in a zero byte
  char b[513]; ssize_t n = recv(wire, b, 512, MSG_DONTWAIT); if (n == 0) { close(wire); wire = -1; } if (n <= 0) return; b[n] = 0;
  const char *w[4] = {b, "", "", ""}; int c = 1; for (ssize_t i = 0; i < n - 1 && c < 4; i++) if (!b[i]) w[c++] = b + i + 1;
  const char *a = "no";
  if (!strcmp(w[0], "state")) a = has_password() ? "password" : "open";
  else if (!strcmp(w[0], "enter")) a = check(w[1]) ? "yes" : "no";
  else if (!strcmp(w[0], "change")) a = check(w[1]) && set_password(w[2]) ? "changed" : "refused";
  else if (!strcmp(w[0], "logout")) { greet = true; a = "bye"; }
  else if (!strcmp(w[0], "net")) { static char big[16000]; size_t k = wifi_ask(w[1], w[2], w[3], big, sizeof big); explicit_bzero(b, sizeof b); if (send(wire, big, k, MSG_NOSIGNAL | MSG_DONTWAIT) < 0) {} return; }
  explicit_bzero(b, sizeof b); if (send(wire, a, strlen(a), MSG_NOSIGNAL | MSG_DONTWAIT) < 0) {}
}

static bool boot_flag(const char *word);
static pid_t start(bool text) {
  struct passwd *p = getpwnam(user); if (!p || !p->pw_uid) { say("user account is missing"); return -1; }
  sudo_rule(has_password()); // also follows a password changed with passwd
  if (wire >= 0) close(wire); wire = -1; int sv[2] = {-1, -1}; if (!text && socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, sv)) sv[0] = sv[1] = -1;
  bool secret = has_password(), hello = greet; pid_t pid = fork(); if (pid) { if (sv[1] >= 0) close(sv[1]); wire = sv[0]; greet = false; return pid; }
  keep_alive("0"); for (int i = 1; i < 32; i++) signal(i, SIG_DFL);
  sigset_t none; sigemptyset(&none); sigprocmask(SIG_SETMASK, &none, NULL);
  setsid(); int tty = open("/dev/tty1", O_RDWR); if (tty < 0) _exit(125);
  ioctl(tty, TIOCSCTTY, 1); if (fchown(tty, p->pw_uid, -1)) {} fchmod(tty, 0620);
  dup2(tty, 0);
  if (text) { dup2(tty, 1); dup2(tty, 2); if (tty > 2) close(tty); setenv("TERM", "linux", 1); if (secret) execl("/bin/login", "login", user, (char *)NULL); else execl("/bin/login", "login", "-f", user, (char *)NULL); _exit(127); }
  int log = open(LOG, O_WRONLY | O_CREAT | O_APPEND | O_NOFOLLOW, 0644); if (log < 0) log = open("/dev/null", O_WRONLY);
  dup2(log, 1); dup2(log, 2); if (log > 2) close(log); if (tty > 2) close(tty);
  int priv = sv[1] >= 0 ? fcntl(sv[1], F_DUPFD, 10) : -1;
  keep_alive("-600"); bool frames = boot_flag("wavy.frames"); become_user(p); setenv("WAVY_GREET", secret ? "password" : hello ? "open" : "", 1); if (priv >= 0) { char num[12]; snprintf(num, sizeof num, "%d", priv); setenv("WAVY_SESSION", num, 1); }
  if (frames) setenv("WAVY_FRAMES", "1", 1); // write frame times to the log
  execl("/system/bin/wavy", "wavy", "/system/desktop.wv", (char *)NULL); _exit(127);
}

static void power(const char *what) {
  say(what); pid_t p = fork(); if (p == 0) { setsid(); execl(!strcmp(what, "reboot") ? "/sbin/reboot" : "/sbin/poweroff", what, (char *)NULL); _exit(127); }
}

static int control(void) { // a pipe only the desktop user's group may write to
  struct passwd *p = getpwnam(user); if (!p) return -1;
  unlink(CTL); if (mkfifo(CTL, 0600)) return -1;
  if (chown(CTL, 0, p->pw_gid) || chmod(CTL, 0620)) { unlink(CTL); return -1; }
  return open(CTL, O_RDWR | O_NONBLOCK | O_CLOEXEC);
}

static bool boot_flag(const char *word) {
  char b[2048]; int fd = open("/proc/cmdline", O_RDONLY | O_CLOEXEC); if (fd < 0) return false; ssize_t n = read(fd, b, sizeof b - 1); close(fd); if (n < 0) return false; b[n] = 0;
  for (char *s = strtok(b, " \n"); s; s = strtok(NULL, " \n")) if (!strcmp(s, word)) return true;
  return false;
}

static void onchild(int s) { (void)s; }
// When memory is full, moving pages out needs a signal to every processor for each batch. In a virtual machine that is so
// slow that nothing answers for minutes. This small process sees it coming and ends the largest program instead. It keeps
// its files open and its own memory locked, because it has to work when there is nothing left to allocate.
static double number_after(int f, const char *key) { char b[4096]; ssize_t n = f < 0 ? -1 : pread(f, b, sizeof b - 1, 0); if (n <= 0) return -1; b[n] = 0; char *q = strstr(b, key); return q ? strtod(q + strlen(key), NULL) : -1; }
static double number_in(int pid, const char *name) { char p[64]; snprintf(p, sizeof p, "/proc/%d/%s", pid, name); int f = open(p, O_RDONLY | O_CLOEXEC); double v = number_after(f, ""); if (f >= 0) close(f); return v; }
static int largest(void) { // among the programs that may be ended, so neither the session nor the desktop
  DIR *d = opendir("/proc"); if (!d) return 0; struct dirent *e; int pid, found = 0; double most = 0, v;
  while ((e = readdir(d))) if ((pid = atoi(e->d_name)) > 1 && number_in(pid, "oom_score_adj") >= 0 && (v = number_in(pid, "oom_score")) > most) { most = v; found = pid; }
  closedir(d); return found;
}
static void watch_memory(void) {
  if (fork()) return;
  prctl(PR_SET_PDEATHSIG, SIGKILL); keep_alive("-1000"); setpriority(PRIO_PROCESS, 0, -20); mlockall(MCL_CURRENT | MCL_FUTURE);
  int mem = open("/proc/meminfo", O_RDONLY | O_CLOEXEC), wait = open("/proc/pressure/memory", O_RDONLY | O_CLOEXEC), pid = 0, low = 0, turn = 0; double total = number_after(mem, "MemTotal:"); if (total <= 0) _exit(0);
  for (;;) {
    double left = number_after(mem, "MemFree:") + number_after(mem, "Active(file):") + number_after(mem, "Inactive(file):");
    if (left > total * .2) { pid = low = 0; usleep(400000); continue; }
    if (!pid || turn++ % 5 == 0) pid = largest(); // known before it is needed
    low = left < 65536 + total * .015 || (left < total * .1 && number_after(wait, "full avg10=") > 20) ? low + 1 : 0;
    if (low >= 2 && pid) { kill(pid, SIGKILL); char m[64]; snprintf(m, sizeof m, "out of memory: ended program %d", pid); pid = low = 0; usleep(800000); say(m); }
    usleep(100000);
  }
}
int main(void) {
  struct sigaction sa = {.sa_handler = onchild}; sigaction(SIGCHLD, &sa, NULL); signal(SIGPIPE, SIG_IGN); signal(SIGHUP, SIG_IGN); signal(SIGINT, SIG_IGN);
  keep_alive("-900"); struct stat st; if (!stat(LOG, &st) && st.st_size > 1 << 20) rename(LOG, LOG ".old");
  watch_memory();
  int ctl = control(); bool text = boot_flag("wavy.text"); int quick = 0; char line[32]; size_t len = 0; bool longline = false;
  for (;;) {
    double began = now(); pid_t child = start(text); if (child < 0) { sleep(5); continue; }
    for (;;) {
      int status; pid_t p = waitpid(-1, &status, WNOHANG);
      if (p == child) { char m[80]; if (WIFSIGNALED(status)) snprintf(m, sizeof m, "session ended by signal %d", WTERMSIG(status)); else snprintf(m, sizeof m, "session ended with code %d", WEXITSTATUS(status)); say(m); break; }
      if (p > 0) { wifi_ended(p); continue; }
      static double looked; if (now() - looked > 2) { looked = now(); wifi_watch(); }
      struct pollfd f[2] = {{ctl, POLLIN, 0}, {wire, POLLIN, 0}}; poll(f, 2, 1000); if (wire >= 0 && f[1].revents) serve(); // the timeout also covers a child that ended just before the call
      char c; while (ctl >= 0 && read(ctl, &c, 1) == 1) {
        if (c != '\n') { if (len < sizeof line - 1) line[len++] = c; else len = sizeof line - 1, longline = true; continue; } // too long: ignored up to the end of the line
        if (!longline) { line[len] = 0; if (!strcmp(line, "poweroff") || !strcmp(line, "reboot")) power(line); }
        len = 0; longline = false;
      }
    }
    console_text();
    quick = !greet && now() - began < 8 ? quick + 1 : 0;
    if (quick >= 4 && !text) { say("the desktop keeps stopping, switching to the text console"); text = true; quick = 0; }
    usleep(quick ? 400000 : 50000);
  }
}
