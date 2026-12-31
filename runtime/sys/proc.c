// Programs, terminals, machine information and power.
#include "term.h"
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netdb.h>
#include <fcntl.h>
#include <poll.h>
#include <pty.h>
#include <signal.h>
#include <sys/prctl.h>
#include <sys/socket.h>
#include <sys/sysinfo.h>
#include <sys/utsname.h>
#include <sys/wait.h>
#include <termios.h>
#include <unistd.h>
#define FN(name) static Value name(int argc, Value *args)

typedef struct Proc { int pid, fd, in; char *buf; size_t n, cap, limit; bool eof, dead; int code; struct Proc *next; } Proc;
static int orphans[256], norphans; // closed programs that still have to be collected
static void leave(int pid) { if (norphans < 256) orphans[norphans++] = pid; }
void sys_reap(void) { for (int i = 0; i < norphans; i++) if (waitpid(orphans[i], NULL, WNOHANG)) orphans[i--] = orphans[--norphans]; }
static Proc *procs; static Term *terms[64]; static int nterms; static int sargc; static char **sargv;
static void proc_free(void *x) { Proc *p = x, **q = &procs; while (*q && *q != p) q = &(*q)->next; if (*q) *q = p->next; if (p->fd >= 0) close(p->fd); if (p->in >= 0) close(p->in); if (!p->dead && p->pid > 0) { kill(-p->pid, SIGKILL); leave(p->pid); } free(p->buf); free(p); }
static HandleKind K_PROC = {.name = "process", .free = proc_free};
static int session = -1; // private line to the root part of the session: signing in and passwords
int sys_pollfds(struct pollfd *p, int max) { int n = 0; if (session >= 0 && max) p[n++] = (struct pollfd){session, POLLIN, 0}; for (Proc *q = procs; q && n < max; q = q->next) if (q->fd >= 0) p[n++] = (struct pollfd){q->fd, POLLIN, 0}; for (int i = 0; i < nterms && n < max; i++) if (terms[i]->fd >= 0) p[n++] = (struct pollfd){terms[i]->fd, terms[i]->nout ? POLLIN | POLLOUT : POLLIN, 0}; return n; }
// Programs are always started from an argument list, never through a shell.
static char **argvof(Value v) { if (!IS_LIST(v) || !AS_LIST(v)->count) { wv_error("ต้องระบุคำสั่งเป็นรายการ (command must be a list of strings)"); return NULL; } ObjList *l = AS_LIST(v); char **a = calloc(l->count + 1, sizeof *a); if (!a) abort(); for (int i = 0; i < l->count; i++) { if (!IS_STR(l->v[i])) { free(a); wv_error("command must be a list of strings"); return NULL; } a[i] = AS_CSTR(l->v[i]); } return a; }
// When memory runs out the system ends a program, not the desktop with everybody's windows
static void ordinary(void) { int f = open("/proc/self/oom_score_adj", O_WRONLY | O_CLOEXEC); if (f >= 0) { if (write(f, "0", 1)) {} close(f); } }
static void childinit(const char *cwd) { ordinary(); for (int i = 1; i < 32; i++) signal(i, SIG_DFL); sigset_t s; sigemptyset(&s); sigprocmask(SIG_SETMASK, &s, NULL); if (cwd && chdir(cwd)) {} }
FN(p_spawn) { // spawn([program, args...], cwd?)
  const char *cwd = NULL; if (argc > 1 && !IS_NULL(args[1])) { STR(1, c); cwd = c->s; } char **a = argvof(args[0]); if (!a) return V_NULL; int o[2], in[2]; if (pipe2(o, O_CLOEXEC)) { free(a); return wv_error("pipe: %s", strerror(errno)); } if (pipe2(in, O_CLOEXEC)) { close(o[0]); close(o[1]); free(a); return wv_error("pipe: %s", strerror(errno)); }
  int pid = fork(); if (pid == 0) { setpgid(0, 0); childinit(cwd); prctl(PR_SET_PDEATHSIG, SIGKILL); dup2(in[0], 0); dup2(o[1], 1); dup2(o[1], 2); execvp(a[0], a); fprintf(stderr, "%s: %s\n", a[0], strerror(errno)); _exit(127); }
  free(a); close(o[1]); close(in[0]); if (pid < 0) { close(o[0]); close(in[1]); return wv_error("fork: %s", strerror(errno)); }
  setpgid(pid, pid); fcntl(o[0], F_SETFL, O_NONBLOCK); fcntl(in[1], F_SETFL, O_NONBLOCK); Proc *p = calloc(1, sizeof *p); if (!p) abort(); p->pid = pid; p->fd = o[0]; p->in = in[1]; p->limit = 16 << 20; p->next = procs; procs = p; return wv_handle(&K_PROC, p);
}
#define PROC Proc *p = ((ObjHandle *)AS_OBJ(args[-1]))->ptr
static void pump(Proc *p) {
  while (p->fd >= 0) { if (p->n + 65536 > p->cap) { p->cap = p->cap ? p->cap * 2 : 131072; p->buf = realloc(p->buf, p->cap); if (!p->buf) abort(); } ssize_t r = read(p->fd, p->buf + p->n, 65536); if (r > 0) { p->n += r; if (p->n > p->limit) { kill(-p->pid, SIGKILL); close(p->fd); p->fd = -1; } } else if (r < 0 && (errno == EAGAIN || errno == EINTR)) break; else { close(p->fd); p->fd = -1; } }
  int st, r = 0; if (p->dead) return;
  for (int i = 0; i < 25 && !(r = waitpid(p->pid, &st, WNOHANG)) && p->fd < 0; i++) usleep(200); // output has ended, so it is about to exit
  if (r == p->pid) { p->dead = true; p->code = WIFEXITED(st) ? WEXITSTATUS(st) : 128 + WTERMSIG(st); }
}
void sys_collect(const struct pollfd *f, int n) { // keep the output of programs until it is asked for: a pipe nobody reads would wake the desktop without end
  for (int i = 0; i < n; i++) if (f[i].revents) for (Proc *q = procs; q; q = q->next) if (q->fd == f[i].fd) { pump(q); break; }
}
FN(p_read) { PROC; pump(p); Value v = V_OBJ(wv_str(p->buf ? p->buf : "", (int)p->n)); p->n = 0; return v; } // output so far, then forget it
FN(p_done) { PROC; pump(p); return V_BOOL(p->dead && p->fd < 0); }
FN(p_code) { PROC; return p->dead ? V_NUM(p->code) : V_NULL; }
FN(p_kill) { PROC; if (!p->dead) kill(-p->pid, SIGKILL); return V_NULL; }
FN(p_write) { PROC; STR(0, s); if (p->in < 0) return V_FALSE; int at = 0; // a program that does not read may hold us up for a moment, not for ever
  for (int i = 0; at < s->len; ) { ssize_t r = write(p->in, s->s + at, s->len - at); if (r > 0) { at += (int)r; continue; } if (errno == EINTR) continue; if (errno != EAGAIN || i++ == 10) break; struct pollfd f = {p->in, POLLOUT, 0}; poll(&f, 1, 20); }
  return V_BOOL(at == s->len); }
