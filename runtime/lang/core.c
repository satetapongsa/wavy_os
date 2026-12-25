// Objects, strings, lists, maps and the mark-and-sweep collector.
// Collection only happens at VM safepoints, so native code never has to root
// temporaries unless it calls back into Wavy code.
#include "wavy.h"
#include <math.h>
#include <stdarg.h>

size_t wv_bytes, wv_next_gc = 8 << 20;
static Obj *all;
static ObjString **interned; static int icount, icap;
static Value *kept; static int nkept, ckept;

void *wv_realloc(void *p, size_t oldn, size_t newn) {
  wv_bytes += newn; wv_bytes -= oldn;
  if (!newn) { free(p); return NULL; }
  void *r = realloc(p, newn);
  if (!r) { fprintf(stderr, "wavy: out of memory\n"); abort(); }
  return r;
}
Obj *wv_newobj(size_t size, ObjKind kind) {
  Obj *o = wv_realloc(NULL, 0, size);
  memset(o, 0, size);
  o->kind = kind; o->next = all; all = o;
  return o;
}
void wv_keep(Value v) {
  if (nkept == ckept) { ckept = ckept ? ckept * 2 : 32; kept = realloc(kept, ckept * sizeof(Value)); if (!kept) abort(); }
  kept[nkept++] = v;
}

// ---- strings
static uint32_t hashbytes(const char *s, int n) {
  uint32_t h = 2166136261u;
  for (int i = 0; i < n; i++) { h ^= (uint8_t)s[i]; h *= 16777619; }
  return h ? h : 1;
}
#define INTERN_MAX 120
static ObjString *mkstr(const char *s, int len, uint32_t h, bool in) {
  ObjString *o = (ObjString *)wv_newobj(sizeof(ObjString) + len + 1, O_STRING);
  if (s) memcpy(o->s, s, len);
  o->s[len] = 0; o->len = len; o->hash = h; o->ulen = -1; o->interned = in;
  return o;
}
ObjString *wv_str(const char *s, int len) {
  if (len > INTERN_MAX) return mkstr(s, len, 0, false);
  uint32_t h = hashbytes(s, len);
  if ((icount + 1) * 2 > icap) {
    int nc = icap ? icap * 2 : 1024;
    ObjString **n = calloc(nc, sizeof *n);
    if (!n) abort();
    for (int i = 0; i < icap; i++) if (interned[i]) {
      uint32_t j = interned[i]->hash & (nc - 1);
      while (n[j]) j = (j + 1) & (nc - 1);
      n[j] = interned[i];
    }
    free(interned); interned = n; icap = nc;
  }
  uint32_t j = h & (icap - 1);
  while (interned[j]) {
    ObjString *o = interned[j];
    if (o->hash == h && o->len == len && !memcmp(o->s, s, len)) return o;
    j = (j + 1) & (icap - 1);
  }
  icount++;
  return interned[j] = mkstr(s, len, h, true);
}
Value wv_cstr(const char *s) { return V_OBJ(wv_str(s, (int)strlen(s))); }
Value wv_fmt(const char *fmt, ...) {
  char buf[2048]; va_list ap; va_start(ap, fmt);
  int n = vsnprintf(buf, sizeof buf, fmt, ap); va_end(ap);
  if (n >= (int)sizeof buf) n = sizeof buf - 1;
  return V_OBJ(wv_str(buf, n));
}
int utf8_decode(const char *s, int n, uint32_t *cp) {
  const uint8_t *p = (const uint8_t *)s;
  if (n <= 0) { *cp = 0; return 0; }
  if (p[0] < 0x80) { *cp = p[0]; return 1; }
  if (p[0] >= 0xc2 && p[0] < 0xe0 && n > 1 && (p[1] & 0xc0) == 0x80) { *cp = (p[0] & 31) << 6 | (p[1] & 63); return 2; }
  if ((p[0] & 0xf0) == 0xe0 && n > 2 && (p[1] & 0xc0) == 0x80 && (p[2] & 0xc0) == 0x80) { *cp = (p[0] & 15) << 12 | (p[1] & 63) << 6 | (p[2] & 63); return 3; }
  if ((p[0] & 0xf8) == 0xf0 && n > 3 && (p[1] & 0xc0) == 0x80 && (p[2] & 0xc0) == 0x80 && (p[3] & 0xc0) == 0x80) {
    *cp = (p[0] & 7) << 18 | (p[1] & 63) << 12 | (p[2] & 63) << 6 | (p[3] & 63); return 4;
  }
  *cp = 0xfffd; return 1;
}
int utf8_encode(uint32_t c, char *o) {
  if (c < 0x80) { o[0] = c; return 1; }
  if (c < 0x800) { o[0] = 0xc0 | c >> 6; o[1] = 0x80 | (c & 63); return 2; }
  if (c < 0x10000) { o[0] = 0xe0 | c >> 12; o[1] = 0x80 | (c >> 6 & 63); o[2] = 0x80 | (c & 63); return 3; }
  if (c < 0x110000) { o[0] = 0xf0 | c >> 18; o[1] = 0x80 | (c >> 12 & 63); o[2] = 0x80 | (c >> 6 & 63); o[3] = 0x80 | (c & 63); return 4; }
  return utf8_encode(0xfffd, o);
}
int utf8_len(const char *s, int n) {
  int c = 0, i = 0; uint32_t cp;
  while (i < n) { i += utf8_decode(s + i, n - i, &cp); c++; }
  return c;
}
int utf8_off(const char *s, int n, int idx) {
  int i = 0; uint32_t cp;
  while (idx-- > 0 && i < n) i += utf8_decode(s + i, n - i, &cp);
  return i;
}
int str_ulen(ObjString *s) { if (s->ulen < 0) s->ulen = utf8_len(s->s, s->len); return s->ulen; }

