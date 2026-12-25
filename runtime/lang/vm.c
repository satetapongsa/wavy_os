// Bytecode interpreter.
#include "wavy.h"
#include <math.h>
#include <stdarg.h>
#include <time.h>

VM vm;
char wv_libdir[256] = "/system/lib";

double wv_now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec / 1e9; }

static void tracehere(void) {
  int n = 0; vm.trace[0] = 0;
  for (int i = vm.nframes - 1; i >= 0 && n < (int)sizeof vm.trace - 200; i--) {
    ObjFn *f = vm.frames[i].cl->fn; int off = (int)(vm.frames[i].ip - f->code) - 1;
    n += snprintf(vm.trace + n, sizeof vm.trace - n, "  %.80s:%d %.60s()\n", f->mod->path ? f->mod->path->s : "?", off >= 0 && off < f->count ? f->lines[off] : 0, f->name ? f->name->s : "fn");
  }
}
Value wv_error(const char *fmt, ...) {
  char b[900]; va_list ap; va_start(ap, fmt); vsnprintf(b, sizeof b, fmt, ap); va_end(ap);
  vm.failed = true;
  if (vm.nframes) {
    Frame *f = &vm.frames[vm.nframes - 1]; int off = (int)(f->ip - f->cl->fn->code) - 1;
    const char *p = f->cl->fn->mod->path ? f->cl->fn->mod->path->s : "?", *base = strrchr(p, '/');
    vm.error = wv_fmt("%s (%s:%d)", b, base ? base + 1 : p, off >= 0 && off < f->cl->fn->count ? f->cl->fn->lines[off] : 0);
  } else vm.error = wv_cstr(b);
  tracehere(); return V_NULL;
}
void wv_def(ObjMap *m, const char *name, NativeFn fn, int min, int max) {
  ObjNative *n = (ObjNative *)wv_newobj(sizeof(ObjNative), O_NATIVE); n->fn = fn; n->name = name; n->min = min; n->max = max; wv_set(m, name, V_OBJ(n));
}
ObjMap *wv_module(const char *name) {
  Value v = wv_get(vm.builtins, name);
  if (IS_MAP(v)) return AS_MAP(v);
  ObjMap *m = wv_map(); wv_set(vm.builtins, name, V_OBJ(m)); return m;
}
static inline void push(Value v) { *vm.top++ = v; }
static inline Value pop(void) { return *--vm.top; }