FN(p_close) { PROC; if (p->in >= 0) close(p->in); p->in = -1; return V_NULL; }

// ---- terminals
FN(p_term) { // terminal(cols, rows, [program, args...], cwd?)
  INT(0, c); INT(1, r); if (c < 2 || r < 2 || c > 500 || r > 300) return wv_error("terminal size out of range"); const char *cwd = NULL; if (argc > 3 && !IS_NULL(args[3])) { STR(3, d); cwd = d->s; } if (nterms == 64) return wv_error("too many terminals"); char **a = argvof(args[2]); if (!a) return V_NULL;
  int fd; struct winsize w = {r, c, 0, 0}; int pid = forkpty(&fd, NULL, NULL, &w); if (pid == 0) { childinit(cwd); setenv("TERM", "xterm-256color", 1); setenv("COLORTERM", "truecolor", 1); execvp(a[0], a); fprintf(stderr, "%s: %s\n", a[0], strerror(errno)); _exit(127); }
  free(a); if (pid < 0) return wv_error("forkpty: %s", strerror(errno)); fcntl(fd, F_SETFL, O_NONBLOCK); fcntl(fd, F_SETFD, FD_CLOEXEC); Term *t = term_new(c, r); t->fd = fd; t->pid = pid; terms[nterms++] = t; return wv_handle(&K_TERM, t);
}
static void forget(Term *t) { for (int i = 0; i < nterms; i++) if (terms[i] == t) { terms[i] = terms[--nterms]; return; } }
static void term_gone(void *p) { Term *t = p; forget(t); if (!t->dead) leave(t->pid); term_free(p); }
#define TERM Term *t = ((ObjHandle *)AS_OBJ(args[-1]))->ptr
FN(t_pump) { // feed program output to the screen; true when something changed
  TERM; char b[16384]; bool ch = false; int total = 0; if (t->dead) return V_FALSE;
  while (t->fd >= 0 && total < 1 << 20) { ssize_t r = read(t->fd, b, sizeof b); if (r > 0) { term_feed(t, b, (int)r); ch = true; total += r; } else if (r < 0 && (errno == EAGAIN || errno == EINTR)) break; else { close(t->fd); t->fd = -1; ch = true; } }
  if (t->nreply) { term_send(t, t->reply, t->nreply); t->nreply = 0; }
  term_flush(t);
  if (t->fd < 0) { int st = 0; if (waitpid(t->pid, &st, WNOHANG) != t->pid) leave(t->pid); t->dead = true; t->code = WIFEXITED(st) ? WEXITSTATUS(st) : 1; forget(t); }
  return V_BOOL(ch);
}
FN(t_send) { TERM; STR(0, s); if (t->fd < 0) return V_FALSE; t->view = 0; t->selon = false; return V_BOOL(term_send(t, s->s, s->len)); }
FN(t_close) { TERM; if (t->fd >= 0) { close(t->fd); t->fd = -1; kill(-t->pid, SIGHUP); kill(-t->pid, SIGCONT); leave(t->pid); t->dead = true; forget(t); } return V_NULL; }

