"""Uses the Files app the way a person would. Usage: files.py WAVY OUT_DIR"""
import os, shutil, subprocess, sys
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
with ThreadPoolExecutor(7) as pool: list(pool.map(lambda f: f(), [hidden, copy, erase, cancel, guard, places, deep]))
sys.exit(bad > 0)
