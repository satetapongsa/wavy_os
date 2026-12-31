// wavy-rootview: lets the Files app look into folders that belong to the system. Files starts it through sudo, which asks
// for the password of the user. It can only list folders and read ordinary files; it never writes, deletes or runs anything.
// Requests end in a zero byte: "L/path" lists, "R/path" reads. Answers: "ok LENGTH\n" and the data, or "no REASON\n".
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#define MOST (8u << 20)
static char *out; static size_t used, room;
static void put(const void *p, size_t n) { if (used + n > room) { room = (used + n) * 2; out = realloc(out, room); if (!out) exit(1); } memcpy(out + used, p, n); used += n; }
static void no(int e) { printf("no %s\n", strerror(e)); fflush(stdout); }
static void ok(void) { printf("ok %zu\n", used); fwrite(out, 1, used, stdout); fflush(stdout); }
static void list(const char *path) { // kind, size, time and mode of each entry, then its name
  DIR *d = opendir(path); if (!d) { no(errno); return; }
  struct dirent *e; char b[128]; used = 0;
  while ((e = readdir(d))) { struct stat s, t; if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..") || fstatat(dirfd(d), e->d_name, &s, AT_SYMLINK_NOFOLLOW)) continue;
    int link = S_ISLNK(s.st_mode); if (link && !fstatat(dirfd(d), e->d_name, &t, 0)) s = t;
    int n = snprintf(b, sizeof b, "%c%c\t%lld\t%lld\t%u\t", S_ISDIR(s.st_mode) ? 'd' : 'f', link ? 'l' : '-', (long long)s.st_size, (long long)s.st_mtime, (unsigned)(s.st_mode & 07777));
    put(b, (size_t)n); put(e->d_name, strlen(e->d_name) + 1); if (used > MOST) break; }
  closedir(d); ok();
}
static void show(const char *path) {
  int f = open(path, O_RDONLY | O_NONBLOCK | O_NOCTTY | O_CLOEXEC); struct stat s; if (f < 0) { no(errno); return; }
  if (fstat(f, &s) || !S_ISREG(s.st_mode)) { close(f); no(S_ISDIR(s.st_mode) ? EISDIR : EINVAL); return; } // no devices or pipes
  char b[65536]; ssize_t n; used = 0; while ((n = read(f, b, sizeof b)) > 0) { put(b, (size_t)n); if (used > MOST) { close(f); no(EFBIG); return; } }
  int e = errno; close(f); if (n < 0) no(e); else ok();
}
int main(void) {
  static char q[PATH_MAX + 2]; size_t n = 0; int c, over = 0; printf("ready\n"); fflush(stdout);
  while ((c = getchar()) != EOF) {
    if (c) { if (n < sizeof q - 1) q[n++] = (char)c; else over = 1; continue; }
    q[n] = 0; if (over) no(ENAMETOOLONG); else if (n < 2 || q[1] != '/') no(EINVAL); else if (*q == 'L') list(q + 1); else if (*q == 'R') show(q + 1); else no(EINVAL);
    n = 0; over = 0;
  }
  return 0;
}
