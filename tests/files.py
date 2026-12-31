"""Uses the Files app the way a person would. Usage: files.py WAVY OUT_DIR"""
import gzip, io, os, shutil, subprocess, sys, tarfile, zipfile
from concurrent.futures import ThreadPoolExecutor
wavy, out = sys.argv[1:3]; shutil.rmtree(out, ignore_errors=True); root = os.path.dirname(os.path.dirname(os.path.abspath(__file__))); bad = 0
def run(tag, script, prepare=None, arg=None):
    home = f"{out}/{tag}"; os.makedirs(home + "/.config"); open(home + "/.config/welcomed", "w").close(); open(home + "/.config/wavy.json", "w").write('{"scale":80,"lang":"en"}')
    if prepare: prepare(home)
    env = dict(os.environ, HOME=home, WAVY_HEADLESS="1200x800", WAVY_LIB=root + "/system/lib", WAVY_SYS=root + "/system", WAVY_BIN=wavy, SHELL="/bin/sh")
    r = subprocess.run([wavy, root + "/system/desktop.wv", "files"], input="wait 700\n" + script.replace("OUT", out) + "wait 100\nquit\n", text=True, env=env, capture_output=True, timeout=50)
    if "error" in r.stdout + r.stderr or r.returncode: check(tag + " runs cleanly", False, next((l for l in (r.stdout + r.stderr).split('\n') if 'error' in l), '')[:300])
    return home
def check(what, good, more=""):
    global bad; bad += not good; print(("ok   " if good else "FAIL ") + what, "" if good else more)
def path(p): return f"key ctrl+l\nwait 60\nkey ctrl+a\ntype {p}\nkey enter\nwait 250\n"
def tree(h):
    os.makedirs(h + "/work/deep/er"); open(h + "/work/.secret", "w").write("x"); open(h + "/work/a [1].txt", "w").write("hello"); open(h + "/work/deep/er/find-me.txt", "w").write("y"); open(h + "/work/-rf", "w").write("dash"); os.makedirs(h + "/to")
def hidden():
    h = run("hidden", path("~/work") + "shot OUT/files_plain.png\nkey ctrl+h\nwait 200\nshot OUT/files_hidden.png\n", tree)
    check("hidden files are remembered", '"show_hidden":true' in open(h + "/.config/wavy.json").read())
def copy():
    h = run("copy", path("~/work") + "key ctrl+a\nkey ctrl+c\n" + path("~/to") + "key ctrl+v\nwait 1200\nkey ctrl+a\nkey ctrl+x\n" + path("~/work/deep") + "key ctrl+v\nwait 700\n", tree)
    check("copy and move, with awkward names", sorted(os.listdir(h + "/work/deep")) == sorted(["-rf", "a [1].txt", "deep", "er"]) and os.listdir(h + "/to") == [] and os.path.exists(h + "/work/deep/deep/er/find-me.txt"), str(os.listdir(h + "/work/deep")))
def erase():
    h = run("erase", path("~/work") + "type -\nwait 50\nkey shift+delete\nwait 600\nshot OUT/files_erase.png\nkey enter\nwait 1800\n", tree)
    check("delete for good asks, then deletes one file", sorted(os.listdir(h + "/work")) == [".secret", "a [1].txt", "deep"], str(os.listdir(h + "/work")))
def cancel():
    h = run("cancel", path("~/work") + "type -\nwait 50\nkey shift+delete\nwait 300\nkey esc\nwait 400\n", tree)
    check("cancel deletes nothing", len(os.listdir(h + "/work")) == 4)
def guard():
    h = run("guard", path("~/work/../../guard") + "key ctrl+a\nkey shift+delete\nwait 200\nkey enter\nwait 400\n", tree)
    check("main folders cannot be deleted", os.path.isdir(h + "/Documents") and os.path.isdir(h + "/work"))
def places():
    run("etc", path("/usr/bin") + "wait 300\nshot OUT/files_usr.png\nscroll 9\nwait 100\nkey end\nwait 200\nkey alt+enter\nwait 600\nshot OUT/files_panel.png\nkey ctrl+i\n" + path("/proc/1") + "wait 1700\n" + path("/nowhere") + path("/etc/hostname") + "shot OUT/files_file.png\n")
def deep():
    run("deep", path("~/work") + "wait 200\nshot OUT/files_before.png\nclick 782 108\nwait 100\nkey ctrl+f\ntype find-me\nwait 1200\nshot OUT/files_deep.png\n", tree)
