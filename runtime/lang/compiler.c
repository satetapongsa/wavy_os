// Lexer and single-pass compiler: Wavy source -> bytecode.
#include "wavy.h"
#include <math.h>
#include <stdarg.h>

char wv_errbuf[1024];

typedef enum {
  T_EOF, T_ERR, T_NUM, T_STR, T_ISTR /* string part followed by {expr} */, T_NAME,
  T_LP, T_RP, T_LB, T_RB, T_LC, T_RC, T_COMMA, T_DOT, T_DOTS, T_COLON, T_SEMI, T_QM, T_QQ, T_ARROW,
  T_PLUS, T_MINUS, T_STAR, T_SLASH, T_PCT, T_AMP, T_PIPE, T_CARET, T_TILDE, T_SHL, T_SHR,
  T_ASSIGN, T_PLUSA, T_MINUSA, T_STARA, T_SLASHA, T_EQ, T_NE, T_LT, T_LE, T_GT, T_GE, T_BANG,
  K_LET, K_FN, K_IF, K_ELSE, K_WHILE, K_FOR, K_IN, K_RETURN, K_TRUE, K_FALSE, K_NULL, K_AND, K_OR, K_NOT,
  K_BREAK, K_CONTINUE, K_TYPE, K_TRY, K_CATCH, K_THROW, K_USE, K_AS, K_MATCH, K_SELF, K_SUPER,
} Tok;
// Every keyword has a Thai spelling; both can be mixed in one program.
static const struct { const char *s; Tok t; } keywords[] = {
  {"let", K_LET}, {"ให้", K_LET}, {"fn", K_FN}, {"งาน", K_FN}, {"if", K_IF}, {"ถ้า", K_IF}, {"else", K_ELSE}, {"ไม่งั้น", K_ELSE},
  {"while", K_WHILE}, {"ขณะที่", K_WHILE}, {"for", K_FOR}, {"วน", K_FOR}, {"in", K_IN}, {"ใน", K_IN}, {"return", K_RETURN}, {"คืนค่า", K_RETURN},
  {"true", K_TRUE}, {"จริง", K_TRUE}, {"false", K_FALSE}, {"เท็จ", K_FALSE}, {"null", K_NULL}, {"ว่าง", K_NULL},
  {"and", K_AND}, {"และ", K_AND}, {"or", K_OR}, {"หรือ", K_OR}, {"not", K_NOT}, {"ไม่", K_NOT}, {"break", K_BREAK}, {"หยุด", K_BREAK},
  {"continue", K_CONTINUE}, {"ข้าม", K_CONTINUE}, {"type", K_TYPE}, {"แบบ", K_TYPE}, {"try", K_TRY}, {"ลอง", K_TRY}, {"catch", K_CATCH}, {"ดักจับ", K_CATCH},
  {"throw", K_THROW}, {"โยน", K_THROW}, {"use", K_USE}, {"ใช้", K_USE}, {"as", K_AS}, {"เป็น", K_AS}, {"match", K_MATCH}, {"เทียบ", K_MATCH},
  {"self", K_SELF}, {"ตัวเอง", K_SELF}, {"super", K_SUPER}, {"ตัวแม่", K_SUPER},
};

typedef struct { Tok t; const char *s; int n, line; bool nl; Value v; } Token;
typedef struct { ObjString *name; int depth; bool captured; } Local;
typedef struct { uint8_t index; bool local; } Up;
typedef struct Loop { struct Loop *outer; int start, depth, tries; int breaks[128]; int nbreaks; } Loop;
typedef enum { F_SCRIPT, F_FN, F_METHOD, F_INIT } FnKind;
typedef struct Comp { struct Comp *outer; ObjFn *fn; FnKind kind; Local locals[256]; int nlocals, depth, tries; Up ups[256]; Loop *loop; } Comp;

static struct { const char *p; int line; int braces[16], ninterp, depth; } lx;
static Token cur, prev;
static bool bad;
static Comp *C;
static ObjModule *M;
static bool insuper; // inside a type that extends another

static void err_at(int line, const char *fmt, ...) {
  if (bad) return;
  bad = true;
  int n = snprintf(wv_errbuf, sizeof wv_errbuf, "%s:%d: ", M->path ? M->path->s : "?", line);
  if (n > 600) n = 600;
  va_list ap; va_start(ap, fmt); vsnprintf(wv_errbuf + n, sizeof wv_errbuf - n, fmt, ap); va_end(ap);
}