static ObjUpval *capture(Value *loc) {
  ObjUpval **p = &vm.open;
  while (*p && (*p)->loc > loc) p = &(*p)->next;
  if (*p && (*p)->loc == loc) return *p;
  ObjUpval *u = (ObjUpval *)wv_newobj(sizeof(ObjUpval), O_UPVAL);
  u->loc = loc; u->closed = V_NULL; u->next = *p; *p = u; return u;
}
static void closeups(Value *last) {
  while (vm.open && vm.open->loc >= last) { ObjUpval *u = vm.open; u->closed = *u->loc; u->loc = &u->closed; vm.open = u->next; u->next = NULL; }
}
static bool enter(ObjClosure *c, int argc) {
  ObjFn *f = c->fn;
  if (argc < f->required || argc > f->arity) {
    if (f->required == f->arity) wv_error("%s() ต้องการค่า %d ตัว แต่ได้ %d (expects %d arguments, got %d)", f->name ? f->name->s : "fn", f->arity, argc, f->arity, argc);
    else wv_error("%s() expects %d to %d arguments, got %d", f->name ? f->name->s : "fn", f->required, f->arity, argc);
    return false;
  }
  if (vm.nframes == FRAMES_MAX || vm.top - vm.stack > STACK_MAX - 700) { wv_error("เรียกซ้อนกันลึกเกินไป (stack overflow)"); return false; }
  while (argc++ < f->arity) push(V_NULL);
  Frame *fr = &vm.frames[vm.nframes++]; fr->cl = c; fr->ip = f->code; fr->slots = vm.top - f->arity - 1; return true;
}
static bool callnative(ObjNative *n, int argc) {
  if (argc < n->min || (n->max >= 0 && argc > n->max)) {
    wv_error("%s() ได้ค่า %d ตัว แต่ต้องการ %d (got %d arguments, expects %s%d)", n->name, argc, n->min, argc, n->min == n->max ? "" : "at least ", n->min); return false;
  }
  if (vm.top - vm.stack > STACK_MAX - 700) { wv_error("stack overflow"); return false; }
  Value r = n->fn(argc, vm.top - argc);
  if (vm.failed) return false;
  vm.top -= argc + 1; push(r); return true;
}
static bool findmethod(ObjType *t, ObjString *name, Value *out) { return wv_map_get(t->methods, V_OBJ(name), out); }
static bool callvalue(Value f, int argc) {
  if (IS_OBJ(f)) switch (AS_OBJ(f)->kind) {
    case O_CLOSURE: return enter((ObjClosure *)AS_OBJ(f), argc);
    case O_NATIVE: return callnative((ObjNative *)AS_OBJ(f), argc);
    case O_BOUND: { ObjBound *b = (ObjBound *)AS_OBJ(f); vm.top[-argc - 1] = b->recv; return callvalue(b->method, argc); }
    case O_TYPE: {
      ObjType *t = (ObjType *)AS_OBJ(f); ObjInstance *o = (ObjInstance *)wv_newobj(sizeof(ObjInstance), O_INSTANCE);
      o->type = t; o->fields = wv_map(); vm.top[-argc - 1] = V_OBJ(o); Value init;
      if (findmethod(t, wv_str("init", 4), &init)) return callvalue(init, argc);
      if (argc) { wv_error("%s has no init, so it takes no arguments", t->name->s); return false; }
      return true;
    }
  }
  wv_error("เรียกใช้ %s แบบฟังก์ชันไม่ได้ (%s is not callable)", wv_typename(f), wv_typename(f)); return false;
}
static ObjMap *kindmethods(Value v) {
  if (IS_OBJ(v)) switch (AS_OBJ(v)->kind) {
    case O_STRING: return vm.m_string; case O_LIST: return vm.m_list; case O_MAP: return vm.m_map; case O_HANDLE: return ((ObjHandle *)AS_OBJ(v))->kind->methods;
  }
  return NULL;
}
static bool modget(ObjModule *m, ObjString *n, Value *out) {
  Value s; if (!wv_map_get(m->names, V_OBJ(n), &s)) return false;
  *out = m->slots[(int)AS_NUM(s)]; return !IS_UNDEF(*out);
}
static bool invoke(ObjString *name, int argc) {
  Value r = vm.top[-argc - 1], f;
  if (IS_OBJ(r)) {
    if (AS_OBJ(r)->kind == O_INSTANCE) {
      ObjInstance *o = (ObjInstance *)AS_OBJ(r);
      if (wv_map_get(o->fields, V_OBJ(name), &f)) { vm.top[-argc - 1] = f; return callvalue(f, argc); }
      if (findmethod(o->type, name, &f)) return callvalue(f, argc);
    } else if (AS_OBJ(r)->kind == O_MODULE) {
      if (modget((ObjModule *)AS_OBJ(r), name, &f)) { vm.top[-argc - 1] = f; return callvalue(f, argc); }
    } else {
      if (AS_OBJ(r)->kind == O_MAP && wv_map_get(AS_MAP(r), V_OBJ(name), &f)) { vm.top[-argc - 1] = f; return callvalue(f, argc); }
      ObjMap *m = kindmethods(r);
      if (m && wv_map_get(m, V_OBJ(name), &f)) return callvalue(f, argc);
    }
  }
  wv_error("%s ไม่มีคำสั่ง '%s' (%s has no method '%s')", wv_typename(r), name->s, wv_typename(r), name->s); return false;
}
static bool getprop(Value r, ObjString *name, Value *out) {
  if (IS_OBJ(r)) switch (AS_OBJ(r)->kind) {
    case O_MAP: if (!wv_map_get(AS_MAP(r), V_OBJ(name), out)) *out = V_NULL; return true;
    case O_INSTANCE: {
      ObjInstance *o = (ObjInstance *)AS_OBJ(r); Value f;
      if (wv_map_get(o->fields, V_OBJ(name), out)) return true;
      if (findmethod(o->type, name, &f)) { ObjBound *b = (ObjBound *)wv_newobj(sizeof(ObjBound), O_BOUND); b->recv = r; b->method = f; *out = V_OBJ(b); return true; }
      *out = V_NULL; return true; // a missing field reads as null, the same as in a map
    }
    case O_MODULE: if (modget((ObjModule *)AS_OBJ(r), name, out)) return true; wv_error("module has no '%s'", name->s); return false;
    case O_TYPE: if (name->len == 4 && !memcmp(name->s, "name", 4)) { *out = V_OBJ(((ObjType *)AS_OBJ(r))->name); return true; }
  }
  wv_error("อ่าน '%s' จาก %s ไม่ได้ (cannot read '%s' of %s)", name->s, wv_typename(r), name->s, wv_typename(r)); return false;
}
static bool index_of(Value i, int n, int *out) {
  if (!IS_NUM(i)) { wv_error("ตำแหน่งต้องเป็นตัวเลข ไม่ใช่ %s (index must be a number)", wv_typename(i)); return false; }
  double d = floor(AS_NUM(i)); if (d < 0) d += n;
  if (!(d >= 0 && d < n)) { wv_error("ตำแหน่ง %g อยู่นอกรายการที่มี %d ตัว (index out of range)", AS_NUM(i), n); return false; }
  *out = (int)d; return true;
}
static bool getindex(Value r, Value i, Value *out) {
  int k;
  if (IS_LIST(r)) { if (!index_of(i, AS_LIST(r)->count, &k)) return false; *out = AS_LIST(r)->v[k]; return true; }
  if (IS_MAP(r)) { if (!wv_map_get(AS_MAP(r), i, out)) *out = V_NULL; return true; }
  if (IS_STR(r)) {
    ObjString *s = AS_STR(r); int u = str_ulen(s); if (!index_of(i, u, &k)) return false;
    if (u == s->len) { *out = V_OBJ(wv_str(s->s + k, 1)); return true; }
    int o = utf8_off(s->s, s->len, k); uint32_t cp; *out = V_OBJ(wv_str(s->s + o, utf8_decode(s->s + o, s->len - o, &cp))); return true;
  }
  if (is_kind(r, O_INSTANCE) && IS_STR(i)) { if (!wv_map_get(((ObjInstance *)AS_OBJ(r))->fields, i, out)) *out = V_NULL; return true; }
  wv_error("ใช้ [ ] กับ %s ไม่ได้ (cannot index %s)", wv_typename(r), wv_typename(r)); return false;
}
static bool setindex(Value r, Value i, Value v) {
  int k;
  if (IS_LIST(r)) { if (!index_of(i, AS_LIST(r)->count, &k)) return false; AS_LIST(r)->v[k] = v; return true; }
  if (IS_MAP(r)) { wv_map_set(AS_MAP(r), i, v); return true; }
  if (is_kind(r, O_INSTANCE) && IS_STR(i)) { wv_map_set(((ObjInstance *)AS_OBJ(r))->fields, i, v); return true; }
  wv_error("cannot assign into %s", wv_typename(r)); return false;
}
static bool contains(Value x, Value c, bool *out) {
  if (IS_LIST(c)) { ObjList *l = AS_LIST(c); for (int i = 0; i < l->count; i++) if (wv_equal(l->v[i], x)) { *out = true; return true; } *out = false; return true; }
  if (IS_MAP(c)) { Value v; *out = wv_map_get(AS_MAP(c), x, &v); return true; }
  if (IS_STR(c) && IS_STR(x)) { *out = memmem(AS_CSTR(c), AS_STR(c)->len, AS_CSTR(x), AS_STR(x)->len) != NULL; return true; }
  if (is_kind(c, O_RANGE) && IS_NUM(x)) { ObjRange *r = (ObjRange *)AS_OBJ(c); *out = AS_NUM(x) >= r->a && AS_NUM(x) < r->b; return true; }
  wv_error("cannot use 'in' with %s", wv_typename(c)); return false;
}
static Value concat(int n) {
  size_t len = 0; Value *p = vm.top - n;
  for (int i = 0; i < n; i++) { p[i] = wv_tostr(p[i]); len += AS_STR(p[i])->len; }
  if (len > 256 << 20) return wv_error("string too large");
  char tmp[512], *b = len < sizeof tmp ? tmp : malloc(len + 1); if (!b) abort();
  size_t o = 0; for (int i = 0; i < n; i++) { memcpy(b + o, AS_CSTR(p[i]), AS_STR(p[i])->len); o += AS_STR(p[i])->len; }
  Value r = V_OBJ(wv_str(b, (int)len)); if (b != tmp) free(b);
  return r;
}
static bool usemodule(ObjString *name, Value *out);