// ---- lists
ObjList *wv_list(void) { return (ObjList *)wv_newobj(sizeof(ObjList), O_LIST); }
void wv_push_item(ObjList *l, Value v) {
  if (l->count == l->cap) {
    int nc = l->cap ? l->cap * 2 : 8;
    l->v = wv_realloc(l->v, l->cap * sizeof(Value), nc * sizeof(Value)); l->cap = nc;
  }
  l->v[l->count++] = v;
}

// ---- maps: insertion ordered; small maps are scanned, larger ones get a hash index
ObjMap *wv_map(void) { return (ObjMap *)wv_newobj(sizeof(ObjMap), O_MAP); }
static uint32_t hashval(Value v) {
  if (IS_STR(v)) { ObjString *s = AS_STR(v); if (!s->hash) s->hash = hashbytes(s->s, s->len); return s->hash; }
  v ^= v >> 32; v *= 0x9E3779B97F4A7C15ull; return (uint32_t)(v >> 32);
}
bool wv_equal(Value a, Value b) {
  if (IS_NUM(a) && IS_NUM(b)) return AS_NUM(a) == AS_NUM(b);
  if (a == b) return true;
  if (IS_STR(a) && IS_STR(b)) {
    ObjString *x = AS_STR(a), *y = AS_STR(b);
    if (x->interned && y->interned) return false;
    return x->len == y->len && !memcmp(x->s, y->s, x->len);
  }
  return false;
}
#define SMALL 8
static int mfind(ObjMap *m, Value k) {
  if (!m->idx) {
    if (IS_STR(k) && AS_STR(k)->interned) { for (int i = 0; i < m->used; i++) if (m->e[i].key == k) return i; return -1; }
    for (int i = 0; i < m->used; i++) if (!IS_UNDEF(m->e[i].key) && wv_equal(m->e[i].key, k)) return i;
    return -1;
  }
  uint32_t j = hashval(k) & (m->icap - 1);
  while (m->idx[j] >= 0) {
    Value ek = m->e[m->idx[j]].key;
    if (ek == k || (!IS_UNDEF(ek) && wv_equal(ek, k))) return m->idx[j];
    j = (j + 1) & (m->icap - 1);
  }
  return -1;
}
static void mgrow(ObjMap *m) {
  int w = 0;
  if (m->count < m->used) { for (int i = 0; i < m->used; i++) if (!IS_UNDEF(m->e[i].key)) m->e[w++] = m->e[i]; m->used = w; }
  if (m->used * 4 >= m->cap * 3) {
    int nc = m->cap ? m->cap * 2 : 4;
    m->e = wv_realloc(m->e, m->cap * sizeof(Entry), nc * sizeof(Entry)); m->cap = nc;
  }
  if (m->cap > SMALL) {
    int ni = m->cap * 2;
    m->idx = wv_realloc(m->idx, m->icap * sizeof(int32_t), ni * sizeof(int32_t)); m->icap = ni;
    for (int i = 0; i < ni; i++) m->idx[i] = -1;
    for (int i = 0; i < m->used; i++) {
      uint32_t j = hashval(m->e[i].key) & (ni - 1);
      while (m->idx[j] >= 0) j = (j + 1) & (ni - 1);
      m->idx[j] = i;
    }
  }
}
bool wv_map_get(ObjMap *m, Value k, Value *out) {
  if (k == V_NUM(-0.0)) k = V_NUM(0);
  int i = mfind(m, k); if (i < 0) return false; *out = m->e[i].val; return true;
}
void wv_map_set(ObjMap *m, Value k, Value v) {
  if (k == V_NUM(-0.0)) k = V_NUM(0);
  int i = mfind(m, k);
  if (i >= 0) { m->e[i].val = v; return; }
  if (m->used == m->cap) mgrow(m);
  i = m->used++; m->e[i].key = k; m->e[i].val = v; m->count++;
  if (m->idx) {
    uint32_t j = hashval(k) & (m->icap - 1);
    while (m->idx[j] >= 0) j = (j + 1) & (m->icap - 1);
    m->idx[j] = i;
  }
}
bool wv_map_del(ObjMap *m, Value k) {
  int i = mfind(m, k); if (i < 0) return false;
  m->e[i].key = V_UNDEF; m->e[i].val = V_NULL; m->count--; return true;
}
void wv_set(ObjMap *m, const char *k, Value v) { wv_map_set(m, wv_cstr(k), v); }
Value wv_get(ObjMap *m, const char *k) { Value v; return wv_map_get(m, wv_cstr(k), &v) ? v : V_NULL; }