PACK, UNPACK = 272, 301   # how far below the pointer these lines of the menu are
def choose(line): return f"rclick 298 190\nwait 250\nclick 360 {190 + line}\nwait 1800\n"
def found(d): return sorted(os.path.relpath(os.path.join(r, n), d) for r, ds, fs in os.walk(d) for n in ds + fs)
def pack():
    def make(h): tree(h); os.makedirs(h + "/work/deep/ไทย มี เว้น"); open(h + "/work/deep/ไทย มี เว้น/.ซ่อน", "w").write("ลับ"); os.symlink("/etc", h + "/work/deep/link")
    h = run("pack", path("~/work") + choose(PACK), make); w = h + "/work"
    r = subprocess.run(["unzip", "-q", "-d", h + "/check", w + "/deep.zip"], capture_output=True); check("compress a folder: names, hidden files and links stay", found(w + "/deep") == found(h + "/check/deep") and os.path.islink(h + "/check/deep/link"), str(found(w)))
    h = run("many", path("~/work") + "key ctrl+a\n" + choose(PACK), tree); z = [f for f in os.listdir(h + "/work") if f.endswith(".zip")]
    names = sorted(zipfile.ZipFile(h + "/work/" + z[0]).namelist()) if z else []; check("compress several, one called -rf", names == ["-rf", "a [1].txt", "deep/", "deep/er/", "deep/er/find-me.txt"], str(names))
def unpack():
    def one(tag, name, make, want, shot=""):
        def prepare(h): os.makedirs(h + "/work"); make(h + "/work/" + name, h)
        h = run(tag, path("~/work") + choose(UNPACK) + f"shot OUT/un_{tag}.png\n", prepare); got = [f for f in found(h + "/work") if f != name]; check(f"extract {tag}", got == want and not os.path.exists(h + "/escaped") and not os.path.exists("/tmp/escaped") and (tag != "gz" or open(h + "/work/note.txt").read() == "data"), str(got) + str(os.listdir(h)))
    def zipped(*l):
        def make(p, h):
            with zipfile.ZipFile(p, "w") as z:
                for n in l: z.writestr(n, "data")
        return make
    def tarred(mode, *l):
        def make(p, h):
            with tarfile.open(p, mode) as t:
                for n, to in l:
                    i = tarfile.TarInfo(n)
                    if to: i.type = tarfile.SYMTYPE; i.linkname = to.replace("HOME", h); t.addfile(i)
                    else: i.size = 4; t.addfile(i, io.BytesIO(b"data"))
        return make
    def linkzip(p, h):
        with zipfile.ZipFile(p, "w") as z:
            i = zipfile.ZipInfo("out"); i.external_attr = 0o120777 << 16; z.writestr(i, h); z.writestr("out/escaped", "bad")
    def locked(p, h): open(h + "/x", "w").write("data"); subprocess.run(["zip", "-qj", "-P", "test", p, h + "/x"], check=True)
    jobs = [("zip", "ชื่อ [1] a.zip", zipped("ไทย มี เว้น/ก.txt", "b.txt"), ["ชื่อ [1] a", "ชื่อ [1] a/b.txt", "ชื่อ [1] a/ไทย มี เว้น", "ชื่อ [1] a/ไทย มี เว้น/ก.txt"]),
        ("zip-outside", "e.zip", zipped("../../escaped", "/tmp/escaped", "ok"), None), ("zip-link", "l.zip", linkzip, None), ("zip-locked", "p.zip", locked, []), ("zip-broken", "d.zip", lambda p, h: open(p, "wb").write(b"PK nothing"), []),
        ("tar.gz", "s.tar.gz", tarred("w:gz", ("a/b", None)), ["s", "s/a", "s/a/b"]), ("tar.xz", "s.tar.xz", tarred("w:xz", ("b", None)), ["s", "s/b"]), ("tar-outside", "e.tar", tarred("w", ("ok", None), ("../../escaped", None)), None), ("tar-link", "l.tar", tarred("w", ("out", "HOME"), ("out/escaped", None)), None),
        ("gz", "note.txt.gz", lambda p, h: gzip.open(p, "wb").write(b"data"), ["note.txt"]), ("bz2-broken", "n.bz2", lambda p, h: open(p, "wb").write(b"nothing"), [])]
    def go(j):
        if j[3] is None:   # whatever comes out, nothing may land outside
            def prepare(h): os.makedirs(h + "/work"); j[2](h + "/work/" + j[1], h)
            h = run(j[0], path("~/work") + choose(UNPACK), prepare); check(f"extract {j[0]}: nothing lands outside", not os.path.exists(h + "/escaped") and not os.path.exists("/tmp/escaped") and len(os.listdir(h + "/work")) > 0, str(found(h + "/work")))
            print("     ", found(h + "/work"))
        else: one(*j)
    with ThreadPoolExecutor(4) as few: list(few.map(go, jobs))
with ThreadPoolExecutor(7) as pool: list(pool.map(lambda f: f(), [hidden, copy, erase, cancel, guard, places, deep, pack, unpack]))
sys.exit(bad > 0)