#define SAFEPOINT() do { if (wv_bytes > wv_next_gc) wv_collect(); if (++vm.ticks > 20000) { vm.ticks = 0; if (vm.deadline && wv_now() > vm.deadline) { vm.deadline = 0; wv_error("โปรแกรมทำงานนานเกินไปจึงถูกหยุด (stopped: took too long)"); vm.fatal = true; goto fail; } } } while (0)

static bool run(int base) {
  int hbase = vm.nhandlers;
  Frame *f; uint8_t *ip; Value *k, *slots;
#define LOAD() do { f = &vm.frames[vm.nframes - 1]; ip = f->ip; k = f->cl->fn->k; slots = f->slots; } while (0)
#define SAVE() (f->ip = ip)
#define R16() (ip += 2, (ip[-2] << 8) | ip[-1])
#define FAIL_IF(c) do { SAVE(); if (c) goto fail; } while (0)
  LOAD();
  for (;;) switch (*ip++) {
    case OP_CONST: { int i = R16(); push(k[i]); break; }
    case OP_NULL: push(V_NULL); break; case OP_TRUE: push(V_TRUE); break; case OP_FALSE: push(V_FALSE); break;
    case OP_INT8: push(V_NUM(*ip++)); break;
    case OP_POP: vm.top--; break;
    case OP_DUP: push(vm.top[-1]); break;
    case OP_DUP2: { Value a = vm.top[-2], b = vm.top[-1]; push(a); push(b); break; }
    case OP_GETL: push(slots[*ip++]); break;
    case OP_SETL: slots[*ip++] = vm.top[-1]; break;
    case OP_GETG: { int i = R16(); Value v = f->cl->fn->mod->slots[i];
      if (IS_UNDEF(v)) { SAVE(); wv_error("ใช้ '%s' ก่อนกำหนดค่า (used before it is defined)", f->cl->fn->mod->slotnames[i]->s); goto fail; } push(v); break; }
    case OP_SETG: { int i = R16(); ObjModule *m = f->cl->fn->mod;
      if (!m->declared[i]) { SAVE(); wv_error("cannot reassign builtin '%s'", m->slotnames[i]->s); goto fail; } m->slots[i] = vm.top[-1]; break; }
    case OP_DEFG: { int i = R16(); f->cl->fn->mod->slots[i] = pop(); break; }
    case OP_GETU: push(*f->cl->up[*ip++]->loc); break;
    case OP_SETU: *f->cl->up[*ip++]->loc = vm.top[-1]; break;
    case OP_GETP: { ObjString *n = AS_STR(k[R16()]); Value v; FAIL_IF(!getprop(vm.top[-1], n, &v)); vm.top[-1] = v; break; }
    case OP_SETP: { Value n = k[R16()], r = vm.top[-2]; SAVE();
      if (IS_MAP(r)) wv_map_set(AS_MAP(r), n, vm.top[-1]);
      else if (is_kind(r, O_INSTANCE)) wv_map_set(((ObjInstance *)AS_OBJ(r))->fields, n, vm.top[-1]);
      else if (is_kind(r, O_MODULE)) { Value s; ObjModule *m = (ObjModule *)AS_OBJ(r); if (!wv_map_get(m->names, n, &s)) { wv_error("module has no '%s'", AS_CSTR(n)); goto fail; } m->slots[(int)AS_NUM(s)] = vm.top[-1]; }
      else { wv_error("กำหนดค่า '%s' ให้ %s ไม่ได้ (cannot set '%s' on %s)", AS_CSTR(n), wv_typename(r), AS_CSTR(n), wv_typename(r)); goto fail; }
      vm.top[-2] = vm.top[-1]; vm.top--; break; }
    case OP_GETI: { Value v; FAIL_IF(!getindex(vm.top[-2], vm.top[-1], &v)); vm.top--; vm.top[-1] = v; break; }
    case OP_SETI: { FAIL_IF(!setindex(vm.top[-3], vm.top[-2], vm.top[-1])); vm.top[-3] = vm.top[-1]; vm.top -= 2; break; }
    case OP_EQ: { bool r = wv_equal(vm.top[-2], vm.top[-1]); vm.top--; vm.top[-1] = V_BOOL(r); break; }
    case OP_NE: { bool r = wv_equal(vm.top[-2], vm.top[-1]); vm.top--; vm.top[-1] = V_BOOL(!r); break; }
#define CMP(OPC, op) case OPC: { Value a = vm.top[-2], b = vm.top[-1]; bool r; \
      if (IS_NUM(a) && IS_NUM(b)) r = AS_NUM(a) op AS_NUM(b); \
      else if (IS_STR(a) && IS_STR(b)) r = strcmp(AS_CSTR(a), AS_CSTR(b)) op 0; \
      else { SAVE(); wv_error("เทียบ %s กับ %s ไม่ได้ (cannot compare %s and %s)", wv_typename(a), wv_typename(b), wv_typename(a), wv_typename(b)); goto fail; } \
      vm.top--; vm.top[-1] = V_BOOL(r); break; }
    CMP(OP_LT, <) CMP(OP_LE, <=) CMP(OP_GT, >) CMP(OP_GE, >=)
    case OP_ADD: { Value a = vm.top[-2], b = vm.top[-1];
      if (IS_NUM(a) && IS_NUM(b)) { vm.top--; vm.top[-1] = V_NUM(AS_NUM(a) + AS_NUM(b)); break; }
      SAVE();
      if (IS_STR(a) || IS_STR(b)) { Value r = concat(2); if (vm.failed) goto fail; vm.top--; vm.top[-1] = r; break; }
      if (IS_LIST(a) && IS_LIST(b)) { ObjList *l = wv_list(); for (int i = 0; i < AS_LIST(a)->count; i++) wv_push_item(l, AS_LIST(a)->v[i]); for (int i = 0; i < AS_LIST(b)->count; i++) wv_push_item(l, AS_LIST(b)->v[i]); vm.top--; vm.top[-1] = V_OBJ(l); break; }
      wv_error("บวก %s กับ %s ไม่ได้ (cannot add %s and %s)", wv_typename(a), wv_typename(b), wv_typename(a), wv_typename(b)); goto fail; }
#define ARITH(OPC, EXPR) case OPC: { Value a = vm.top[-2], b = vm.top[-1]; \
      if (!IS_NUM(a) || !IS_NUM(b)) { SAVE(); wv_error("คำนวณ %s กับ %s ไม่ได้ (needs two numbers, got %s and %s)", wv_typename(a), wv_typename(b), wv_typename(a), wv_typename(b)); goto fail; } \
      double x = AS_NUM(a), y = AS_NUM(b); vm.top--; vm.top[-1] = V_NUM(EXPR); break; }
    ARITH(OP_SUB, x - y) ARITH(OP_MUL, x * y) ARITH(OP_DIV, x / y) ARITH(OP_MOD, x - y * floor(x / y))
