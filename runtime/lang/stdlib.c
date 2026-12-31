// Built-in functions: text, lists, maps, math, time, json and files.
#include "wavy.h"
#include <pwd.h>
#include <grp.h>
#include <fcntl.h>
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <math.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <time.h>
#include <unistd.h>

bool arg_num(Value *a, int i, double *o) { if (IS_NUM(a[i])) { *o = AS_NUM(a[i]); return true; } wv_error("ค่าที่ %d ต้องเป็นตัวเลข ไม่ใช่ %s (argument %d must be a number)", i + 1, wv_typename(a[i]), i + 1); return false; }
bool arg_int(Value *a, int i, int *o) { double d; if (!arg_num(a, i, &d)) return false; *o = d >= 2147483647.0 ? 2147483647 : d <= -2147483647.0 ? -2147483647 : d == d ? (int)d : 0; return true; }
bool arg_str(Value *a, int i, ObjString **o) { if (IS_STR(a[i])) { *o = AS_STR(a[i]); return true; } wv_error("ค่าที่ %d ต้องเป็นข้อความ ไม่ใช่ %s (argument %d must be a string)", i + 1, wv_typename(a[i]), i + 1); return false; }
#define FN(name) static Value name(int argc, Value *args)
#define UNUSED (void)argc, (void)args
#define RETSTR(s, n) return V_OBJ(wv_str(s, n))
#define SELF_S ObjString *me = AS_STR(args[-1])
#define SELF_L ObjList *me = AS_LIST(args[-1])
#define SELF_M ObjMap *me = AS_MAP(args[-1])

typedef struct { char *s; size_t n, cap; } SB;
static void sbput(SB *b, const char *s, size_t n) { if (b->n + n + 1 > b->cap) { b->cap = (b->n + n + 1) * 2; b->s = realloc(b->s, b->cap); if (!b->s) abort(); } memcpy(b->s + b->n, s, n); b->n += n; }
static Value sbdone(SB *b) { Value v = V_OBJ(wv_str(b->s ? b->s : "", (int)b->n)); free(b->s); return v; }

// ---- general
FN(b_print) { for (int i = 0; i < argc; i++) { Value s = wv_tostr(args[i]); if (i) putchar(' '); fwrite(AS_CSTR(s), 1, AS_STR(s)->len, stdout); } putchar('\n'); fflush(stdout); return V_NULL; }
FN(b_input) { if (argc) { Value s = wv_tostr(args[0]); fwrite(AS_CSTR(s), 1, AS_STR(s)->len, stdout); fflush(stdout); } char b[4096]; if (!fgets(b, sizeof b, stdin)) return V_NULL; RETSTR(b, (int)strcspn(b, "\r\n")); }
FN(b_len) { UNUSED; Value v = args[0]; if (IS_STR(v)) return V_NUM(str_ulen(AS_STR(v))); if (IS_LIST(v)) return V_NUM(AS_LIST(v)->count); if (IS_MAP(v)) return V_NUM(AS_MAP(v)->count); return wv_error("%s ไม่มีความยาว (has no length)", wv_typename(v)); }
FN(b_str) { UNUSED; return wv_tostr(args[0]); }
FN(b_num) { UNUSED; if (IS_NUM(args[0])) return args[0]; if (IS_BOOL(args[0])) return V_NUM(args[0] == V_TRUE); if (!IS_STR(args[0])) return V_NULL; const char *s = AS_CSTR(args[0]); while (isspace((uint8_t)*s)) s++; if (!*s) return V_NULL; char *e; double d = strtod(s, &e); while (isspace((uint8_t)*e)) e++; return *e || d != d ? V_NULL : V_NUM(d); }
FN(b_int) { UNUSED; NUM(0, d); return V_NUM(trunc(d)); }
FN(b_typeof) { UNUSED; return wv_cstr(wv_typename(args[0])); }
FN(b_chr) { UNUSED; INT(0, c); char o[4]; RETSTR(o, utf8_encode((uint32_t)c, o)); }
FN(b_ord) { UNUSED; STR(0, s); uint32_t c; utf8_decode(s->s, s->len, &c); return V_NUM(c); }
FN(b_abs) { UNUSED; NUM(0, a); return V_NUM(fabs(a)); }
FN(b_floor) { UNUSED; NUM(0, a); return V_NUM(floor(a)); }
FN(b_ceil) { UNUSED; NUM(0, a); return V_NUM(ceil(a)); }
FN(b_round) { UNUSED; NUM(0, a); OPTNUM(1, p, 0); double m = pow(10, p); return V_NUM(floor(a * m + 0.5) / m); }
FN(b_min) { NUM(0, r); for (int i = 1; i < argc; i++) { NUM(i, x); if (x < r) r = x; } return V_NUM(r); }
FN(b_max) { NUM(0, r); for (int i = 1; i < argc; i++) { NUM(i, x); if (x > r) r = x; } return V_NUM(r); }
FN(b_clamp) { UNUSED; NUM(0, x); NUM(1, a); NUM(2, b); return V_NUM(x < a ? a : x > b ? b : x); }
FN(b_gc) { UNUSED; return V_NUM((double)wv_bytes); }
// guard(ms, fn): run fn; returns {ok, value} or {ok: false, error, trace}. Stops it after ms.
FN(b_guard) {
  UNUSED; NUM(0, ms); double old = vm.deadline; vm.deadline = ms > 0 ? wv_now() + ms / 1000 : 0; vm.ticks = 0;
  Value r = V_NULL; bool ok = wv_call(args[1], 0, NULL, &r); vm.deadline = old;
  ObjMap *m = wv_map(); wv_set(m, "ok", V_BOOL(ok));
  if (ok) wv_set(m, "value", r); else { wv_set(m, "error", wv_tostr(vm.error)); wv_set(m, "trace", wv_cstr(vm.trace)); vm.failed = vm.fatal = false; vm.error = V_NULL; }
  return V_OBJ(m);
}
// eval(source, name): compile and run a program, returning its module
FN(b_eval) { UNUSED; STR(0, s); STR(1, n); Value m; if (!wv_run_source(s->s, n->s, &m)) return V_NULL; return m; }

