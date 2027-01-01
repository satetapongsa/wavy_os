"""Download manager with a stand-in curl: fetches fake files, checks them, then keeps one and discards one. Usage: downloads.py WAVY OUT_DIR"""
import os, shutil, subprocess, sys
wavy, out = sys.argv[1:3]; shutil.rmtree(out, ignore_errors=True); os.makedirs(out)
root = os.path.dirname(os.path.dirname(os.path.abspath(__file__))); bad = 0
def check(w, ok, more=""):
    global bad; bad += not ok; print(("ok   " if ok else "FAIL ") + w, "" if ok else more)
CURL = r'''#!/bin/sh
out=""; head=0; url=""; prev=""
for a in "$@"; do
  [ "$prev" = "-o" ] && out="$a"
  [ "$a" = "-sI" ] && head=1
  case "$a" in http://*|https://*) url="$a";; esac
  prev="$a"
done
if [ "$head" = 1 ]; then printf 'HTTP/1.1 200 OK\r\nContent-Length: 4096\r\n\r\n'; exit 0; fi
case "$url" in
  *disguise*|*.exe) printf '\177ELF\002\001\001\000\000\000\000\000\000\000\000\000\002\000\076\000' > "$out"; dd if=/dev/zero bs=1 count=120 >> "$out" 2>/dev/null;;
  *.zip) printf 'PK\003\004\024\000\000\000\010\000' > "$out"; dd if=/dev/zero bs=1 count=60 >> "$out" 2>/dev/null;;
  *.jpg) printf '\377\330\377\340\000\020JFIF\000\001' > "$out"; dd if=/dev/zero bs=1 count=60 >> "$out" 2>/dev/null;;
  *.sh) printf '#!/bin/sh\necho hello\n' > "$out";;
  *fail*) exit 22;;
  *) printf 'hello world, just plain text\n' > "$out";;
esac
exit 0
'''
def make_home(tag):
    home = f"{out}/{tag}"; b = home + "/bin"; os.makedirs(home + "/.config"); os.makedirs(b)
    open(home + "/.config/welcomed", "w").close(); open(home + "/.config/wavy.json", "w").write('{"scale":100,"lang":"en"}')
    open(b + "/curl", "w").write(CURL); os.chmod(b + "/curl", 0o755)
    return home, dict(os.environ, HOME=home, PATH=b + ":" + os.environ["PATH"], WAVY_HEADLESS="1100x760",
                      WAVY_LIB=root + "/system/lib", WAVY_SYS=root + "/system", WAVY_BIN=wavy, SHELL="/bin/sh")
def run(env, script):
    r = subprocess.run([wavy, root + "/system/desktop.wv", "downloads"], input=script, text=True, env=env, capture_output=True, timeout=60)
    log = r.stdout + r.stderr
    clean = r.returncode == 0 and "error" not in log and "cannot load" not in log and "คาดว่า" not in log
    return clean, log
def ftype(path): return subprocess.run(["file", "-b", path], capture_output=True, text=True).stdout.strip() if os.path.exists(path) else "MISSING"

# phase 1: download several, verify each was checked and held
h1, e1 = make_home("verdicts")
urls = " ".join(["https://ex.com/readme.txt","https://ex.com/setup.exe","https://ex.com/holiday.jpg?disguise","https://ex.com/photos.zip","https://ex.com/install.sh","https://ex.com/broken-fail.bin"])
ok, log = run(e1, f"wait 700\ntype {urls}\nkey enter\nwait 7000\nshot {out}/dl_list.png\nwait 200\nquit\n")
check("phase1 runs cleanly", ok, next((l for l in log.split("\n") if l.strip()), "")[:300])
q1 = h1 + "/.wavy-downloads"; got = sorted(os.listdir(q1)) if os.path.isdir(q1) else []
check("5 good files held, broken one absent", got == ["holiday.jpg","install.sh","photos.zip","readme.txt","setup.exe"], str(got))
check("disguised .jpg is really an ELF", "ELF" in ftype(q1 + "/holiday.jpg"), ftype(q1 + "/holiday.jpg"))
check("plain .txt is really text", "text" in ftype(q1 + "/readme.txt").lower(), ftype(q1 + "/readme.txt"))

# phase 2: keep the first, discard the next (fresh home so state is clean)
h2, e2 = make_home("keep")
two = "https://ex.com/keep-me.txt https://ex.com/drop-me.exe"
ok, log = run(e2, f"wait 700\ntype {two}\nkey enter\nwait 5000\nclick 975 225\nwait 500\nclick 868 225\nwait 700\nquit\n")
check("phase2 runs cleanly", ok, next((l for l in log.split("\n") if l.strip()), "")[:300])
dest = sorted(os.listdir(h2 + "/Downloads")) if os.path.isdir(h2 + "/Downloads") else []
q2 = sorted(os.listdir(h2 + "/.wavy-downloads")) if os.path.isdir(h2 + "/.wavy-downloads") else []
check("Keep moved the text file into Downloads", dest == ["keep-me.txt"], str(dest))
check("Discard left nothing in the holding folder", q2 == [], str(q2))
sys.exit(bad > 0)
