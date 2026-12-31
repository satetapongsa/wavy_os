// Shares large drawing work between the processors. The caller always takes part, and pieces never overlap,
// so the picture is the same with any number of helpers.
#include "gfx.h"
#include <pthread.h>
#include <sched.h>
#include <signal.h>
#include <stdatomic.h>
#define MOST 3 // helpers; more do not make memory any faster
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER; static pthread_cond_t wake = PTHREAD_COND_INITIALIZER, rest = PTHREAD_COND_INITIALIZER;
static int helpers = -1, busy, count; static unsigned long turn; static atomic_int next; static void (*job)(int, void *); static void *with;

static void work(void) { int i; while ((i = atomic_fetch_add(&next, 1)) < count) job(i, with); }
static void *helper(void *a) {
  unsigned long seen = 0; pthread_mutex_lock(&lock);
  for (;;) { while (turn == seen) pthread_cond_wait(&wake, &lock); seen = turn; pthread_mutex_unlock(&lock); work(); pthread_mutex_lock(&lock); if (!--busy) pthread_cond_signal(&rest); }
  return a;
}
static void start(void) {
  cpu_set_t set; int n = sched_getaffinity(0, sizeof set, &set) ? 1 : CPU_COUNT(&set); const char *e = getenv("WAVY_THREADS"); if (e) n = atoi(e); // WAVY_THREADS=1 draws without helpers
  sigset_t all, old; sigfillset(&all); pthread_sigmask(SIG_SETMASK, &all, &old); helpers = 0; // signals belong to the main program
  for (int i = 1; i < n && i <= MOST; i++) { pthread_t t; if (pthread_create(&t, NULL, helper, NULL)) break; pthread_detach(t); helpers++; }
  pthread_sigmask(SIG_SETMASK, &old, NULL);
}
int pool_size(void) { if (helpers < 0) start(); return helpers + 1; }
void pool_run(int n, void (*f)(int, void *), void *arg) { // f(0) .. f(n - 1), in any order
  if (n < 2 || pool_size() < 2) { for (int i = 0; i < n; i++) f(i, arg); return; }
  pthread_mutex_lock(&lock); job = f; with = arg; count = n; atomic_store(&next, 0); busy = helpers; turn++; pthread_cond_broadcast(&wake); pthread_mutex_unlock(&lock);
  work(); pthread_mutex_lock(&lock); while (busy) pthread_cond_wait(&rest, &lock); pthread_mutex_unlock(&lock);
}