// ---- math
#define M1(n, e) FN(n) { UNUSED; NUM(0, x); return V_NUM(e); }
M1(m_sin, sin(x)) M1(m_cos, cos(x)) M1(m_tan, tan(x)) M1(m_asin, asin(x)) M1(m_acos, acos(x)) M1(m_atan, atan(x)) M1(m_sqrt, sqrt(x)) M1(m_exp, exp(x)) M1(m_log, log(x)) M1(m_log10, log10(x)) M1(m_log2, log2(x))
FN(m_atan2) { UNUSED; NUM(0, y); NUM(1, x); return V_NUM(atan2(y, x)); }
FN(m_pow) { UNUSED; NUM(0, y); NUM(1, x); return V_NUM(pow(y, x)); }
static uint64_t rng = 88172645463325252ull;
static double rnd(void) { rng ^= rng << 13; rng ^= rng >> 7; rng ^= rng << 17; return (rng >> 11) / 9007199254740992.0; }
FN(m_random) { if (argc == 0) return V_NUM(rnd()); NUM(0, a); if (argc == 1) return V_NUM(floor(rnd() * a)); NUM(1, b); return V_NUM(a + floor(rnd() * (b - a))); }
FN(m_seed) { UNUSED; NUM(0, a); rng = (uint64_t)(int64_t)a * 2654435761u + 88172645463325252ull; if (!rng) rng = 1; return V_NULL; }

// ---- strings
FN(s_len) { UNUSED; SELF_S; return V_NUM(str_ulen(me)); }
FN(s_bytes) { UNUSED; SELF_S; return V_NUM(me->len); }
static int clampi(double d, int n) { if (d < 0) d += n; return d < 0 || d != d ? 0 : d > n ? n : (int)d; }
FN(s_sub) { SELF_S; int n = str_ulen(me); NUM(0, a); OPTNUM(1, b, n); int i = clampi(a, n), j = clampi(b, n); if (j <= i) RETSTR("", 0); if (n == me->len) RETSTR(me->s + i, j - i); int x = utf8_off(me->s, me->len, i), y = x + utf8_off(me->s + x, me->len - x, j - i); RETSTR(me->s + x, y - x); }
FN(s_bsub) { SELF_S; int n = me->len; NUM(0, a); OPTNUM(1, b, n); int i = clampi(a, n), j = clampi(b, n); if (j <= i) RETSTR("", 0); RETSTR(me->s + i, j - i); }
FN(s_byte) { UNUSED; SELF_S; INT(0, i); return V_NUM(i >= 0 && i < me->len ? (uint8_t)me->s[i] : -1); }
FN(s_bfind) { SELF_S; STR(0, p); OPTNUM(1, from, 0); int i = clampi(from, me->len); char *r = memmem(me->s + i, me->len - i, p->s, p->len); return V_NUM(r ? r - me->s : -1); }
FN(s_find) { SELF_S; STR(0, p); OPTNUM(1, from, 0); int i = clampi(from, str_ulen(me)); if (me->ulen != me->len) i = utf8_off(me->s, me->len, i); char *r = memmem(me->s + i, me->len - i, p->s, p->len); return V_NUM(!r ? -1 : me->ulen == me->len ? r - me->s : utf8_len(me->s, (int)(r - me->s))); }
FN(s_rfind) { UNUSED; SELF_S; STR(0, p); for (int i = me->len - p->len; i >= 0; i--) if (!memcmp(me->s + i, p->s, p->len)) return V_NUM(utf8_len(me->s, i)); return V_NUM(-1); }
FN(s_has) { UNUSED; SELF_S; STR(0, p); return V_BOOL(memmem(me->s, me->len, p->s, p->len)); }
FN(s_starts) { UNUSED; SELF_S; STR(0, p); return V_BOOL(me->len >= p->len && !memcmp(me->s, p->s, p->len)); }
FN(s_ends) { UNUSED; SELF_S; STR(0, p); return V_BOOL(me->len >= p->len && !memcmp(me->s + me->len - p->len, p->s, p->len)); }
FN(s_split) {
  SELF_S; ObjList *l = wv_list();
  if (argc == 0) { int i = 0; while (i < me->len) { while (i < me->len && isspace((uint8_t)me->s[i])) i++; int j = i; while (j < me->len && !isspace((uint8_t)me->s[j])) j++; if (j > i) wv_push_item(l, V_OBJ(wv_str(me->s + i, j - i))); i = j; } return V_OBJ(l); }
  STR(0, p); if (!p->len) return wv_error("split needs a separator"); int i = 0;
  for (;;) { char *r = memmem(me->s + i, me->len - i, p->s, p->len); if (!r) break; wv_push_item(l, V_OBJ(wv_str(me->s + i, (int)(r - me->s) - i))); i = (int)(r - me->s) + p->len; }
  wv_push_item(l, V_OBJ(wv_str(me->s + i, me->len - i))); return V_OBJ(l);
}
FN(s_chars) { UNUSED; SELF_S; ObjList *l = wv_list(); uint32_t c; for (int i = 0; i < me->len;) { int n = utf8_decode(me->s + i, me->len - i, &c); wv_push_item(l, V_OBJ(wv_str(me->s + i, n))); i += n; } return V_OBJ(l); }
FN(s_code) { SELF_S; OPTNUM(0, i, 0); int o = utf8_off(me->s, me->len, (int)i); if (i < 0 || o >= me->len) return V_NUM(-1); uint32_t c; utf8_decode(me->s + o, me->len - o, &c); return V_NUM(c); }
FN(s_trim) { UNUSED; SELF_S; int i = 0, j = me->len; while (i < j && isspace((uint8_t)me->s[i])) i++; while (j > i && isspace((uint8_t)me->s[j - 1])) j--; RETSTR(me->s + i, j - i); }
static Value mapcase(ObjString *me, int up) { SB b = {0}; sbput(&b, me->s, me->len); for (size_t i = 0; i < b.n; i++) { char c = b.s[i]; if (up ? (c >= 'a' && c <= 'z') : (c >= 'A' && c <= 'Z')) b.s[i] ^= 32; } return sbdone(&b); }
FN(s_upper) { UNUSED; SELF_S; return mapcase(me, 1); }
FN(s_lower) { UNUSED; SELF_S; return mapcase(me, 0); }
FN(s_replace) { UNUSED; SELF_S; STR(0, a); STR(1, z); if (!a->len) return args[-1]; SB b = {0}; int i = 0; for (;;) { char *r = memmem(me->s + i, me->len - i, a->s, a->len); if (!r) break; sbput(&b, me->s + i, r - me->s - i); sbput(&b, z->s, z->len); i = (int)(r - me->s) + a->len; } sbput(&b, me->s + i, me->len - i); return sbdone(&b); }
FN(s_repeat) { UNUSED; SELF_S; INT(0, n); if (n < 0) n = 0; if ((double)n * me->len > 64e6) return wv_error("repeat: result too large"); SB b = {0}; for (int i = 0; i < n; i++) sbput(&b, me->s, me->len); return sbdone(&b); }
FN(s_pad) { SELF_S; INT(0, n); const char *f = " "; int fl = 1; if (argc > 1) { STR(1, p); f = p->s; fl = p->len; } int w = str_ulen(me), left = n > 0; if (n < 0) n = -n; if (n > 100000) n = 100000; SB b = {0}; if (!left) sbput(&b, me->s, me->len); for (; w < n; w++) sbput(&b, f, fl); if (left) sbput(&b, me->s, me->len); return sbdone(&b); }