// ---------------------------------------------------------------- lexer
static bool isname(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' || (c >= '0' && c <= '9') || (uint8_t)c >= 0x80; }
static Token tk(Tok t, const char *s, bool nl) { Token k = {t, s, (int)(lx.p - s), lx.line, nl, V_NULL}; return k; }

static Token lexstr(bool nl) { // after the opening quote, or after the } that ends an interpolation
  const char *s = lx.p; int startline = lx.line;
  char *buf = NULL; size_t n = 0, cap = 0;
#define PUT(c) do { if (n + 8 > cap) { cap = cap ? cap * 2 : 64; buf = realloc(buf, cap); if (!buf) abort(); } buf[n++] = (c); } while (0)
  Tok t = T_STR;
  for (;;) {
    char c = *lx.p;
    if (!c) { free(buf); err_at(startline, "ข้อความไม่มีเครื่องหมาย \" ปิดท้าย (unterminated string)"); return tk(T_EOF, s, nl); }
    lx.p++;
    if (c == '"') break;
    if (c == '{') {
      if (lx.ninterp == 16) { err_at(lx.line, "string interpolation nested too deeply"); break; }
      lx.braces[lx.ninterp++] = lx.depth; t = T_ISTR; break;
    }
    if (c == '\n') lx.line++;
    if (c == '\\') {
      c = *lx.p; if (!c) continue;
      lx.p++;
      switch (c) {
        case 'n': PUT('\n'); break; case 't': PUT('\t'); break; case 'r': PUT('\r'); break; case 'e': PUT(27); break; case '0': PUT(0); break;
        case 'u': { // \u{1F30A}
          uint32_t cp = 0; if (*lx.p == '{') { lx.p++; while (*lx.p && *lx.p != '}') { char h = *lx.p++; cp = cp * 16 + (h <= '9' ? h - '0' : (h | 32) - 'a' + 10); } if (*lx.p) lx.p++; }
          char o[4]; int k = utf8_encode(cp, o); for (int i = 0; i < k; i++) PUT(o[i]); break;
        }
        default: PUT(c);
      }
      continue;
    }
    PUT(c);
  }
  Token k = tk(t, s, nl); k.line = startline; k.v = V_OBJ(wv_str(buf ? buf : "", (int)n)); free(buf); return k;
}
static Token lex(void) {
  bool nl = false;
  for (;;) {
    char c = *lx.p;
    if (c == '\n') { nl = true; lx.line++; lx.p++; }
    else if (c == ' ' || c == '\t' || c == '\r') lx.p++;
    else if (c == '#' || (c == '/' && lx.p[1] == '/')) while (*lx.p && *lx.p != '\n') lx.p++;
    else if (c == '/' && lx.p[1] == '*') { lx.p += 2; while (*lx.p && !(*lx.p == '*' && lx.p[1] == '/')) if (*lx.p++ == '\n') lx.line++; if (*lx.p) lx.p += 2; }
    else break;
  }
  const char *s = lx.p; char c = *s;
  if (!c) return tk(T_EOF, s, true);
  if (c >= '0' && c <= '9') {
    Token k;
    if (c == '0' && (s[1] == 'x' || s[1] == 'b')) { char *e; uint64_t v = strtoull(s + 2, &e, s[1] == 'x' ? 16 : 2); lx.p = e; k = tk(T_NUM, s, nl); k.v = V_NUM((double)v); return k; }
    while (*lx.p >= '0' && *lx.p <= '9') lx.p++;
    if (*lx.p == '.' && lx.p[1] >= '0' && lx.p[1] <= '9') { lx.p++; while (*lx.p >= '0' && *lx.p <= '9') lx.p++; }
    if ((*lx.p | 32) == 'e' && (lx.p[1] == '-' || (lx.p[1] >= '0' && lx.p[1] <= '9'))) { lx.p += 2; while (*lx.p >= '0' && *lx.p <= '9') lx.p++; }
    k = tk(T_NUM, s, nl);
    char tmp[64]; int n = k.n < 63 ? k.n : 63; memcpy(tmp, s, n); tmp[n] = 0; k.v = V_NUM(strtod(tmp, NULL)); return k;
  }
  if (isname(c)) {
    while (isname(*lx.p)) lx.p++;
    Token k = tk(T_NAME, s, nl);
    if (k.n > 120) err_at(lx.line, "name is too long"); // names must be interned
    for (size_t i = 0; i < sizeof keywords / sizeof *keywords; i++)
      if ((int)strlen(keywords[i].s) == k.n && !memcmp(keywords[i].s, s, k.n)) { k.t = keywords[i].t; break; }
    return k;
  }
  lx.p++;
  char d = *lx.p;
#define TWO(ch, a, b) do { if (d == (ch)) { lx.p++; return tk(a, s, nl); } return tk(b, s, nl); } while (0)
  switch (c) {
    case '"': return lexstr(nl);
    case '\'': { // raw string: no escapes, no interpolation
      int l0 = lx.line; const char *b = lx.p;
      while (*lx.p && *lx.p != '\'') if (*lx.p++ == '\n') lx.line++;
      if (!*lx.p) { err_at(l0, "ข้อความไม่มีเครื่องหมาย ' ปิดท้าย (unterminated string)"); return tk(T_EOF, s, nl); }
      Value v = V_OBJ(wv_str(b, (int)(lx.p - b))); lx.p++;
      Token k = tk(T_STR, s, nl); k.v = v; k.line = l0; return k;
    }
    case '(': return tk(T_LP, s, nl); case ')': return tk(T_RP, s, nl);
    case '[': return tk(T_LB, s, nl); case ']': return tk(T_RB, s, nl);
    case '{': lx.depth++; return tk(T_LC, s, nl);
    case '}':
      if (lx.ninterp && lx.braces[lx.ninterp - 1] == lx.depth) { lx.ninterp--; Token k = lexstr(nl); k.nl = false; if (k.t == T_STR) k.t = T_ERR; return k; }
      lx.depth--; return tk(T_RC, s, nl);
    case ',': return tk(T_COMMA, s, nl); case ':': return tk(T_COLON, s, nl); case ';': return tk(T_SEMI, s, nl);
    case '.': TWO('.', T_DOTS, T_DOT);
    case '?': TWO('?', T_QQ, T_QM);
    case '+': TWO('=', T_PLUSA, T_PLUS); case '-': TWO('=', T_MINUSA, T_MINUS);
    case '*': TWO('=', T_STARA, T_STAR); case '/': TWO('=', T_SLASHA, T_SLASH);
    case '%': return tk(T_PCT, s, nl); case '^': return tk(T_CARET, s, nl); case '~': return tk(T_TILDE, s, nl);
    case '&': TWO('&', K_AND, T_AMP); case '|': TWO('|', K_OR, T_PIPE);
    case '=': if (d == '>') { lx.p++; return tk(T_ARROW, s, nl); } TWO('=', T_EQ, T_ASSIGN);
    case '!': TWO('=', T_NE, T_BANG);
    case '<': if (d == '<') { lx.p++; return tk(T_SHL, s, nl); } TWO('=', T_LE, T_LT);
    case '>': if (d == '>') { lx.p++; return tk(T_SHR, s, nl); } TWO('=', T_GE, T_GT);
  }
  err_at(lx.line, "อักขระที่ไม่รู้จัก (unexpected character) '%c'", c);
  return tk(T_EOF, s, nl);
}

// ---------------------------------------------------------------- emit helpers
static void advance(void) { prev = cur; cur = bad ? (Token){T_EOF, "", 0, cur.line, true, V_NULL} : lex(); }
static bool check(Tok t) { return cur.t == t; }
static bool accept(Tok t) { if (cur.t != t) return false; advance(); return true; }
static void expect(Tok t, const char *what) {
  if (cur.t == t) { advance(); return; }
  if (cur.t == T_EOF) err_at(cur.line, "จบไฟล์ก่อนเวลา ต้องมี %s (expected %s at end of file)", what, what);
  else err_at(cur.line, "ต้องมี %s แต่พบ '%.*s' (expected %s)", what, cur.n > 30 ? 30 : cur.n, cur.s, what);
}
static void emit(int b) {
  ObjFn *f = C->fn;
  if (f->count == f->cap) {
    f->cap = f->cap ? f->cap * 2 : 32;
    f->code = realloc(f->code, f->cap); f->lines = realloc(f->lines, f->cap * sizeof(int));
    if (!f->code || !f->lines) abort();
  }
  f->lines[f->count] = prev.line; f->code[f->count++] = (uint8_t)b;
}
static void emit2(int a, int b) { emit(a); emit(b); }
static void emit16(int op, int v) { emit(op); emit(v >> 8 & 255); emit(v & 255); }
static int konst(Value v) {
  ObjFn *f = C->fn;
  for (int i = f->kcount - 1; i >= 0 && i > f->kcount - 200; i--) if (f->k[i] == v) return i;
  if (f->kcount == 65535) { err_at(prev.line, "too many constants in one function"); return 0; }
  if (f->kcount == f->kcap) { f->kcap = f->kcap ? f->kcap * 2 : 16; f->k = realloc(f->k, f->kcap * sizeof(Value)); if (!f->k) abort(); }
  f->k[f->kcount] = v; return f->kcount++;
}
static int jump(int op) { emit16(op, 0xffff); return C->fn->count - 2; }
static void patch(int at) {
  int d = C->fn->count - at - 2;
  if (d > 65535) { err_at(prev.line, "function too large"); return; }
  C->fn->code[at] = d >> 8; C->fn->code[at + 1] = d & 255;
}
static void loopto(int start) {
  int d = C->fn->count - start + 3;
  if (d > 65535) err_at(prev.line, "loop body too large");
  emit16(OP_LOOP, d);
}
static ObjString *nm(Token t) { return wv_str(t.s, t.n); }

// ---------------------------------------------------------------- scopes
static void begin(void) { C->depth++; }
static void end(void) {
  C->depth--;
  while (C->nlocals && C->locals[C->nlocals - 1].depth > C->depth) { emit(C->locals[C->nlocals - 1].captured ? OP_CLOSEUP : OP_POP); C->nlocals--; }
}
static void addlocal(ObjString *name) {
  if (C->nlocals == 256) { err_at(prev.line, "too many local variables in one function"); return; }
  for (int i = C->nlocals - 1; i >= 0 && C->locals[i].depth == C->depth; i--)
    if (name && C->locals[i].name == name) { err_at(prev.line, "ชื่อ '%s' ถูกประกาศไปแล้ว (already declared in this block)", name->s); return; }
  C->locals[C->nlocals++] = (Local){name, C->depth, false};
}
static int findlocal(Comp *c, ObjString *n) { for (int i = c->nlocals - 1; i >= 0; i--) if (c->locals[i].name == n) return i; return -1; }
static int findup(Comp *c, ObjString *n) {
  if (!c->outer) return -1;
  int i = findlocal(c->outer, n); bool local = i >= 0;
  if (local) c->outer->locals[i].captured = true; else { i = findup(c->outer, n); if (i < 0) return -1; }
  for (int j = 0; j < c->fn->upvals; j++) if (c->ups[j].index == i && c->ups[j].local == local) return j;
  if (c->fn->upvals == 256) { err_at(prev.line, "too many captured variables"); return 0; }
  c->ups[c->fn->upvals] = (Up){(uint8_t)i, local}; return c->fn->upvals++;
}
int wv_slot(ObjModule *m, ObjString *name, int line) {
  Value v;
  if (wv_map_get(m->names, V_OBJ(name), &v)) return (int)AS_NUM(v);
  if (m->count == m->cap) {
    m->cap = m->cap ? m->cap * 2 : 32;
    m->slots = realloc(m->slots, m->cap * sizeof(Value)); m->slotnames = realloc(m->slotnames, m->cap * sizeof *m->slotnames);
    m->declared = realloc(m->declared, m->cap); m->firstline = realloc(m->firstline, m->cap * sizeof(int));
    if (!m->slots || !m->slotnames || !m->declared || !m->firstline) abort();
  }
  int i = m->count++;
  m->slots[i] = V_UNDEF; m->slotnames[i] = name; m->declared[i] = 0; m->firstline[i] = line;
  wv_map_set(m->names, V_OBJ(name), V_NUM(i)); return i;
}

// ---------------------------------------------------------------- expressions
typedef enum { P_NONE, P_ASSIGN, P_COND, P_ELVIS, P_OR, P_AND, P_NOT, P_EQ, P_CMP, P_RANGE, P_BOR, P_BAND, P_SHIFT, P_TERM, P_FACTOR, P_UNARY, P_CALL } Prec;
static void expr(void);
static void exprp(Prec p);
static void block(void);
static void statement(void);
static void function(ObjString *name, FnKind kind);

static void variable(ObjString *n, bool assign) {
  int get, set, arg = findlocal(C, n), line = prev.line;
  bool wide = false;
  if (arg >= 0) { get = OP_GETL; set = OP_SETL; }
  else if ((arg = findup(C, n)) >= 0) { get = OP_GETU; set = OP_SETU; }
  else { arg = wv_slot(M, n, line); get = OP_GETG; set = OP_SETG; wide = true; if (arg > 65535) err_at(line, "too many globals"); }
#define EM(op) do { if (wide) emit16(op, arg); else emit2(op, arg); } while (0)
  if (assign && check(T_ASSIGN)) { advance(); expr(); EM(set); return; }
  if (assign && cur.t >= T_PLUSA && cur.t <= T_SLASHA) { Tok o = cur.t; advance(); EM(get); expr(); emit(OP_ADD + (o - T_PLUSA)); EM(set); return; }
  EM(get);
}
static int arguments(void) {
  int n = 0;
  if (!check(T_RP)) do { if (check(T_RP)) break; expr(); if (++n > 60) err_at(prev.line, "too many arguments (max 60)"); } while (accept(T_COMMA));
  expect(T_RP, ")"); return n;
}
static void prefix(bool assign) {
  Token t = prev;
  switch (t.t) {
    case T_NUM: { double d = AS_NUM(t.v); if (d == floor(d) && d >= 0 && d < 128) emit2(OP_INT8, (int)d); else emit16(OP_CONST, konst(t.v)); break; }
    case T_STR: emit16(OP_CONST, konst(t.v)); break;
    case T_ISTR: {
      int parts = 0; bool more = true;
      if (AS_STR(t.v)->len) { emit16(OP_CONST, konst(t.v)); parts++; }
      while (more && !bad) {
        expr(); parts++;
        if (cur.t != T_ISTR && cur.t != T_ERR) { err_at(cur.line, "ต้องมี } ปิดค่าในข้อความ (expected } in string)"); break; }
        advance(); more = prev.t == T_ISTR;
        if (AS_STR(prev.v)->len) { emit16(OP_CONST, konst(prev.v)); parts++; }
        if (parts > 200) err_at(prev.line, "string has too many parts");
      }
      emit2(OP_CONCAT, parts); break;
    }
    case T_NAME: variable(nm(t), assign); break;
    case K_SELF: variable(wv_str("self", 4), false); break;
    case K_SUPER: {
      if (!insuper) err_at(t.line, "'super' used outside a derived type");
      expect(T_DOT, "."); expect(T_NAME, "method name"); int k = konst(V_OBJ(nm(prev)));
      variable(wv_str("self", 4), false); expect(T_LP, "("); int n = arguments();
      variable(wv_str(" super", 6), false); emit16(OP_SUPER, k); emit(n); break;
    }
    case K_TRUE: emit(OP_TRUE); break; case K_FALSE: emit(OP_FALSE); break; case K_NULL: emit(OP_NULL); break;
    case T_LP: expr(); expect(T_RP, ")"); break;
    case T_LB:
      emit(OP_LIST);
      while (!check(T_RB) && !bad) { expr(); emit(OP_APPEND); if (!accept(T_COMMA)) break; }
      expect(T_RB, "]"); break;
    case T_LC:
      emit(OP_MAP);
      while (!check(T_RC) && !bad) {
        if (accept(T_LB)) { expr(); expect(T_RB, "]"); }
        else if (accept(T_NUM) || accept(T_STR)) emit16(OP_CONST, konst(prev.v));
        else if (cur.t == T_NAME || cur.t >= K_LET) {
          advance(); Token k = prev; emit16(OP_CONST, konst(V_OBJ(nm(k))));
          if (k.t == T_NAME && !check(T_COLON)) { variable(nm(k), false); emit(OP_MAPSET); if (!accept(T_COMMA)) break; continue; } // {x, y}
        } else { err_at(cur.line, "ต้องมีชื่อช่องข้อมูล (expected a key in map)"); break; }
        expect(T_COLON, ":"); expr(); emit(OP_MAPSET);
        if (!accept(T_COMMA)) break;
      }
      expect(T_RC, "}"); break;
    case T_MINUS:
      if (check(T_NUM) && !cur.nl) { advance(); emit16(OP_CONST, konst(V_NUM(-AS_NUM(prev.v)))); break; }
      exprp(P_UNARY); emit(OP_NEG); break;
    case T_BANG: exprp(P_UNARY); emit(OP_NOT); break;
    case K_NOT: exprp(P_NOT); emit(OP_NOT); break;
    case T_TILDE: exprp(P_UNARY); emit(OP_BNOT); break;
    case K_FN: function(NULL, F_FN); break;
    default: err_at(t.line, "ไม่คาดว่าจะพบ '%.*s' ตรงนี้ (unexpected token)", t.n > 30 ? 30 : t.n, t.s);
  }
}
static Prec infixprec(Tok t) {
  switch (t) {
    case T_QM: return P_COND; case T_QQ: return P_ELVIS; case K_OR: return P_OR; case K_AND: return P_AND;
    case T_EQ: case T_NE: return P_EQ; case T_LT: case T_LE: case T_GT: case T_GE: case K_IN: return P_CMP;
    case T_DOTS: return P_RANGE; case T_PIPE: case T_CARET: return P_BOR; case T_AMP: return P_BAND; case T_SHL: case T_SHR: return P_SHIFT;
    case T_PLUS: case T_MINUS: return P_TERM; case T_STAR: case T_SLASH: case T_PCT: return P_FACTOR;
    case T_LP: case T_LB: case T_DOT: return P_CALL;
    default: return P_NONE;
  }
}
static void infix(bool assign) {
  Tok t = prev.t;
  switch (t) {
    case T_LP: { int n = arguments(); emit2(OP_CALL, n); break; }
    case T_LB:
      expr(); expect(T_RB, "]");
      if (assign && accept(T_ASSIGN)) { expr(); emit(OP_SETI); }
      else if (assign && cur.t >= T_PLUSA && cur.t <= T_SLASHA) { Tok o = cur.t; advance(); emit(OP_DUP2); emit(OP_GETI); expr(); emit(OP_ADD + (o - T_PLUSA)); emit(OP_SETI); }
      else emit(OP_GETI);
      break;
    case T_DOT: {
      if (cur.t != T_NAME && cur.t < K_LET) { err_at(cur.line, "ต้องมีชื่อหลังจุด (expected a name after '.')"); return; }
      advance(); int k = konst(V_OBJ(nm(prev)));
      if (check(T_LP) && !cur.nl) { advance(); int n = arguments(); emit16(OP_INVOKE, k); emit(n); }
      else if (assign && accept(T_ASSIGN)) { expr(); emit16(OP_SETP, k); }
      else if (assign && cur.t >= T_PLUSA && cur.t <= T_SLASHA) { Tok o = cur.t; advance(); emit(OP_DUP); emit16(OP_GETP, k); expr(); emit(OP_ADD + (o - T_PLUSA)); emit16(OP_SETP, k); }
      else emit16(OP_GETP, k);
      break;
    }
    case K_AND: { int j = jump(OP_AND); exprp(P_AND + 1); patch(j); break; }
    case K_OR: { int j = jump(OP_OR); exprp(P_OR + 1); patch(j); break; }
    case T_QQ: { int j = jump(OP_ELVIS); exprp(P_ELVIS); patch(j); break; }
    case T_QM: { int a = jump(OP_JIF); exprp(P_COND); int b = jump(OP_JMP); patch(a); expect(T_COLON, ":"); exprp(P_COND); patch(b); break; }
    default: {
      exprp(infixprec(t) + 1);
      static const struct { Tok t; int op; } ops[] = {{T_EQ, OP_EQ}, {T_NE, OP_NE}, {T_LT, OP_LT}, {T_LE, OP_LE}, {T_GT, OP_GT}, {T_GE, OP_GE}, {K_IN, OP_IN}, {T_DOTS, OP_RANGE},
        {T_PIPE, OP_BOR}, {T_CARET, OP_BXOR}, {T_AMP, OP_BAND}, {T_SHL, OP_SHL}, {T_SHR, OP_SHR}, {T_PLUS, OP_ADD}, {T_MINUS, OP_SUB}, {T_STAR, OP_MUL}, {T_SLASH, OP_DIV}, {T_PCT, OP_MOD}};
      for (size_t i = 0; i < sizeof ops / sizeof *ops; i++) if (ops[i].t == t) { emit(ops[i].op); return; }
    }
  }
}
static int exprdepth;
static void exprp(Prec p) {
  if (++exprdepth > 200) { err_at(cur.line, "expression nested too deeply"); exprdepth--; return; }
  advance();
  bool assign = p <= P_ASSIGN;
  prefix(assign);
  while (!bad) {
    Prec q = infixprec(cur.t);
    if (q == P_NONE || q < p) break;
    // A new line starts a new statement when the token could begin one.
    if (cur.nl && (cur.t == T_LP || cur.t == T_LB || cur.t == T_MINUS)) break;
    advance(); infix(assign);
  }
  if (assign && !cur.nl && cur.t >= T_ASSIGN && cur.t <= T_SLASHA) err_at(cur.line, "กำหนดค่าให้สิ่งนี้ไม่ได้ (invalid assignment target)");
  exprdepth--;
}
static void expr(void) { exprp(P_ASSIGN); }

// ---------------------------------------------------------------- functions and types
static void startfn(Comp *c, FnKind kind, ObjString *name) {
  memset(c, 0, sizeof *c);
  c->outer = C; c->kind = kind; c->fn = (ObjFn *)wv_newobj(sizeof(ObjFn), O_FN);
  c->fn->name = name; c->fn->mod = M; C = c;
  c->locals[c->nlocals++] = (Local){kind >= F_METHOD ? wv_str("self", 4) : NULL, 0, false};
}
static ObjFn *endfn(void) {
  if (C->kind == F_INIT) emit2(OP_GETL, 0); else emit(OP_NULL);
  emit(OP_RET); ObjFn *f = C->fn; C = C->outer; return f;
}
static void function(ObjString *name, FnKind kind) {
  Comp *c = malloc(sizeof *c); if (!c) abort();
  startfn(c, kind, name); begin();
  expect(T_LP, "(");
  while (!check(T_RP) && !bad) {
    expect(T_NAME, "parameter name"); addlocal(nm(prev)); int slot = C->nlocals - 1; c->fn->arity++;
    if (accept(T_ASSIGN)) { emit2(OP_GETL, slot); int j = jump(OP_JNN); expr(); emit2(OP_SETL, slot); emit(OP_POP); patch(j); }
    else if (c->fn->required == c->fn->arity - 1) c->fn->required = c->fn->arity;
    else err_at(prev.line, "a parameter without a default cannot follow one with a default");
    if (!accept(T_COMMA)) break;
  }
  expect(T_RP, ")");
  if (accept(T_ARROW)) { expr(); emit(OP_RET); }
  else { expect(T_LC, "{"); block(); }
  ObjFn *f = endfn();
  emit16(OP_CLOSURE, konst(V_OBJ(f)));
  for (int i = 0; i < f->upvals; i++) emit2(c->ups[i].local, c->ups[i].index);
  free(c);
}
static void define(ObjString *n) { // value is on the stack
  if (C->depth > 0) { addlocal(n); return; }
  int s = wv_slot(M, n, prev.line); M->declared[s] = 1; emit16(OP_DEFG, s);
}
static void typedecl(void) {
  expect(T_NAME, "type name"); ObjString *n = nm(prev);
  bool oldsuper = insuper;
  emit16(OP_TYPE, konst(V_OBJ(n))); define(n);
  variable(n, false);
  insuper = false;
  begin();
  if (accept(T_LT)) {
    expect(T_NAME, "parent type"); variable(nm(prev), false);
    emit(OP_INHERIT); // [type super] -> [type super], copies methods
    // stack order is [type, super]; both become hidden locals
    addlocal(wv_str(" type", 5)); addlocal(wv_str(" super", 6)); insuper = true;
  } else addlocal(wv_str(" type", 5));
  int self = C->nlocals - (insuper ? 2 : 1);
  expect(T_LC, "{");
  while (!check(T_RC) && !check(T_EOF) && !bad) {
    expect(K_FN, "fn"); if (cur.t != T_NAME) { expect(T_NAME, "method name"); break; }
    advance(); ObjString *m = nm(prev);
    emit2(OP_GETL, self);
    function(m, m->len == 4 && !memcmp(m->s, "init", 4) ? F_INIT : F_METHOD); emit16(OP_METHOD, konst(V_OBJ(m)));
    accept(T_SEMI);
  }
  expect(T_RC, "}"); end(); insuper = oldsuper;
}

// ---------------------------------------------------------------- statements
static void block(void) { while (!check(T_RC) && !check(T_EOF) && !bad) statement(); expect(T_RC, "}"); }
static void body(void) { expect(T_LC, "{"); begin(); block(); end(); }
static void openloop(Loop *l) { *l = (Loop){.outer = C->loop, .start = C->fn->count, .depth = C->depth, .tries = C->tries}; C->loop = l; }
static void closeloop(Loop *l) { for (int i = 0; i < l->nbreaks; i++) patch(l->breaks[i]); C->loop = l->outer; }
static void leave(Loop *l) { // unwind locals and try blocks without forgetting them
  for (int i = C->tries; i > l->tries; i--) emit(OP_POPTRY);
  for (int i = C->nlocals - 1; i >= 0 && C->locals[i].depth > l->depth; i--) emit(C->locals[i].captured ? OP_CLOSEUP : OP_POP);
}
static void ifstmt(void) {
  expr(); int a = jump(OP_JIF); body();
  if (accept(K_ELSE)) { int b = jump(OP_JMP); patch(a); if (accept(K_IF)) ifstmt(); else body(); patch(b); }
  else patch(a);
}
static void statement(void) {
  static int depth;
  if (++depth > 150) { err_at(cur.line, "blocks nested too deeply"); depth--; return; }
  switch (cur.t) {
    case T_SEMI: advance(); break;
    case K_LET:
      advance();
      do {
        expect(T_NAME, "variable name"); ObjString *n = nm(prev);
        if (accept(T_ASSIGN)) expr(); else emit(OP_NULL);
        define(n);
      } while (accept(T_COMMA));
      break;
    case K_FN: {
      advance();
      if (cur.t != T_NAME) { prev.t = K_FN; prefix(false); emit(OP_POP); break; }
      advance(); ObjString *n = nm(prev);
      if (C->depth > 0) { addlocal(n); function(n, F_FN); } // declared first so it can call itself
      else { function(n, F_FN); define(n); }
      break;
    }
    case K_TYPE: advance(); typedecl(); break;
    case K_IF: advance(); ifstmt(); break;
    case K_WHILE: {
      advance(); Loop l; openloop(&l); expr(); int out = jump(OP_JIF); body(); loopto(l.start); patch(out); closeloop(&l); break;
    }
    case K_FOR: {
      advance(); begin();
      expect(T_NAME, "loop variable"); ObjString *a = nm(prev), *b = NULL;
      if (accept(T_COMMA)) { expect(T_NAME, "loop variable"); b = nm(prev); }
      expect(K_IN, "in"); expr();
      addlocal(wv_str(" it", 3)); int it = C->nlocals - 1; emit2(OP_INT8, 0); addlocal(wv_str(" ix", 3));
      Loop l; openloop(&l);
      emit2(OP_ITER, it); emit(b ? 2 : 1); int out = C->fn->count; emit(255); emit(255);
      begin(); addlocal(a); if (b) addlocal(b);
      expect(T_LC, "{"); block(); end();
      loopto(l.start); patch(out); closeloop(&l); end(); break;
    }
    case K_BREAK: case K_CONTINUE: {
      advance(); Loop *l = C->loop; if (!l) { err_at(prev.line, "'%.*s' used outside a loop", prev.n, prev.s); break; }
      bool brk = prev.t == K_BREAK; leave(l);
      if (!brk) loopto(l->start);
      else if (l->nbreaks == 128) err_at(prev.line, "too many breaks in one loop");
      else l->breaks[l->nbreaks++] = jump(OP_JMP);
      break;
    }
    case K_RETURN:
      advance();
      if (cur.nl || check(T_RC) || check(T_SEMI) || check(T_EOF)) { if (C->kind == F_INIT) emit2(OP_GETL, 0); else emit(OP_NULL); }
      else { if (C->kind == F_INIT) err_at(prev.line, "init cannot return a value"); expr(); }
      emit(OP_RET); break;
    case K_TRY: {
      advance(); int h = jump(OP_TRY); C->tries++; body(); C->tries--; emit(OP_POPTRY); int out = jump(OP_JMP); patch(h);
      begin();
      expect(K_CATCH, "catch"); ObjString *e = wv_str(" e", 2); if (accept(T_NAME)) e = nm(prev);
      addlocal(e); expect(T_LC, "{"); block(); end(); patch(out); break;
    }
    case K_THROW: advance(); expr(); emit(OP_THROW); break;
    case K_USE: { // use ui    use "lib/thing.wv" as thing
      advance(); ObjString *path, *n;
      if (accept(T_STR)) { path = AS_STR(prev.v); expect(K_AS, "as"); expect(T_NAME, "module name"); n = nm(prev); }
      else { expect(T_NAME, "module name"); path = n = nm(prev); if (accept(K_AS)) { expect(T_NAME, "module name"); n = nm(prev); } }
      emit16(OP_USE, konst(V_OBJ(path))); define(n); break;
    }
    case K_MATCH: { // match x { 1, 2 => stmt   else => stmt }
      advance(); begin(); expr(); addlocal(wv_str(" m", 2)); int slot = C->nlocals - 1; expect(T_LC, "{");
      int outs[256], nouts = 0;
      while (!check(T_RC) && !check(T_EOF) && !bad) {
        int hits[64], nh = 0, miss = -1;
        if (!accept(K_ELSE)) {
          do { emit2(OP_GETL, slot); exprp(P_COND); emit(OP_EQ); if (nh < 64) hits[nh++] = jump(OP_JIT); else err_at(prev.line, "too many patterns"); } while (accept(T_COMMA));
          miss = jump(OP_JMP); for (int i = 0; i < nh; i++) patch(hits[i]);
        }
        expect(T_ARROW, "=>");
        if (check(T_LC)) body(); else { begin(); statement(); end(); }
        if (nouts < 256) outs[nouts++] = jump(OP_JMP); else err_at(prev.line, "too many match arms");
        if (miss >= 0) patch(miss);
        accept(T_COMMA);
      }
      expect(T_RC, "}"); for (int i = 0; i < nouts; i++) patch(outs[i]);
      end(); break;
    }
    case T_LC: body(); break;
    default: expr(); emit(OP_POP);
  }
  // one statement per line unless separated by ;
  if (!bad && !cur.nl && cur.t != T_SEMI && cur.t != T_RC && cur.t != T_EOF && cur.t != T_COMMA && prev.t != T_RC && prev.t != T_SEMI)
    err_at(cur.line, "ต้องขึ้นบรรทัดใหม่ก่อน '%.*s' (expected a new line)", cur.n > 30 ? 30 : cur.n, cur.s);
  depth--;
}

ObjFn *wv_compile(const char *src, ObjModule *mod) {
  bad = false; C = NULL; M = mod; insuper = false; exprdepth = 0; wv_errbuf[0] = 0;
  memset(&lx, 0, sizeof lx); lx.p = src; lx.line = 1;
  if (!strncmp(src, "\xef\xbb\xbf", 3)) lx.p += 3;
  if (lx.p[0] == '#' && lx.p[1] == '!') while (*lx.p && *lx.p != '\n') lx.p++;
  Comp *c = malloc(sizeof *c); if (!c) abort();
  startfn(c, F_SCRIPT, wv_str("main", 4));
  cur = (Token){T_EOF, "", 0, 1, true, V_NULL}; advance();
  while (!check(T_EOF) && !bad) statement();
  ObjFn *f = endfn(); free(c); C = NULL;
  // Every name must be declared here or built in, so typos fail at load time.
  for (int i = 0; i < mod->count && !bad; i++) if (!mod->declared[i] && IS_UNDEF(mod->slots[i])) {
    Value v;
    if (wv_map_get(vm.builtins, V_OBJ(mod->slotnames[i]), &v)) mod->slots[i] = v;
    else err_at(mod->firstline[i], "ไม่รู้จักชื่อ '%s' (undefined name)", mod->slotnames[i]->s);
  }
  return bad ? NULL : f;
}
