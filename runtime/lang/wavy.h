// Wavy language: values, objects and the embedding API.
#ifndef WAVY_H
#define WAVY_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// ---------------------------------------------------------------- values
// A Value is a 64-bit NaN box: a double, a small constant, or an object pointer.
typedef uint64_t Value;
#define QNAN ((uint64_t)0x7ffc000000000000)
#define SIGN ((uint64_t)0x8000000000000000)
#define V_NULL (QNAN | 1)
#define V_FALSE (QNAN | 2)
#define V_TRUE (QNAN | 3)
#define V_UNDEF (QNAN | 4)
#define V_BOOL(b) ((b) ? V_TRUE : V_FALSE)
#define V_OBJ(o) (SIGN | QNAN | (uint64_t)(uintptr_t)(o))
static inline Value V_NUM(double d) { union { double d; Value v; } u; u.d = d; if (d != d) return (Value)0x7ff8000000000000; return u.v; }
static inline double AS_NUM(Value v) { union { double d; Value v; } u; u.v = v; return u.d; }
#define IS_NUM(v) (((v) & QNAN) != QNAN)
#define IS_NULL(v) ((v) == V_NULL)
#define IS_BOOL(v) (((v) | 1) == V_TRUE)
#define IS_UNDEF(v) ((v) == V_UNDEF)
#define IS_OBJ(v) (((v) & (QNAN | SIGN)) == (QNAN | SIGN))
#define AS_OBJ(v) ((Obj *)(uintptr_t)((v) & ~(SIGN | QNAN)))
#define IS_FALSEY(v) ((v) == V_NULL || (v) == V_FALSE)

typedef enum { O_STRING, O_LIST, O_MAP, O_RANGE, O_FN, O_CLOSURE, O_UPVAL, O_NATIVE, O_TYPE, O_INSTANCE, O_BOUND, O_MODULE, O_HANDLE } ObjKind;

typedef struct Obj { uint8_t kind, mark; struct Obj *next; } Obj;
typedef struct ObjString { Obj obj; uint32_t hash; int len; int ulen; bool interned; char s[]; } ObjString;
typedef struct { Obj obj; int count, cap; Value *v; } ObjList;
typedef struct { Value key, val; } Entry;
typedef struct { Obj obj; int count, used, cap, icap; Entry *e; int32_t *idx; } ObjMap;
typedef struct { Obj obj; double a, b; } ObjRange;

struct ObjModule;
typedef struct {
  Obj obj; int arity, required, upvals; ObjString *name; struct ObjModule *mod;
  uint8_t *code; int *lines; int count, cap; Value *k; int kcount, kcap;
} ObjFn;
typedef struct ObjUpval { Obj obj; Value *loc; Value closed; struct ObjUpval *next; } ObjUpval;
typedef struct { Obj obj; ObjFn *fn; ObjUpval *up[]; } ObjClosure;
// args[-1] is the receiver for methods. Failure is reported with wv_error().
typedef Value (*NativeFn)(int argc, Value *args);
typedef struct { Obj obj; NativeFn fn; const char *name; int min, max; } ObjNative;
typedef struct ObjType { Obj obj; ObjString *name; struct ObjType *super; ObjMap *methods; } ObjType;
typedef struct { Obj obj; ObjType *type; ObjMap *fields; } ObjInstance;
typedef struct { Obj obj; Value recv; Value method; } ObjBound;
typedef struct ObjModule { Obj obj; ObjString *path; ObjMap *names; Value *slots; ObjString **slotnames; uint8_t *declared; int *firstline; int count, cap; } ObjModule;
// A resource owned by C code (surface, terminal, process ...).
typedef struct HandleKind { const char *name; void (*free)(void *); ObjMap *methods; struct HandleKind *next; } HandleKind;
typedef struct { Obj obj; HandleKind *kind; void *ptr; } ObjHandle;

static inline bool is_kind(Value v, ObjKind k) { return IS_OBJ(v) && AS_OBJ(v)->kind == k; }
#define IS_STR(v) is_kind(v, O_STRING)
#define IS_LIST(v) is_kind(v, O_LIST)
#define IS_MAP(v) is_kind(v, O_MAP)
#define AS_STR(v) ((ObjString *)AS_OBJ(v))
#define AS_CSTR(v) (AS_STR(v)->s)
#define AS_LIST(v) ((ObjList *)AS_OBJ(v))
#define AS_MAP(v) ((ObjMap *)AS_OBJ(v))