// ---- lists
FN(l_len) { UNUSED; SELF_L; return V_NUM(me->count); }
FN(l_push) { SELF_L; for (int i = 0; i < argc; i++) wv_push_item(me, args[i]); return args[-1]; }
FN(l_pop) { UNUSED; SELF_L; return me->count ? me->v[--me->count] : V_NULL; }
FN(l_last) { UNUSED; SELF_L; return me->count ? me->v[me->count - 1] : V_NULL; }
FN(l_first) { UNUSED; SELF_L; return me->count ? me->v[0] : V_NULL; }
FN(l_insert) { UNUSED; SELF_L; NUM(0, p); int i = clampi(p, me->count); wv_push_item(me, V_NULL); memmove(me->v + i + 1, me->v + i, (me->count - 1 - i) * sizeof(Value)); me->v[i] = args[1]; return args[-1]; }
FN(l_remove_at) { UNUSED; SELF_L; INT(0, i); if (i < 0) i += me->count; if (i < 0 || i >= me->count) return wv_error("remove_at: position out of range"); Value v = me->v[i]; memmove(me->v + i, me->v + i + 1, (me->count - i - 1) * sizeof(Value)); me->count--; return v; }
static int lindex(ObjList *l, Value v) { for (int i = 0; i < l->count; i++) if (wv_equal(l->v[i], v)) return i; return -1; }
FN(l_index) { UNUSED; SELF_L; return V_NUM(lindex(me, args[0])); }
FN(l_has) { UNUSED; SELF_L; return V_BOOL(lindex(me, args[0]) >= 0); }
FN(l_remove) { UNUSED; SELF_L; int i = lindex(me, args[0]); if (i < 0) return V_FALSE; memmove(me->v + i, me->v + i + 1, (me->count - i - 1) * sizeof(Value)); me->count--; return V_TRUE; }
FN(l_slice) { SELF_L; NUM(0, a); OPTNUM(1, b, me->count); ObjList *l = wv_list(); int j = clampi(b, me->count); for (int i = clampi(a, me->count); i < j; i++) wv_push_item(l, me->v[i]); return V_OBJ(l); }
FN(l_reverse) { UNUSED; SELF_L; for (int i = 0, j = me->count - 1; i < j; i++, j--) { Value t = me->v[i]; me->v[i] = me->v[j]; me->v[j] = t; } return args[-1]; }
FN(l_clear) { UNUSED; SELF_L; me->count = 0; return args[-1]; }
FN(l_copy) { UNUSED; SELF_L; ObjList *l = wv_list(); for (int i = 0; i < me->count; i++) wv_push_item(l, me->v[i]); return V_OBJ(l); }
FN(l_extend) { UNUSED; SELF_L; if (!IS_LIST(args[0])) return wv_error("extend needs a list"); int n = AS_LIST(args[0])->count; for (int i = 0; i < n; i++) wv_push_item(me, AS_LIST(args[0])->v[i]); return args[-1]; }
FN(l_join) { SELF_L; const char *sep = ""; int sl = 0; if (argc) { STR(0, p); sep = p->s; sl = p->len; } SB b = {0}; for (int i = 0; i < me->count; i++) { if (i) sbput(&b, sep, sl); Value s = wv_tostr(me->v[i]); sbput(&b, AS_CSTR(s), AS_STR(s)->len); } return sbdone(&b); }
// Results are kept on the VM stack while Wavy callbacks run, so the collector sees them.
FN(l_map) { UNUSED; SELF_L; ObjList *l = wv_list(); *vm.top++ = V_OBJ(l); for (int i = 0; i < me->count; i++) { Value a[2] = {me->v[i], V_NUM(i)}, r; if (!wv_call(args[0], 2, a, &r)) return V_NULL; wv_push_item(l, r); } vm.top--; return V_OBJ(l); }
FN(l_filter) { UNUSED; SELF_L; ObjList *l = wv_list(); *vm.top++ = V_OBJ(l); for (int i = 0; i < me->count; i++) { Value a[2] = {me->v[i], V_NUM(i)}, r; if (!wv_call(args[0], 2, a, &r)) return V_NULL; if (!IS_FALSEY(r) && i < me->count) wv_push_item(l, me->v[i]); } vm.top--; return V_OBJ(l); }
FN(l_find) { UNUSED; SELF_L; for (int i = 0; i < me->count; i++) { Value a[2] = {me->v[i], V_NUM(i)}, r; if (!wv_call(args[0], 2, a, &r)) return V_NULL; if (!IS_FALSEY(r)) return i < me->count ? me->v[i] : V_NULL; } return V_NULL; }
FN(l_reduce) { UNUSED; SELF_L; Value acc = args[1]; for (int i = 0; i < me->count; i++) { Value a[2] = {acc, me->v[i]}; if (!wv_call(args[0], 2, a, &acc)) return V_NULL; } return acc; }
static bool before(Value a, Value b, Value f, bool *err) { // a sorts strictly after b?
  if (!IS_NULL(f)) { Value x[2] = {a, b}, r; if (!wv_call(f, 2, x, &r)) { *err = true; return false; } return IS_NUM(r) ? AS_NUM(r) > 0 : r == V_FALSE; }
  if (IS_NUM(a) && IS_NUM(b)) return AS_NUM(a) > AS_NUM(b);
  if (IS_STR(a) && IS_STR(b)) return strcmp(AS_CSTR(a), AS_CSTR(b)) > 0;
  wv_error("sort: เทียบ %s กับ %s ไม่ได้ (cannot compare)", wv_typename(a), wv_typename(b)); *err = true; return false;
}
// sort(fn(a, b) => a - b) or sort(fn(a, b) => a <= b); stable merge sort on a copy
FN(l_sort) {
  SELF_L; Value f = argc ? args[0] : V_NULL; int n = me->count; if (n < 2) return args[-1];
  ObjList *t = wv_list(); *vm.top++ = V_OBJ(t); for (int i = 0; i < n * 2; i++) wv_push_item(t, me->v[i % n]);
  Value *a = t->v, *b = t->v + n; bool err = false;
  for (int w = 1; w < n; w *= 2) {
    for (int lo = 0; lo < n; lo += 2 * w) { int mid = lo + w < n ? lo + w : n, hi = lo + 2 * w < n ? lo + 2 * w : n, i = lo, j = mid; for (int o = lo; o < hi; o++) { bool right = i >= mid || (j < hi && before(a[i], a[j], f, &err)); if (err) return V_NULL; b[o] = right ? a[j++] : a[i++]; } }
    Value *s = a; a = b; b = s;
  }
  if (me->count == n) memcpy(me->v, a, n * sizeof(Value));
  vm.top--; return args[-1];
}

