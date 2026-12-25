// The `wavy` command: runs a program, or an interactive prompt.
#include "lang/wavy.h"
#include <unistd.h>

void sys_open(int argc, char **argv);

static int report(void) {
  Value s = wv_tostr(vm.error);
  fprintf(stderr, "ผิดพลาด: %s\n%s", AS_CSTR(s), vm.trace);
  vm.failed = vm.fatal = false; vm.error = V_NULL; return 1;
}
static int repl(void) {
  char line[4096]; bool tty = isatty(0);
  if (tty) printf("ภาษา Wavy 1.0  พิมพ์คำสั่งแล้วกด Enter  (ออก: Ctrl+D)\n");
  for (;;) {
    if (tty) { printf("wavy> "); fflush(stdout); }
    if (!fgets(line, sizeof line, stdin)) { if (tty) putchar('\n'); return 0; }
    // An expression is echoed; anything else runs as a statement. Names are kept as builtins.
    static char src[5000]; Value m;
    snprintf(src, sizeof src, "let _ = (%s\n)", line);
    ObjModule *probe = (ObjModule *)wv_newobj(sizeof(ObjModule), O_MODULE); probe->path = wv_str("repl", 4); probe->names = wv_map();
    bool isexpr = wv_compile(src, probe) != NULL;
    if (!wv_run_source(isexpr ? src : line, "repl", &m)) { report(); continue; }
    ObjModule *mod = (ObjModule *)AS_OBJ(m);
    for (int i = 0; i < mod->count; i++) if (mod->declared[i]) {
      if (isexpr) { if (!IS_NULL(mod->slots[i])) { Value s = wv_tostr(mod->slots[i]); printf("%s\n", AS_CSTR(s)); } }
      else wv_map_set(vm.builtins, V_OBJ(mod->slotnames[i]), mod->slots[i]);
    }
  }
}
int main(int argc, char **argv) {
  wv_init(); sys_open(argc, argv);
  const char *lib = getenv("WAVY_LIB"); if (lib) snprintf(wv_libdir, sizeof wv_libdir, "%s", lib);
  if (argc < 2) return repl();
  if (!strcmp(argv[1], "--version")) { puts("Wavy 1.0"); return 0; }
  return wv_run_file(argv[1], NULL) ? 0 : report();
}