// ---------------------------------------------------------------- core.c
extern size_t wv_bytes, wv_next_gc;
void *wv_realloc(void *p, size_t oldn, size_t newn);
Obj *wv_newobj(size_t size, ObjKind kind);
ObjString *wv_str(const char *s, int len);
Value wv_cstr(const char *s);
Value wv_fmt(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
ObjList *wv_list(void);
void wv_push_item(ObjList *l, Value v);
ObjMap *wv_map(void);
bool wv_map_get(ObjMap *m, Value k, Value *out);
void wv_map_set(ObjMap *m, Value k, Value v);
bool wv_map_del(ObjMap *m, Value k);
void wv_set(ObjMap *m, const char *k, Value v);
Value wv_get(ObjMap *m, const char *k);
bool wv_equal(Value a, Value b);
Value wv_tostr(Value v);
const char *wv_typename(Value v);
int utf8_len(const char *s, int n);
int utf8_off(const char *s, int n, int idx);
int utf8_decode(const char *s, int n, uint32_t *cp);
int utf8_encode(uint32_t cp, char *out);
int str_ulen(ObjString *s);
void wv_collect(void);
void wv_keep(Value v); // permanent GC root
Value wv_handle(HandleKind *k, void *ptr);
void *wv_unhandle(Value v, HandleKind *k); // NULL when v is another kind
void wv_method(HandleKind *k, const char *name, NativeFn fn, int min, int max);

// ---------------------------------------------------------------- compiler.c
ObjFn *wv_compile(const char *src, ObjModule *mod); // NULL on error, message in wv_errbuf
extern char wv_errbuf[1024];
int wv_slot(ObjModule *m, ObjString *name, int line);

// ---------------------------------------------------------------- vm.c
typedef struct { ObjClosure *cl; uint8_t *ip; Value *slots; } Frame;
typedef struct { int frame; Value *top; uint8_t *ip; } Handler;
#define FRAMES_MAX 400
#define STACK_MAX (FRAMES_MAX * 96)
#define HANDLERS_MAX 256
typedef struct {
  Value stack[STACK_MAX]; Value *top;
  Frame frames[FRAMES_MAX]; int nframes;
  Handler handlers[HANDLERS_MAX]; int nhandlers;
  ObjUpval *open; ObjMap *builtins, *modules;
  ObjMap *m_string, *m_list, *m_map;
  bool failed, fatal /* skip catch blocks */; Value error; char trace[2048];
  double deadline; int ticks;
} VM;
extern VM vm;
extern char wv_libdir[256];
void wv_init(void);
Value wv_error(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
bool wv_call(Value fn, int argc, const Value *args, Value *out);
bool wv_run_source(const char *src, const char *path, Value *out);
bool wv_run_file(const char *path, Value *out);
void wv_def(ObjMap *m, const char *name, NativeFn fn, int min, int max);
ObjMap *wv_module(const char *name); // native module visible as a builtin name
double wv_now(void);

// ---------------------------------------------------------------- stdlib.c
void wv_open_std(void);
char *wv_readfile(const char *path, size_t *len, size_t limit);
// argument helpers: report an error and return false on mismatch
bool arg_num(Value *a, int i, double *out);
bool arg_int(Value *a, int i, int *out);
bool arg_str(Value *a, int i, ObjString **out);
#define NUM(i, name) double name; if (!arg_num(args, i, &name)) return V_NULL
#define INT(i, name) int name; if (!arg_int(args, i, &name)) return V_NULL
#define STR(i, name) ObjString *name; if (!arg_str(args, i, &name)) return V_NULL
#define OPTNUM(i, name, def) double name = def; if (argc > i && !IS_NULL(args[i]) && !arg_num(args, i, &name)) return V_NULL

enum {
  OP_CONST, OP_NULL, OP_TRUE, OP_FALSE, OP_INT8, OP_POP, OP_DUP, OP_DUP2,
  OP_GETL, OP_SETL, OP_GETG, OP_SETG, OP_DEFG, OP_GETU, OP_SETU,
  OP_GETP, OP_SETP, OP_GETI, OP_SETI,
  OP_EQ, OP_NE, OP_LT, OP_LE, OP_GT, OP_GE, OP_ADD, OP_SUB, OP_MUL, OP_DIV, OP_MOD,
  OP_BAND, OP_BOR, OP_BXOR, OP_SHL, OP_SHR, OP_BNOT, OP_NOT, OP_NEG, OP_IN,
  OP_JMP, OP_JIF, OP_JIT, OP_AND, OP_OR, OP_ELVIS, OP_JNN, OP_LOOP,
  OP_CALL, OP_INVOKE, OP_CLOSURE, OP_CLOSEUP, OP_RET,
  OP_LIST, OP_APPEND, OP_MAP, OP_MAPSET, OP_RANGE, OP_ITER, OP_CONCAT,
  OP_TYPE, OP_INHERIT, OP_METHOD, OP_SUPER, OP_TRY, OP_POPTRY, OP_THROW, OP_USE,
};
#endif