// ---- maps
FN(o_len) { UNUSED; SELF_M; return V_NUM(me->count); }
FN(o_keys) { UNUSED; SELF_M; ObjList *l = wv_list(); for (int i = 0; i < me->used; i++) if (!IS_UNDEF(me->e[i].key)) wv_push_item(l, me->e[i].key); return V_OBJ(l); }
FN(o_values) { UNUSED; SELF_M; ObjList *l = wv_list(); for (int i = 0; i < me->used; i++) if (!IS_UNDEF(me->e[i].key)) wv_push_item(l, me->e[i].val); return V_OBJ(l); }
FN(o_has) { UNUSED; SELF_M; Value v; return V_BOOL(wv_map_get(me, args[0], &v)); }
FN(o_get) { SELF_M; Value v; if (wv_map_get(me, args[0], &v) && !IS_NULL(v)) return v; return argc > 1 ? args[1] : V_NULL; }
FN(o_remove) { UNUSED; SELF_M; Value v = V_NULL; wv_map_get(me, args[0], &v); wv_map_del(me, args[0]); return v; }
FN(o_copy) { UNUSED; SELF_M; ObjMap *m = wv_map(); for (int i = 0; i < me->used; i++) if (!IS_UNDEF(me->e[i].key)) wv_map_set(m, me->e[i].key, me->e[i].val); return V_OBJ(m); }
FN(o_merge) { UNUSED; SELF_M; if (!IS_MAP(args[0])) return wv_error("merge needs a map"); ObjMap *b = AS_MAP(args[0]); int n = b->used; for (int i = 0; i < n; i++) if (!IS_UNDEF(b->e[i].key)) wv_map_set(me, b->e[i].key, b->e[i].val); return args[-1]; }