// ---- machine
static double field(const char *text, const char *key) { const char *p = strstr(text, key); return p ? strtod(p + strlen(key), NULL) : 0; }
FN(m_stats) { // cpu counters, memory in bytes, uptime
  ObjMap *m = wv_map(); size_t n; char *b = wv_readfile("/proc/stat", &n, 1 << 20); if (b) { double v[8] = {0}; sscanf(b, "cpu %lf %lf %lf %lf %lf %lf %lf %lf", v, v + 1, v + 2, v + 3, v + 4, v + 5, v + 6, v + 7); double all = 0; for (int i = 0; i < 8; i++) all += v[i]; wv_set(m, "cpu_total", V_NUM(all)); wv_set(m, "cpu_idle", V_NUM(v[3] + v[4])); free(b); }
  if ((b = wv_readfile("/proc/meminfo", &n, 1 << 20))) { wv_set(m, "mem_total", V_NUM(field(b, "MemTotal:") * 1024)); wv_set(m, "mem_free", V_NUM(field(b, "MemAvailable:") * 1024)); free(b); }
  if ((b = wv_readfile("/proc/uptime", &n, 4096))) { wv_set(m, "uptime", V_NUM(strtod(b, NULL))); free(b); }
  if ((b = wv_readfile("/proc/net/dev", &n, 1 << 20))) { double rx = 0, tx = 0; char *sv, *l = strtok_r(b, "\n", &sv); while (l) { char *c = strchr(l, ':'); if (c && !strstr(l, "lo:")) { double a[9] = {0}; sscanf(c + 1, "%lf %lf %lf %lf %lf %lf %lf %lf %lf", a, a + 1, a + 2, a + 3, a + 4, a + 5, a + 6, a + 7, a + 8); rx += a[0]; tx += a[8]; } l = strtok_r(NULL, "\n", &sv); } wv_set(m, "net_rx", V_NUM(rx)); wv_set(m, "net_tx", V_NUM(tx)); free(b); }
  return V_OBJ(m);
}
FN(m_net) { // address of the first connected network card, and what kinds of card there are
  ObjMap *m = wv_map(); DIR *d = opendir("/sys/class/net"); struct dirent *e; char p[320]; ObjList *cards = wv_list(); wv_set(m, "cards", V_OBJ(cards));
  while (d && (e = readdir(d))) { if (e->d_name[0] == '.') continue; snprintf(p, sizeof p, "/sys/class/net/%s/phy80211", e->d_name); bool air = !access(p, F_OK); snprintf(p, sizeof p, "/sys/class/net/%s/device", e->d_name); if (!air && access(p, F_OK)) continue; size_t k; snprintf(p, sizeof p, "/sys/class/net/%s/carrier", e->d_name); char *b = wv_readfile(p, &k, 64); ObjMap *q = wv_map(); wv_push_item(cards, V_OBJ(q)); wv_set(q, "name", wv_cstr(e->d_name)); wv_set(q, "wifi", V_BOOL(air)); wv_set(q, "link", V_BOOL(b && b[0] == '1')); wv_set(q, "ip", wv_cstr("")); free(b); }
  if (d) closedir(d); wv_set(m, "up", V_FALSE); wv_set(m, "ip", wv_cstr("")); struct ifaddrs *l; if (getifaddrs(&l)) return V_OBJ(m);
  for (struct ifaddrs *a = l; a; a = a->ifa_next) { if (!a->ifa_addr || a->ifa_addr->sa_family != AF_INET || a->ifa_flags & IFF_LOOPBACK || !(a->ifa_flags & IFF_RUNNING) || !strncmp(a->ifa_name, "docker", 6) || !strncmp(a->ifa_name, "br-", 3) || !strncmp(a->ifa_name, "veth", 4)) continue; char h[64]; if (getnameinfo(a->ifa_addr, sizeof(struct sockaddr_in), h, sizeof h, NULL, 0, NI_NUMERICHOST)) continue; for (int i = 0; i < cards->count; i++) { Value nm; ObjMap *q = AS_MAP(cards->v[i]); if (wv_map_get(q, wv_cstr("name"), &nm) && !strcmp(AS_CSTR(nm), a->ifa_name)) wv_set(q, "ip", wv_cstr(h)); }
    Value was; if (wv_map_get(m, wv_cstr("up"), &was) && !IS_FALSEY(was)) continue; wv_set(m, "up", V_TRUE); wv_set(m, "ip", wv_cstr(h)); wv_set(m, "name", wv_cstr(a->ifa_name)); }
  freeifaddrs(l); return V_OBJ(m);
}
FN(m_procs) {
  ObjList *l = wv_list(); DIR *d = opendir("/proc"); if (!d) return V_OBJ(l); struct dirent *e; long pg = sysconf(_SC_PAGESIZE);
  while ((e = readdir(d))) { if (!isdigit((uint8_t)e->d_name[0])) continue; char p[300]; size_t n; snprintf(p, sizeof p, "/proc/%s/stat", e->d_name); char *b = wv_readfile(p, &n, 8192); if (!b) continue; char *o = strchr(b, '('), *c = strrchr(b, ')'); if (o && c) { unsigned long ut = 0, st = 0; long rss = 0; char state = '?'; sscanf(c + 2, "%c %*d %*d %*d %*d %*d %*u %*u %*u %*u %*u %lu %lu %*d %*d %*d %*d %*d %*d %*u %*u %ld", &state, &ut, &st, &rss); if (rss > 0) { ObjMap *m = wv_map(); wv_set(m, "pid", V_NUM(atoi(e->d_name))); wv_set(m, "name", V_OBJ(wv_str(o + 1, (int)(c - o - 1)))); wv_set(m, "ticks", V_NUM(ut + st)); wv_set(m, "mem", V_NUM((double)rss * pg)); wv_set(m, "state", V_OBJ(wv_str(&state, 1))); wv_push_item(l, V_OBJ(m)); } } free(b); }
  closedir(d); return V_OBJ(l);
}
FN(m_info) { ObjMap *m = wv_map(); struct utsname u; if (!uname(&u)) { wv_set(m, "kernel", wv_cstr(u.release)); wv_set(m, "host", wv_cstr(u.nodename)); wv_set(m, "arch", wv_cstr(u.machine)); } wv_set(m, "cores", V_NUM(sysconf(_SC_NPROCESSORS_ONLN))); size_t n; char *b = wv_readfile("/proc/cpuinfo", &n, 4 << 20); if (b) { char *p = strstr(b, "model name"); if (p && (p = strchr(p, ':'))) { p += 2; wv_set(m, "cpu", V_OBJ(wv_str(p, (int)strcspn(p, "\n")))); } free(b); } return V_OBJ(m); }
FN(m_kill) { INT(0, pid); if (pid <= 1) return V_FALSE; return V_BOOL(!kill(pid, SIGTERM)); }
FN(m_env) { STR(0, k); const char *v = getenv(k->s); return v ? wv_cstr(v) : V_NULL; }
FN(m_ctl) { // ask init to do something privileged; init accepts only a few fixed words
  STR(0, c); int fd = open("/run/wavy.ctl", O_WRONLY | O_NONBLOCK | O_CLOEXEC); if (fd < 0) return V_FALSE; ssize_t r = write(fd, c->s, c->len); if (write(fd, "\n", 1)) {} close(fd); return V_BOOL(r == c->len);
}
FN(m_ask) { // ask([word, ...]): send a request to the session; the words are joined by zero bytes
  if (!IS_LIST(args[0])) return wv_error("ask needs a list"); ObjList *l = AS_LIST(args[0]); char b[512]; size_t n = 0; if (session < 0) return V_FALSE;
  for (int i = 0; i < l->count; i++) { if (!IS_STR(l->v[i])) return wv_error("ask needs a list of strings"); ObjString *s = AS_STR(l->v[i]); if (n + s->len + 1 > sizeof b || memchr(s->s, 0, s->len)) { explicit_bzero(b, sizeof b); return V_FALSE; } memcpy(b + n, s->s, s->len); n += s->len; b[n++] = 0; }
  ssize_t r = send(session, b, n, MSG_NOSIGNAL | MSG_DONTWAIT); explicit_bzero(b, sizeof b); return V_BOOL(r == (ssize_t)n);
}
FN(m_answer) { static char b[16001]; if (session < 0) return V_NULL; ssize_t n = recv(session, b, sizeof b - 1, MSG_DONTWAIT); if (n == 0) { close(session); session = -1; } if (n <= 0) return V_NULL; b[n] = 0; Value v = wv_cstr(b); explicit_bzero(b, (size_t)n); return v; }
FN(m_args) { ObjList *l = wv_list(); for (int i = 2; i < sargc; i++) wv_push_item(l, wv_cstr(sargv[i])); return V_OBJ(l); }
FN(m_exit) { double c = 0; if (argc && !arg_num(args, 0, &c)) return V_NULL; exit((int)c); }
FN(m_stop) { INT(0, pid); return V_BOOL(!kill(pid, 0)); }
void platform_open(void);
void sys_open(int argc, char **argv) {
  sargc = argc; sargv = argv; platform_open(); term_open(); K_TERM.free = term_gone; signal(SIGPIPE, SIG_IGN); ObjMap *m = wv_module("sys");
  wv_def(m, "spawn", p_spawn, 1, 2); wv_def(m, "terminal", p_term, 3, 4); wv_def(m, "stats", m_stats, 0, 0); wv_def(m, "processes", m_procs, 0, 0); wv_def(m, "info", m_info, 0, 0); wv_def(m, "net", m_net, 0, 0); wv_def(m, "kill", m_kill, 1, 1); wv_def(m, "running", m_stop, 1, 1); wv_def(m, "env", m_env, 1, 1); wv_def(m, "control", m_ctl, 1, 1); wv_def(m, "args", m_args, 0, 0); wv_def(m, "ask", m_ask, 1, 1); wv_def(m, "answer", m_answer, 0, 0);
  const char *sf = getenv("WAVY_SESSION"); if (sf) { int fd = atoi(sf), type; socklen_t tl = sizeof type; if (fd > 2 && !getsockopt(fd, SOL_SOCKET, SO_TYPE, &type, &tl) && !fcntl(fd, F_SETFD, FD_CLOEXEC)) session = fd; unsetenv("WAVY_SESSION"); }
  wv_def(m, "exit", m_exit, 0, 1);
  wv_method(&K_PROC, "read", p_read, 0, 0); wv_method(&K_PROC, "done", p_done, 0, 0); wv_method(&K_PROC, "code", p_code, 0, 0); wv_method(&K_PROC, "kill", p_kill, 0, 0); wv_method(&K_PROC, "write", p_write, 1, 1); wv_method(&K_PROC, "close", p_close, 0, 0);
  wv_method(&K_TERM, "update", t_pump, 0, 0); wv_method(&K_TERM, "send", t_send, 1, 1); wv_method(&K_TERM, "close", t_close, 0, 0);
}