// ---- handles
static HandleKind *kinds;
static void addkind(HandleKind *k) {
  if (k->methods) return;
  k->methods = wv_map(); wv_keep(V_OBJ(k->methods)); k->next = kinds; kinds = k;
}
Value wv_handle(HandleKind *k, void *ptr) {
  addkind(k);
  ObjHandle *h = (ObjHandle *)wv_newobj(sizeof(ObjHandle), O_HANDLE); h->kind = k; h->ptr = ptr; return V_OBJ(h);
}
void *wv_unhandle(Value v, HandleKind *k) {
  if (!is_kind(v, O_HANDLE)) return NULL;
  ObjHandle *h = (ObjHandle *)AS_OBJ(v); return h->kind == k ? h->ptr : NULL;
}
void wv_method(HandleKind *k, const char *name, NativeFn fn, int min, int max) { addkind(k); wv_def(k->methods, name, fn, min, max); }

// ---- conversion
const char *wv_typename(Value v) {
  if (IS_NUM(v)) return "number";
  if (IS_NULL(v)) return "null";
  if (IS_BOOL(v)) return "bool";
  if (IS_OBJ(v)) switch (AS_OBJ(v)->kind) {
    case O_STRING: return "string"; case O_LIST: return "list"; case O_MAP: return "map"; case O_RANGE: return "range";
    case O_FN: case O_CLOSURE: case O_NATIVE: case O_BOUND: return "fn"; case O_TYPE: return "type";
    case O_INSTANCE: return ((ObjInstance *)AS_OBJ(v))->type->name->s; case O_MODULE: return "module";
    case O_HANDLE: return ((ObjHandle *)AS_OBJ(v))->kind->name;
  }
  return "undefined";
}
typedef struct { char *s; size_t n, cap; } Buf;
static void bput(Buf *b, const char *s, size_t n) {
  if (b->n + n + 1 > b->cap) { b->cap = (b->n + n + 1) * 2; b->s = realloc(b->s, b->cap); if (!b->s) abort(); }
  memcpy(b->s + b->n, s, n); b->n += n;
}
static void numstr(double d, char *o, size_t n) {
  if (d == floor(d) && fabs(d) < 1e15) snprintf(o, n, "%lld", (long long)d);
  else snprintf(o, n, "%.14g", d);
}
static void show(Buf *b, Value v, int depth, bool quote) {
  char t[64];
  if (IS_NUM(v)) { numstr(AS_NUM(v), t, sizeof t); bput(b, t, strlen(t)); return; }
  if (IS_NULL(v)) { bput(b, "null", 4); return; }
  if (IS_BOOL(v)) { if (v == V_TRUE) bput(b, "true", 4); else bput(b, "false", 5); return; }
  if (IS_STR(v)) { if (quote) bput(b, "\"", 1); bput(b, AS_STR(v)->s, AS_STR(v)->len); if (quote) bput(b, "\"", 1); return; }
  if (IS_LIST(v)) {
    ObjList *l = AS_LIST(v); if (depth > 6) { bput(b, "[...]", 5); return; }
    bput(b, "[", 1);
    for (int i = 0; i < l->count; i++) { if (i) bput(b, ", ", 2); show(b, l->v[i], depth + 1, true); }
    bput(b, "]", 1); return;
  }
  if (IS_MAP(v) || is_kind(v, O_INSTANCE)) {
    ObjMap *m = IS_MAP(v) ? AS_MAP(v) : ((ObjInstance *)AS_OBJ(v))->fields; bool first = true;
    if (!IS_MAP(v)) bput(b, wv_typename(v), strlen(wv_typename(v)));
    if (depth > 6) { bput(b, "{...}", 5); return; }
    bput(b, "{", 1);
    for (int i = 0; i < m->used; i++) if (!IS_UNDEF(m->e[i].key)) {
      if (!first) bput(b, ", ", 2);
      first = false;
      show(b, m->e[i].key, depth + 1, false); bput(b, ": ", 2); show(b, m->e[i].val, depth + 1, true);
    }
    bput(b, "}", 1); return;
  }
  if (is_kind(v, O_RANGE)) { ObjRange *r = (ObjRange *)AS_OBJ(v); char a[32], z[32]; numstr(r->a, a, 32); numstr(r->b, z, 32); snprintf(t, sizeof t, "%s..%s", a, z); }
  else if (is_kind(v, O_CLOSURE)) snprintf(t, sizeof t, "<fn %.40s>", ((ObjClosure *)AS_OBJ(v))->fn->name ? ((ObjClosure *)AS_OBJ(v))->fn->name->s : "");
  else snprintf(t, sizeof t, "<%.50s>", wv_typename(v));
  bput(b, t, strlen(t));
}
Value wv_tostr(Value v) {
  if (IS_STR(v)) return v;
  Buf b = {0}; show(&b, v, 0, false);
  Value r = V_OBJ(wv_str(b.s ? b.s : "", (int)b.n)); free(b.s); return r;
}