// ---- time
FN(t_now) { UNUSED; return V_NUM(wv_now() * 1000); }
FN(t_unix) { UNUSED; struct timespec t; clock_gettime(CLOCK_REALTIME, &t); return V_NUM((double)t.tv_sec + floor(t.tv_nsec / 1e6) / 1000); }
FN(t_date) { // date(unix?, offset_hours?) -> {year, month, day, hour, min, sec, weekday}
  double u = argc && !IS_NULL(args[0]) ? 0 : (double)time(NULL); if (argc && !IS_NULL(args[0])) { NUM(0, x); u = x; } OPTNUM(1, off, 0);
  time_t t = (time_t)(u + off * 3600); struct tm g; if (!gmtime_r(&t, &g)) return wv_error("date out of range"); ObjMap *m = wv_map();
  wv_set(m, "year", V_NUM(g.tm_year + 1900)); wv_set(m, "month", V_NUM(g.tm_mon + 1)); wv_set(m, "day", V_NUM(g.tm_mday)); wv_set(m, "hour", V_NUM(g.tm_hour)); wv_set(m, "min", V_NUM(g.tm_min)); wv_set(m, "sec", V_NUM(g.tm_sec)); wv_set(m, "weekday", V_NUM(g.tm_wday)); return V_OBJ(m);
}
FN(t_make) { UNUSED; INT(0, y); INT(1, mo); INT(2, d); struct tm g = {.tm_year = y - 1900, .tm_mon = mo - 1, .tm_mday = d}; return V_NUM((double)timegm(&g)); }
FN(t_sleep) { UNUSED; NUM(0, ms); if (ms > 0) { struct timespec t = {(time_t)(ms / 1000), (long)(fmod(ms, 1000) * 1e6)}; nanosleep(&t, NULL); } return V_NULL; }

