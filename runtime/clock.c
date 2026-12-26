// wavy-clock: lets a virtual machine use several processors without pauses. Runs once, as root, early at start.
//
// VirtualBox moves the timers of the whole machine from the thread of the last processor. With Hyper-V on the host that
// thread cannot be interrupted while the processor runs a program, so one busy program there stops every timer for
// seconds. While that processor sleeps deeply the timers of the others come late as well. The system therefore starts on
// one processor (maxcpus=1); here the others join, the last one is closed to programs, and a heartbeat wakes it lightly.
#include <errno.h>
#include <fcntl.h>
#include <sched.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/mount.h>
#include <sys/prctl.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define CPU "/sys/devices/system/cpu/"
#define GROUP "/sys/fs/cgroup"
#define BEAT 2000000 // nanoseconds

static bool put(const char *path, const char *text) {
  int f = open(path, O_WRONLY | O_CLOEXEC); if (f < 0) return false;
  ssize_t n = write(f, text, strlen(text)); close(f); return n == (ssize_t)strlen(text);
}
static int last_cpu(const char *path) { // the end of a list such as "0-3"
  char b[256]; int f = open(path, O_RDONLY | O_CLOEXEC); if (f < 0) return 0;
  ssize_t n = read(f, b, sizeof b - 1); close(f); if (n <= 0) return 0;
  b[n] = 0; char *p = b + strcspn(b, "\n"); *p = 0; while (p > b && p[-1] >= '0' && p[-1] <= '9') p--; return atoi(p);
}
static bool mounted(void) { char b[8]; int f = open(GROUP "/cgroup.procs", O_RDONLY | O_CLOEXEC); if (f < 0) return false; bool ok = read(f, b, sizeof b) >= 0; close(f); return ok; }

int main(void) {
  char p[96], num[16]; int last = last_cpu(CPU "present"); if (last < 1) return 0;
  bool one = last_cpu(CPU "online") == 0; // started with maxcpus=1
  // The last processor joins after the group is ready to take it, so nothing gets a chance to run there
  for (int i = 1; one && i < last; i++) { snprintf(p, sizeof p, CPU "cpu%d/online", i); put(p, "1"); }
  snprintf(num, sizeof num, "%d", last); snprintf(p, sizeof p, CPU "cpu%d/online", last);
  if (!mounted() && mount("cgroup2", GROUP, "cgroup2", MS_NOSUID | MS_NODEV | MS_NOEXEC, NULL)) return perror("wavy-clock: cgroup"), 1; // better one processor less than pauses
  mkdir(GROUP "/clock", 0755);
  if (!put(GROUP "/cgroup.subtree_control", "+cpuset")) return perror("wavy-clock: cpuset"), 1;
  if (one) put(p, "1");
  if (!put(GROUP "/clock/cpuset.cpus", num) || !put(GROUP "/clock/cpuset.cpus.partition", "isolated")) { perror("wavy-clock: partition"); if (one) put(p, "0"); return 1; }
  pid_t c = fork(); if (c) return c < 0;
  setsid(); if (chdir("/")) return 1;
  int n = open("/dev/null", O_RDWR); for (int i = 0; i < 3; i++) dup2(n, i); if (n > 2) close(n);
  snprintf(num, sizeof num, "%d", getpid()); if (!put(GROUP "/clock/cgroup.procs", num)) return 1;
  struct sched_param sp = {.sched_priority = 1}; sched_setscheduler(0, SCHED_FIFO, &sp); mlockall(MCL_CURRENT); prctl(PR_SET_TIMERSLACK, 1000);
  put("/proc/self/oom_score_adj", "-1000");
  for (struct timespec t = {0, BEAT};;) clock_nanosleep(CLOCK_MONOTONIC, 0, &t, NULL);
}
