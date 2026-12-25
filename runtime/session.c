// wavy-session: starts the desktop as the normal user on the first console, restarts it if it
// ever stops, and accepts two words ("poweroff", "reboot") from it. Runs as root, so it stays small.
#include <errno.h>
#include <fcntl.h>
#include <grp.h>
#include <linux/kd.h>
#include <poll.h>
#include <pwd.h>
#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>

#define CTL "/run/wavy.ctl"
#define LOG "/var/log/wavy.log"
static const char *user = "wavy";

static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec / 1e9; }
static void say(const char *s) { int fd = open(LOG, O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC | O_NOFOLLOW, 0644); if (fd < 0) return; dprintf(fd, "[%ld] %s\n", (long)time(NULL), s); close(fd); }

static void console_text(void) { // give the screen and keyboard back to the text console
  int fd = open("/dev/tty1", O_RDWR | O_CLOEXEC | O_NOCTTY); if (fd < 0) return;
  ioctl(fd, KDSKBMODE, K_UNICODE); ioctl(fd, KDSETMODE, KD_TEXT); close(fd);
}

static void become_user(const struct passwd *p) {
  if (initgroups(p->pw_name, p->pw_gid) || setgid(p->pw_gid) || setuid(p->pw_uid) || setuid(0) == 0) _exit(126);
  clearenv(); setenv("HOME", p->pw_dir, 1); setenv("USER", p->pw_name, 1); setenv("LOGNAME", p->pw_name, 1); setenv("SHELL", p->pw_shell, 1);
  setenv("PATH", "/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin", 1); setenv("LANG", "C.UTF-8", 1); setenv("EDITOR", "nano", 1);
  setenv("WAVY_LIB", "/system/lib", 1); setenv("WAVY_SYS", "/system", 1); setenv("WAVY_BIN", "/system/bin/wavy", 1);
  if (chdir(p->pw_dir) && chdir("/")) _exit(126);
}

static bool boot_flag(const char *word);
static pid_t start(bool text) {
  struct passwd *p = getpwnam(user); if (!p || !p->pw_uid) { say("user account is missing"); return -1; }
  pid_t pid = fork(); if (pid) return pid;
  for (int i = 1; i < 32; i++) signal(i, SIG_DFL);
  sigset_t none; sigemptyset(&none); sigprocmask(SIG_SETMASK, &none, NULL);
  setsid(); int tty = open("/dev/tty1", O_RDWR); if (tty < 0) _exit(125);
  ioctl(tty, TIOCSCTTY, 1); if (fchown(tty, p->pw_uid, -1)) {} fchmod(tty, 0620);
  dup2(tty, 0);
  if (text) { dup2(tty, 1); dup2(tty, 2); if (tty > 2) close(tty); setenv("TERM", "linux", 1); execl("/bin/login", "login", "-f", user, (char *)NULL); _exit(127); }
  int log = open(LOG, O_WRONLY | O_CREAT | O_APPEND | O_NOFOLLOW, 0644); if (log < 0) log = open("/dev/null", O_WRONLY);
  dup2(log, 1); dup2(log, 2); if (log > 2) close(log); if (tty > 2) close(tty);
  bool frames = boot_flag("wavy.frames"); become_user(p); if (frames) setenv("WAVY_FRAMES", "1", 1); // write frame times to the log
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
int main(void) {
  struct sigaction sa = {.sa_handler = onchild}; sigaction(SIGCHLD, &sa, NULL); signal(SIGPIPE, SIG_IGN); signal(SIGHUP, SIG_IGN); signal(SIGINT, SIG_IGN);
  struct stat st; if (!stat(LOG, &st) && st.st_size > 1 << 20) rename(LOG, LOG ".old");
  int ctl = control(); bool text = boot_flag("wavy.text"); int quick = 0; char line[32]; size_t len = 0; bool longline = false;
  for (;;) {
    double began = now(); pid_t child = start(text); if (child < 0) { sleep(5); continue; }
    for (;;) {
      int status; pid_t p = waitpid(-1, &status, WNOHANG);
      if (p == child) { char m[80]; if (WIFSIGNALED(status)) snprintf(m, sizeof m, "session ended by signal %d", WTERMSIG(status)); else snprintf(m, sizeof m, "session ended with code %d", WEXITSTATUS(status)); say(m); break; }
      if (p > 0) continue;
      struct pollfd f = {ctl, POLLIN, 0}; poll(&f, 1, 1000); // the timeout also covers a child that ended just before the call
      char c; while (ctl >= 0 && read(ctl, &c, 1) == 1) {
        if (c != '\n') { if (len < sizeof line - 1) line[len++] = c; else len = sizeof line - 1, longline = true; continue; } // too long: ignored up to the end of the line
        if (!longline) { line[len] = 0; if (!strcmp(line, "poweroff") || !strcmp(line, "reboot")) power(line); }
        len = 0; longline = false;
      }
    }
    console_text();
    quick = now() - began < 8 ? quick + 1 : 0;
    if (quick >= 4 && !text) { say("the desktop keeps stopping, switching to the text console"); text = true; quick = 0; }
    usleep(quick ? 400000 : 50000);
  }
}