// ---- json
static void jstr(SB *b, ObjString *s) { sbput(b, "\"", 1); for (int i = 0; i < s->len; i++) { uint8_t c = s->s[i]; char t[8]; if (c == '"' || c == '\\') { t[0] = '\\'; t[1] = c; sbput(b, t, 2); } else if (c == '\n') sbput(b, "\\n", 2); else if (c < 32) { snprintf(t, 8, "\\u%04x", c); sbput(b, t, 6); } else sbput(b, s->s + i, 1); } sbput(b, "\"", 1); }
static bool jout(SB *b, Value v, int d) {
  if (d > 40) { wv_error("json: nested too deeply"); return false; }
  if (IS_STR(v)) { jstr(b, AS_STR(v)); return true; }
  if (IS_LIST(v)) { ObjList *l = AS_LIST(v); sbput(b, "[", 1); for (int i = 0; i < l->count; i++) { if (i) sbput(b, ",", 1); if (!jout(b, l->v[i], d + 1)) return false; } sbput(b, "]", 1); return true; }
  if (IS_MAP(v)) { ObjMap *m = AS_MAP(v); bool f = true; sbput(b, "{", 1); for (int i = 0; i < m->used; i++) if (!IS_UNDEF(m->e[i].key)) { if (!f) sbput(b, ",", 1); f = false; jstr(b, AS_STR(wv_tostr(m->e[i].key))); sbput(b, ":", 1); if (!jout(b, m->e[i].val, d + 1)) return false; } sbput(b, "}", 1); return true; }
  if (IS_NUM(v) || IS_BOOL(v) || IS_NULL(v)) { if (IS_NUM(v) && !isfinite(AS_NUM(v))) v = V_NULL; ObjString *s = AS_STR(wv_tostr(v)); sbput(b, s->s, s->len); return true; }
  wv_error("json: cannot store %s", wv_typename(v)); return false;
}
FN(j_str) { UNUSED; SB b = {0}; if (!jout(&b, args[0], 0)) { free(b.s); return V_NULL; } return sbdone(&b); }
typedef struct { const char *p, *e; bool bad; } J;
static void jws(J *j) { while (j->p < j->e && isspace((uint8_t)*j->p)) j->p++; }
static int hex4(J *j) { int v = 0; for (int i = 0; i < 4; i++) { if (j->p >= j->e || !isxdigit((uint8_t)*j->p)) { j->bad = true; return 0; } char c = *j->p++; v = v * 16 + (c <= '9' ? c - '0' : (c | 32) - 'a' + 10); } return v; }
static Value jval(J *j, int d) {
  jws(j); if (j->p >= j->e || d > 60) { j->bad = true; return V_NULL; }
  char c = *j->p;
  if (c == '"') {
    j->p++; SB b = {0};
    while (j->p < j->e && *j->p != '"') {
      if (*j->p == '\\' && j->p + 1 < j->e) { char o[4]; j->p++; c = *j->p++; switch (c) { case 'n': sbput(&b, "\n", 1); break; case 't': sbput(&b, "\t", 1); break; case 'r': sbput(&b, "\r", 1); break; case 'b': case 'f': break;
          case 'u': { uint32_t u = hex4(j); if (u >= 0xd800 && u < 0xdc00 && j->p + 6 <= j->e && j->p[0] == '\\' && j->p[1] == 'u') { j->p += 2; u = 0x10000 + ((u - 0xd800) << 10) + (hex4(j) & 0x3ff); } sbput(&b, o, utf8_encode(u, o)); break; }
          default: sbput(&b, &c, 1); } }
      else sbput(&b, j->p++, 1);
    }
    if (j->p >= j->e) j->bad = true; else j->p++;
    return sbdone(&b);
  }
  if (c == '[') { j->p++; ObjList *l = wv_list(); jws(j); if (j->p < j->e && *j->p == ']') { j->p++; return V_OBJ(l); } while (!j->bad) { wv_push_item(l, jval(j, d + 1)); jws(j); if (j->p >= j->e) { j->bad = true; break; } c = *j->p++; if (c == ']') break; if (c != ',') j->bad = true; } return V_OBJ(l); }
  if (c == '{') { j->p++; ObjMap *m = wv_map(); jws(j); if (j->p < j->e && *j->p == '}') { j->p++; return V_OBJ(m); } while (!j->bad) { jws(j); if (j->p >= j->e || *j->p != '"') { j->bad = true; break; } Value k = jval(j, d + 1); jws(j); if (j->p >= j->e || *j->p++ != ':') { j->bad = true; break; } wv_map_set(m, k, jval(j, d + 1)); jws(j); if (j->p >= j->e) { j->bad = true; break; } c = *j->p++; if (c == '}') break; if (c != ',') j->bad = true; } return V_OBJ(m); }
  if (j->e - j->p >= 4 && !memcmp(j->p, "true", 4)) { j->p += 4; return V_TRUE; } if (j->e - j->p >= 5 && !memcmp(j->p, "false", 5)) { j->p += 5; return V_FALSE; } if (j->e - j->p >= 4 && !memcmp(j->p, "null", 4)) { j->p += 4; return V_NULL; }
  if (c == '-' || isdigit((uint8_t)c)) { char t[64]; int n = 0; while (j->p < j->e && n < 63 && (isdigit((uint8_t)*j->p) || strchr("+-.eE", *j->p))) t[n++] = *j->p++; t[n] = 0; return V_NUM(strtod(t, NULL)); }
  j->bad = true; return V_NULL;
}
// Invalid text gives null, so callers can write json.parse(s) ?? {}
FN(j_parse) { UNUSED; STR(0, s); J j = {s->s, s->s + s->len, false}; Value v = jval(&j, 0); jws(&j); return j.bad || j.p != j.e ? V_NULL : v; }