// ---- garbage collector
static Obj **gray; static int ngray, cgray;
static void mark(Obj *o) {
  if (!o || o->mark) return;
  o->mark = 1;
  if (o->kind == O_STRING || o->kind == O_NATIVE || o->kind == O_RANGE || o->kind == O_HANDLE) return;
  if (ngray == cgray) { cgray = cgray ? cgray * 2 : 1024; gray = realloc(gray, cgray * sizeof *gray); if (!gray) abort(); }
  gray[ngray++] = o;
}
static void markv(Value v) { if (IS_OBJ(v)) mark(AS_OBJ(v)); }
static void blacken(Obj *o) {
  switch (o->kind) {
    case O_LIST: { ObjList *l = (ObjList *)o; for (int i = 0; i < l->count; i++) markv(l->v[i]); break; }
    case O_MAP: { ObjMap *m = (ObjMap *)o; for (int i = 0; i < m->used; i++) { markv(m->e[i].key); markv(m->e[i].val); } break; }
    case O_FN: { ObjFn *f = (ObjFn *)o; mark((Obj *)f->name); mark((Obj *)f->mod); for (int i = 0; i < f->kcount; i++) markv(f->k[i]); break; }
    case O_CLOSURE: { ObjClosure *c = (ObjClosure *)o; mark((Obj *)c->fn); for (int i = 0; i < c->fn->upvals; i++) mark((Obj *)c->up[i]); break; }
    case O_UPVAL: markv(((ObjUpval *)o)->closed); break;
    case O_TYPE: { ObjType *t = (ObjType *)o; mark((Obj *)t->name); mark((Obj *)t->super); mark((Obj *)t->methods); break; }
    case O_INSTANCE: { ObjInstance *t = (ObjInstance *)o; mark((Obj *)t->type); mark((Obj *)t->fields); break; }
    case O_BOUND: markv(((ObjBound *)o)->recv); markv(((ObjBound *)o)->method); break;
    case O_MODULE: { ObjModule *m = (ObjModule *)o; mark((Obj *)m->path); mark((Obj *)m->names); for (int i = 0; i < m->count; i++) { markv(m->slots[i]); mark((Obj *)m->slotnames[i]); } break; }
  }
}
static void freeobj(Obj *o) {
  size_t n = 0;
  switch (o->kind) {
    case O_STRING: n = sizeof(ObjString) + ((ObjString *)o)->len + 1; break;
    case O_LIST: { ObjList *l = (ObjList *)o; wv_realloc(l->v, l->cap * sizeof(Value), 0); n = sizeof *l; break; }
    case O_MAP: { ObjMap *m = (ObjMap *)o; wv_realloc(m->e, m->cap * sizeof(Entry), 0); wv_realloc(m->idx, m->icap * sizeof(int32_t), 0); n = sizeof *m; break; }
    case O_RANGE: n = sizeof(ObjRange); break;
    case O_FN: { ObjFn *f = (ObjFn *)o; free(f->code); free(f->lines); free(f->k); n = sizeof *f; break; }
    case O_CLOSURE: n = sizeof(ObjClosure) + ((ObjClosure *)o)->fn->upvals * sizeof(ObjUpval *); break;
    case O_UPVAL: n = sizeof(ObjUpval); break;
    case O_NATIVE: n = sizeof(ObjNative); break;
    case O_TYPE: n = sizeof(ObjType); break;
    case O_INSTANCE: n = sizeof(ObjInstance); break;
    case O_BOUND: n = sizeof(ObjBound); break;
    case O_MODULE: { ObjModule *m = (ObjModule *)o; free(m->slots); free(m->slotnames); free(m->declared); free(m->firstline); n = sizeof *m; break; }
    case O_HANDLE: { ObjHandle *h = (ObjHandle *)o; if (h->kind->free && h->ptr) h->kind->free(h->ptr); n = sizeof *h; break; }
  }
  wv_realloc(o, n, 0);
}
void wv_collect(void) {
  for (Value *v = vm.stack; v < vm.top; v++) markv(*v);
  for (int i = 0; i < vm.nframes; i++) mark((Obj *)vm.frames[i].cl);
  for (ObjUpval *u = vm.open; u; u = u->next) mark((Obj *)u);
  for (int i = 0; i < nkept; i++) markv(kept[i]);
  mark((Obj *)vm.builtins); mark((Obj *)vm.modules); mark((Obj *)vm.m_string); mark((Obj *)vm.m_list); mark((Obj *)vm.m_map); markv(vm.error);
  while (ngray) blacken(gray[--ngray]);
  // drop dead interned strings, then rebuild the table in place
  int live = 0;
  ObjString **n = calloc(icap ? icap : 1, sizeof *n);
  if (!n) abort();
  for (int i = 0; i < icap; i++) if (interned[i] && interned[i]->obj.mark) {
    uint32_t j = interned[i]->hash & (icap - 1);
    while (n[j]) j = (j + 1) & (icap - 1);
    n[j] = interned[i]; live++;
  }
  free(interned); interned = n; icount = live;
  // Closures read their function while being freed, so they go first.
  Obj *dead = NULL, **p = &all;
  while (*p) {
    Obj *o = *p;
    if (o->mark) { o->mark = 0; p = &o->next; }
    else { *p = o->next; if (o->kind == O_CLOSURE) freeobj(o); else { o->next = dead; dead = o; } }
  }
  while (dead) { Obj *o = dead; dead = o->next; freeobj(o); }
  wv_next_gc = wv_bytes * 2 < (8 << 20) ? (8 << 20) : wv_bytes * 2;
}