#define I(v) ((uint32_t)(int64_t)(v))
    ARITH(OP_BAND, I(x) & I(y)) ARITH(OP_BOR, I(x) | I(y)) ARITH(OP_BXOR, I(x) ^ I(y))
    ARITH(OP_SHL, (uint32_t)(I(x) << (I(y) & 31))) ARITH(OP_SHR, I(x) >> (I(y) & 31))
    case OP_BNOT: if (!IS_NUM(vm.top[-1])) { SAVE(); wv_error("needs a number"); goto fail; } vm.top[-1] = V_NUM(~I(AS_NUM(vm.top[-1]))); break;
    case OP_NOT: vm.top[-1] = V_BOOL(IS_FALSEY(vm.top[-1])); break;
    case OP_NEG: if (!IS_NUM(vm.top[-1])) { SAVE(); wv_error("ติดลบได้เฉพาะตัวเลข (cannot negate %s)", wv_typename(vm.top[-1])); goto fail; } vm.top[-1] = V_NUM(-AS_NUM(vm.top[-1])); break;
    case OP_IN: { bool r; FAIL_IF(!contains(vm.top[-2], vm.top[-1], &r)); vm.top--; vm.top[-1] = V_BOOL(r); break; }
    case OP_JMP: { int d = R16(); ip += d; break; }
    case OP_JIF: { int d = R16(); Value v = pop(); if (IS_FALSEY(v)) ip += d; break; }
    case OP_JIT: { int d = R16(); Value v = pop(); if (!IS_FALSEY(v)) ip += d; break; }
    case OP_AND: { int d = R16(); if (IS_FALSEY(vm.top[-1])) ip += d; else vm.top--; break; }
    case OP_OR: { int d = R16(); if (!IS_FALSEY(vm.top[-1])) ip += d; else vm.top--; break; }
    case OP_ELVIS: { int d = R16(); if (!IS_NULL(vm.top[-1])) ip += d; else vm.top--; break; }
    case OP_JNN: { int d = R16(); Value v = pop(); if (!IS_NULL(v)) ip += d; break; }
    case OP_LOOP: { int d = R16(); ip -= d; SAVE(); SAFEPOINT(); break; }
    case OP_CALL: { int n = *ip++; SAVE(); SAFEPOINT(); if (!callvalue(vm.top[-n - 1], n)) goto fail; LOAD(); break; }
    case OP_INVOKE: { ObjString *n = AS_STR(k[R16()]); int c = *ip++; SAVE(); SAFEPOINT(); if (!invoke(n, c)) goto fail; LOAD(); break; }
    case OP_CLOSURE: { ObjFn *fn = (ObjFn *)AS_OBJ(k[R16()]);
      ObjClosure *c = (ObjClosure *)wv_newobj(sizeof(ObjClosure) + fn->upvals * sizeof(ObjUpval *), O_CLOSURE); c->fn = fn;
      for (int i = 0; i < fn->upvals; i++) { int local = *ip++, x = *ip++; c->up[i] = local ? capture(slots + x) : f->cl->up[x]; }
      push(V_OBJ(c)); break; }
    case OP_CLOSEUP: closeups(vm.top - 1); vm.top--; break;
    case OP_RET: {
      Value r = pop(); closeups(slots); vm.nframes--; vm.top = slots; push(r);
      while (vm.nhandlers > hbase && vm.handlers[vm.nhandlers - 1].frame > vm.nframes) vm.nhandlers--;
      if (vm.nframes == base) return true;
      LOAD(); break; }
    case OP_LIST: push(V_OBJ(wv_list())); break;
    case OP_APPEND: wv_push_item(AS_LIST(vm.top[-2]), vm.top[-1]); vm.top--; break;
    case OP_MAP: push(V_OBJ(wv_map())); break;
    case OP_MAPSET: wv_map_set(AS_MAP(vm.top[-3]), vm.top[-2], vm.top[-1]); vm.top -= 2; break;
    case OP_RANGE: { Value a = vm.top[-2], b = vm.top[-1]; if (!IS_NUM(a) || !IS_NUM(b)) { SAVE(); wv_error("ช่วง a..b ต้องเป็นตัวเลข (range needs numbers)"); goto fail; }
      ObjRange *r = (ObjRange *)wv_newobj(sizeof(ObjRange), O_RANGE); r->a = AS_NUM(a); r->b = AS_NUM(b); vm.top--; vm.top[-1] = V_OBJ(r); break; }
    case OP_ITER: {
      Value *it = &slots[*ip++]; int nv = *ip++, d = R16(); Value o = it[0]; int i = (int)AS_NUM(it[1]); Value key = V_NUM(i), val;
      if (is_kind(o, O_RANGE)) { ObjRange *r = (ObjRange *)AS_OBJ(o); double x = r->a + i; if (!(x < r->b)) { ip += d; break; } val = V_NUM(x); }
      else if (IS_LIST(o)) { if (i >= AS_LIST(o)->count) { ip += d; break; } val = AS_LIST(o)->v[i]; }
      else if (IS_MAP(o)) { ObjMap *m = AS_MAP(o); while (i < m->used && IS_UNDEF(m->e[i].key)) i++; if (i >= m->used) { ip += d; break; } key = m->e[i].key; val = nv == 1 ? key : m->e[i].val; }
      else if (IS_STR(o)) { ObjString *s = AS_STR(o); if (i >= s->len) { ip += d; break; } uint32_t cp; int n = utf8_decode(s->s + i, s->len - i, &cp); val = V_OBJ(wv_str(s->s + i, n)); i += n - 1; }
      else { SAVE(); wv_error("วนใน %s ไม่ได้ (cannot loop over %s)", wv_typename(o), wv_typename(o)); goto fail; }
      it[1] = V_NUM(i + 1); if (nv == 2) push(key); push(val); break; }
    case OP_CONCAT: { int n = *ip++; SAVE(); Value r = concat(n); if (vm.failed) goto fail; vm.top -= n; push(r); break; }
    case OP_TYPE: { ObjType *t = (ObjType *)wv_newobj(sizeof(ObjType), O_TYPE); t->name = AS_STR(k[R16()]); t->methods = wv_map(); push(V_OBJ(t)); break; }
    case OP_INHERIT: { Value s = vm.top[-1]; SAVE(); if (!is_kind(s, O_TYPE)) { wv_error("parent must be a type, not %s", wv_typename(s)); goto fail; }
      ObjType *t = (ObjType *)AS_OBJ(vm.top[-2]); t->super = (ObjType *)AS_OBJ(s); ObjMap *m = t->super->methods;
      for (int i = 0; i < m->used; i++) if (!IS_UNDEF(m->e[i].key)) wv_map_set(t->methods, m->e[i].key, m->e[i].val);
      break; }
    case OP_METHOD: { Value n = k[R16()]; wv_map_set(((ObjType *)AS_OBJ(vm.top[-2]))->methods, n, vm.top[-1]); vm.top -= 2; break; }
    case OP_SUPER: { ObjString *n = AS_STR(k[R16()]); int c = *ip++; SAVE(); ObjType *t = (ObjType *)AS_OBJ(pop()); Value m;
      if (!findmethod(t, n, &m)) { wv_error("parent type has no method '%s'", n->s); goto fail; }
      if (!callvalue(m, c)) goto fail;
      LOAD(); break; }
    case OP_TRY: { int d = R16(); if (vm.nhandlers == HANDLERS_MAX) { SAVE(); wv_error("try blocks nested too deeply"); goto fail; } vm.handlers[vm.nhandlers++] = (Handler){vm.nframes, vm.top, ip + d}; break; }
    case OP_POPTRY: vm.nhandlers--; break;
    case OP_THROW: SAVE(); tracehere(); vm.error = pop(); vm.failed = true; goto fail;
    case OP_USE: { Value v; ObjString *n = AS_STR(k[R16()]); FAIL_IF(!usemodule(n, &v)); LOAD(); push(v); break; }
    default: SAVE(); wv_error("corrupt bytecode"); goto fail;
    fail:
      if (vm.nhandlers > hbase && !vm.fatal) {
        Handler h = vm.handlers[--vm.nhandlers]; closeups(h.top); vm.nframes = h.frame; vm.top = h.top; vm.failed = false;
        push(vm.error); vm.error = V_NULL; f = &vm.frames[vm.nframes - 1]; f->ip = h.ip; LOAD(); break;
      }
      vm.nhandlers = hbase; closeups(vm.frames[base].slots); vm.nframes = base; return false;
  }
}
bool wv_call(Value fn, int argc, const Value *args, Value *out) {
  Value *top = vm.top; int base = vm.nframes;
  if (is_kind(fn, O_CLOSURE)) { ObjFn *f = ((ObjClosure *)AS_OBJ(fn))->fn; if (argc > f->arity) argc = f->arity; }
  else if (is_kind(fn, O_BOUND) && is_kind(((ObjBound *)AS_OBJ(fn))->method, O_CLOSURE)) { ObjFn *f = ((ObjClosure *)AS_OBJ(((ObjBound *)AS_OBJ(fn))->method))->fn; if (argc > f->arity) argc = f->arity; }
  if (base > FRAMES_MAX - 4) { wv_error("stack overflow"); return false; }
  push(fn); for (int i = 0; i < argc; i++) push(args[i]);
  bool ok = callvalue(fn, argc);
  if (ok && vm.nframes > base) ok = run(base);
  if (ok && out) *out = vm.top[-1];
  vm.top = top; return ok;
}
static bool runmodule(const char *src, const char *path, ObjModule **out) {
  ObjModule *m = (ObjModule *)wv_newobj(sizeof(ObjModule), O_MODULE); m->path = wv_str(path, (int)strlen(path)); m->names = wv_map();
  ObjFn *fn = wv_compile(src, m);
  if (!fn) { vm.failed = true; vm.error = wv_cstr(wv_errbuf); vm.trace[0] = 0; return false; }
  ObjClosure *c = (ObjClosure *)wv_newobj(sizeof(ObjClosure), O_CLOSURE); c->fn = fn;
  wv_map_set(vm.modules, V_OBJ(m->path), V_OBJ(m));
  if (!wv_call(V_OBJ(c), 0, NULL, NULL)) { wv_map_del(vm.modules, V_OBJ(m->path)); return false; }
  *out = m; return true;
}
static bool usemodule(ObjString *name, Value *out) {
  char path[600]; size_t n; char *src = NULL;
  if (strchr(name->s, '/') || strchr(name->s, '.')) { // relative to the file that asks
    const char *me = vm.frames[vm.nframes - 1].cl->fn->mod->path->s, *sl = strrchr(me, '/');
    if (name->s[0] == '/' || !sl) snprintf(path, sizeof path, "%.500s", name->s); else snprintf(path, sizeof path, "%.*s/%.250s", (int)(sl - me > 300 ? 300 : sl - me), me, name->s);
  } else {
    if (wv_map_get(vm.builtins, V_OBJ(name), out) && IS_MAP(*out)) return true;
    snprintf(path, sizeof path, "%s/%.200s.wv", wv_libdir, name->s);
  }
  if (wv_map_get(vm.modules, wv_cstr(path), out)) return true;
  if (!(src = wv_readfile(path, &n, 4 << 20))) { wv_error("หาโมดูล '%s' ไม่พบ (module not found: %s)", name->s, path); return false; }
  ObjModule *m; bool ok = runmodule(src, path, &m); free(src);
  if (ok) *out = V_OBJ(m);
  return ok;
}
bool wv_run_source(const char *src, const char *path, Value *out) {
  ObjModule *m; if (!runmodule(src, path, &m)) return false;
  if (out) *out = V_OBJ(m);
  return true;
}
bool wv_run_file(const char *path, Value *out) {
  size_t n; char *s = wv_readfile(path, &n, 4 << 20);
  if (!s) { wv_error("เปิดไฟล์ '%s' ไม่ได้ (cannot open file)", path); return false; }
  bool ok = wv_run_source(s, path, out); free(s); return ok;
}
void wv_init(void) {
  vm.top = vm.stack; vm.error = V_NULL;
  vm.builtins = wv_map(); vm.modules = wv_map(); vm.m_string = wv_map(); vm.m_list = wv_map(); vm.m_map = wv_map();
  wv_open_std();
}