// ---- files. Failures return null or false; fs.error() has the reason.
static int fserr;
char *wv_readfile(const char *path, size_t *len, size_t limit) {
  FILE *f = fopen(path, "rb"); if (!f) { fserr = errno; return NULL; }
  struct stat st; if (fstat(fileno(f), &st) || S_ISDIR(st.st_mode)) { fserr = EISDIR; fclose(f); return NULL; }
  size_t cap = 4096, n = 0; char *b = malloc(cap + 1); if (!b) abort();
  for (;;) { size_t r = fread(b + n, 1, cap - n, f); n += r; if (!r) break; if (n > limit) { fserr = EFBIG; free(b); fclose(f); return NULL; } if (n == cap) { cap *= 2; b = realloc(b, cap + 1); if (!b) abort(); } }
  fclose(f); b[n] = 0; *len = n; return b;
}
FN(f_read) { UNUSED; STR(0, p); size_t n; char *b = wv_readfile(p->s, &n, 64 << 20); if (!b) return V_NULL; Value v = V_OBJ(wv_str(b, (int)n)); free(b); return v; }
FN(f_write) { // write to a temporary file, then rename, so a crash cannot truncate the original
  UNUSED; STR(0, p); STR(1, s); char t[1100]; if (p->len > 1000) { fserr = ENAMETOOLONG; return V_FALSE; } snprintf(t, sizeof t, "%s.tmp~", p->s);
  FILE *f = fopen(t, "wb"); if (!f) { fserr = errno; return V_FALSE; } bool ok = fwrite(s->s, 1, s->len, f) == (size_t)s->len; ok = !fflush(f) && !fsync(fileno(f)) && ok; if (fclose(f)) ok = false; if (ok && !rename(t, p->s)) return V_TRUE; fserr = errno; unlink(t); return V_FALSE;
}
FN(f_append) { UNUSED; STR(0, p); STR(1, s); FILE *f = fopen(p->s, "ab"); if (!f) { fserr = errno; return V_FALSE; } fwrite(s->s, 1, s->len, f); fclose(f); return V_TRUE; }
FN(f_list) { UNUSED; STR(0, p); DIR *d = opendir(p->s); if (!d) { fserr = errno; return V_NULL; } ObjList *l = wv_list(); struct dirent *e; while ((e = readdir(d))) if (strcmp(e->d_name, ".") && strcmp(e->d_name, "..")) wv_push_item(l, wv_cstr(e->d_name)); closedir(d); return V_OBJ(l); }
FN(f_stat) { UNUSED; STR(0, p); struct stat s; if (stat(p->s, &s) && lstat(p->s, &s)) { fserr = errno; return V_NULL; } ObjMap *m = wv_map(); wv_set(m, "size", V_NUM((double)s.st_size)); wv_set(m, "dir", V_BOOL(S_ISDIR(s.st_mode))); wv_set(m, "file", V_BOOL(S_ISREG(s.st_mode))); wv_set(m, "exec", V_BOOL(!S_ISDIR(s.st_mode) && (s.st_mode & 0111))); wv_set(m, "time", V_NUM((double)s.st_mtime)); wv_set(m, "write", V_BOOL(!access(p->s, W_OK))); return V_OBJ(m); }
FN(f_scan) { // scan(folder): every entry with its kind, size and time in one go; a link counts as what it points to
  UNUSED; STR(0, p); DIR *d = opendir(p->s); if (!d) { fserr = errno; return V_NULL; } ObjList *l = wv_list(); struct dirent *e; struct stat s, t;
  while ((e = readdir(d))) { if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..") || fstatat(dirfd(d), e->d_name, &s, AT_SYMLINK_NOFOLLOW)) continue; bool link = S_ISLNK(s.st_mode); if (link && !fstatat(dirfd(d), e->d_name, &t, 0)) s = t;
    ObjMap *m = wv_map(); wv_push_item(l, V_OBJ(m)); wv_set(m, "name", wv_cstr(e->d_name)); wv_set(m, "dir", V_BOOL(S_ISDIR(s.st_mode))); wv_set(m, "link", V_BOOL(link)); wv_set(m, "size", V_NUM((double)s.st_size)); wv_set(m, "time", V_NUM((double)s.st_mtime)); wv_set(m, "mode", V_NUM(s.st_mode & 07777)); }
  closedir(d); return V_OBJ(l);
}
FN(f_info) { // info(path): the entry itself, with its owner, rights and the target of a link
  UNUSED; STR(0, p); struct stat s; if (lstat(p->s, &s)) { fserr = errno; return V_NULL; } ObjMap *m = wv_map(); char b[4096]; mode_t k = s.st_mode;
  wv_set(m, "kind", wv_cstr(S_ISDIR(k) ? "folder" : S_ISREG(k) ? "file" : S_ISLNK(k) ? "link" : S_ISBLK(k) || S_ISCHR(k) ? "device" : S_ISFIFO(k) ? "pipe" : "socket")); wv_set(m, "size", V_NUM((double)s.st_size)); wv_set(m, "time", V_NUM((double)s.st_mtime)); wv_set(m, "mode", V_NUM(k & 07777)); wv_set(m, "mine", V_BOOL(s.st_uid == geteuid()));
  struct passwd *u = getpwuid(s.st_uid); if (u) snprintf(b, sizeof b, "%s", u->pw_name); else snprintf(b, sizeof b, "%u", s.st_uid); wv_set(m, "owner", wv_cstr(b)); struct group *g = getgrgid(s.st_gid); if (g) snprintf(b, sizeof b, "%s", g->gr_name); else snprintf(b, sizeof b, "%u", s.st_gid); wv_set(m, "group", wv_cstr(b));
  ssize_t n = S_ISLNK(k) ? readlink(p->s, b, sizeof b - 1) : -1; if (n >= 0) { b[n] = 0; wv_set(m, "target", wv_cstr(b)); } return V_OBJ(m);
}
FN(f_chmod) { UNUSED; STR(0, p); INT(1, k); if (k < 0 || k > 0777) return wv_error("chmod: rights out of range"); if (!chmod(p->s, (mode_t)k)) return V_TRUE; fserr = errno; return V_FALSE; }
FN(f_exists) { UNUSED; STR(0, p); return V_BOOL(!access(p->s, F_OK)); }
FN(f_mkdir) { UNUSED; STR(0, p); if (!mkdir(p->s, 0755)) return V_TRUE; fserr = errno; return V_FALSE; }
FN(f_rename) { UNUSED; STR(0, a); STR(1, b); if (!access(b->s, F_OK)) { fserr = EEXIST; return V_FALSE; } if (!rename(a->s, b->s)) return V_TRUE; fserr = errno; return V_FALSE; }
FN(f_remove) { UNUSED; STR(0, p); if (!remove(p->s)) return V_TRUE; fserr = errno; return V_FALSE; }
FN(f_space) { UNUSED; STR(0, p); struct statvfs s; if (statvfs(p->s, &s)) return V_NULL; ObjMap *m = wv_map(); wv_set(m, "total", V_NUM((double)s.f_blocks * s.f_frsize)); wv_set(m, "free", V_NUM((double)s.f_bavail * s.f_frsize)); return V_OBJ(m); }
FN(f_error) { UNUSED; return wv_cstr(strerror(fserr)); }

static void defs(ObjMap *m, const void *table, size_t n) {
  const struct { const char *n; NativeFn f; int a, b; } *t = table; for (size_t i = 0; i < n; i++) wv_def(m, t[i].n, t[i].f, t[i].a, t[i].b);
}
#define TABLE(m, ...) do { static const struct { const char *n; NativeFn f; int a, b; } t[] = {__VA_ARGS__}; defs(m, t, sizeof t / sizeof *t); } while (0)
void wv_open_std(void) {
  struct timespec ts; clock_gettime(CLOCK_REALTIME, &ts); rng ^= (uint64_t)ts.tv_nsec << 20 ^ (uint64_t)ts.tv_sec; if (!rng) rng = 1;
  TABLE(vm.builtins, {"print", b_print, 0, -1}, {"พิมพ์", b_print, 0, -1}, {"input", b_input, 0, 1}, {"รับค่า", b_input, 0, 1}, {"len", b_len, 1, 1}, {"ความยาว", b_len, 1, 1}, {"str", b_str, 1, 1}, {"ข้อความ", b_str, 1, 1}, {"num", b_num, 1, 1}, {"ตัวเลข", b_num, 1, 1},
    {"int", b_int, 1, 1}, {"type_of", b_typeof, 1, 1}, {"chr", b_chr, 1, 1}, {"ord", b_ord, 1, 1}, {"abs", b_abs, 1, 1}, {"floor", b_floor, 1, 1}, {"ceil", b_ceil, 1, 1}, {"round", b_round, 1, 2}, {"min", b_min, 1, -1}, {"max", b_max, 1, -1}, {"clamp", b_clamp, 3, 3},
    {"memory_used", b_gc, 0, 0}, {"guard", b_guard, 2, 2}, {"eval", b_eval, 2, 2});
  ObjMap *m = wv_module("math"); wv_set(m, "pi", V_NUM(3.14159265358979323846)); wv_set(m, "inf", V_NUM(INFINITY));
  TABLE(m, {"sin", m_sin, 1, 1}, {"cos", m_cos, 1, 1}, {"tan", m_tan, 1, 1}, {"asin", m_asin, 1, 1}, {"acos", m_acos, 1, 1}, {"atan", m_atan, 1, 1}, {"sqrt", m_sqrt, 1, 1}, {"exp", m_exp, 1, 1}, {"log", m_log, 1, 1}, {"log10", m_log10, 1, 1}, {"log2", m_log2, 1, 1}, {"atan2", m_atan2, 2, 2}, {"pow", m_pow, 2, 2}, {"random", m_random, 0, 2}, {"seed", m_seed, 1, 1});
  TABLE(vm.m_string, {"len", s_len, 0, 0}, {"bytes", s_bytes, 0, 0}, {"sub", s_sub, 1, 2}, {"bsub", s_bsub, 1, 2}, {"byte", s_byte, 1, 1}, {"bfind", s_bfind, 1, 2}, {"find", s_find, 1, 2}, {"rfind", s_rfind, 1, 1}, {"has", s_has, 1, 1}, {"starts", s_starts, 1, 1}, {"ends", s_ends, 1, 1}, {"split", s_split, 0, 1}, {"chars", s_chars, 0, 0}, {"code", s_code, 0, 1},
    {"trim", s_trim, 0, 0}, {"upper", s_upper, 0, 0}, {"lower", s_lower, 0, 0}, {"replace", s_replace, 2, 2}, {"repeat", s_repeat, 1, 1}, {"pad", s_pad, 1, 2});
  TABLE(vm.m_list, {"len", l_len, 0, 0}, {"push", l_push, 1, -1}, {"pop", l_pop, 0, 0}, {"last", l_last, 0, 0}, {"first", l_first, 0, 0}, {"insert", l_insert, 2, 2}, {"remove_at", l_remove_at, 1, 1}, {"remove", l_remove, 1, 1}, {"index", l_index, 1, 1}, {"has", l_has, 1, 1}, {"slice", l_slice, 1, 2}, {"reverse", l_reverse, 0, 0}, {"clear", l_clear, 0, 0}, {"copy", l_copy, 0, 0},
    {"extend", l_extend, 1, 1}, {"join", l_join, 0, 1}, {"map", l_map, 1, 1}, {"filter", l_filter, 1, 1}, {"find", l_find, 1, 1}, {"reduce", l_reduce, 2, 2}, {"sort", l_sort, 0, 1});
  TABLE(vm.m_map, {"len", o_len, 0, 0}, {"keys", o_keys, 0, 0}, {"values", o_values, 0, 0}, {"has", o_has, 1, 1}, {"get", o_get, 1, 2}, {"remove", o_remove, 1, 1}, {"copy", o_copy, 0, 0}, {"merge", o_merge, 1, 1});
  TABLE(wv_module("time"), {"now", t_now, 0, 0}, {"unix", t_unix, 0, 0}, {"date", t_date, 0, 2}, {"make", t_make, 3, 3}, {"sleep", t_sleep, 1, 1});
  TABLE(wv_module("json"), {"str", j_str, 1, 1}, {"parse", j_parse, 1, 1});
  TABLE(wv_module("fs"), {"read", f_read, 1, 1}, {"write", f_write, 2, 2}, {"append", f_append, 2, 2}, {"list", f_list, 1, 1}, {"stat", f_stat, 1, 1}, {"scan", f_scan, 1, 1}, {"info", f_info, 1, 1}, {"chmod", f_chmod, 2, 2}, {"exists", f_exists, 1, 1}, {"mkdir", f_mkdir, 1, 1}, {"rename", f_rename, 2, 2}, {"remove", f_remove, 1, 1}, {"space", f_space, 1, 1}, {"error", f_error, 0, 0});
}
