"""Opens a folder of the system as administrator in the Files app. Makes a user with a password, so run it in a container only.
Usage, as root: admin.py WAVY OUT_DIR"""
import os, pwd, shutil, subprocess, sys
wavy, out = sys.argv[1:3]; root = os.path.dirname(os.path.dirname(os.path.abspath(__file__))); pw = os.urandom(4).hex(); bad = 0
if not os.path.exists("/.dockerenv"): sys.exit("only inside a container")
shutil.rmtree(out, ignore_errors=True); os.makedirs(out); os.chmod(out, 0o777)
try: pwd.getpwnam("tester")
except KeyError: subprocess.run(["adduser", "-D", "tester"], check=True)
subprocess.run(["chpasswd"], input=f"tester:{pw}\n", text=True, check=True, capture_output=True); open("/etc/sudoers.d/tester", "w").write("tester ALL=(ALL:ALL) ALL\n")
os.makedirs("/system/bin", exist_ok=True); subprocess.run(["gcc", "-O2", "-o", "/system/bin/wavy-rootview", root + "/tools/rootview.c"], check=True)
os.makedirs("/srv/closed/inner", exist_ok=True); open("/srv/closed/note.txt", "w").write("only for root\n"); os.chmod("/srv/closed", 0o700)
def check(what, good, more=""):
    global bad; bad += not good; print(("ok   " if good else "FAIL ") + what, "" if good else more)
def run(tag, script):
    home = f"{out}/{tag}"; os.makedirs(home + "/.config"); open(home + "/.config/welcomed", "w").close(); open(home + "/.config/wavy.json", "w").write('{"scale":80,"lang":"en"}'); subprocess.run(["chown", "-R", "tester", home])
    env = dict(HOME=home, PATH=os.environ["PATH"], WAVY_HEADLESS="1200x800", WAVY_LIB=root + "/system/lib", WAVY_SYS=root + "/system", WAVY_BIN=wavy, SHELL="/bin/sh")
    r = subprocess.run([wavy, root + "/system/desktop.wv", "files"], input="wait 700\nkey ctrl+l\nwait 60\nkey ctrl+a\ntype /srv/closed\nkey enter\nwait 300\n" + script.replace("OUT", out) + "wait 100\nquit\n", text=True, env=env, capture_output=True, timeout=50, user="tester", group="tester", extra_groups=[])
    log = r.stdout + r.stderr; check(tag + " runs cleanly", r.returncode == 0 and "error" not in log, log[-600:]); check(tag + " keeps the password out of the log", pw not in log); return home
go = "shot OUT/admin_closed.png\nclick 654 400\nwait 700\nshot OUT/admin_ask.png\n"
h = run("right", go + f"type {pw}\nkey enter\nwait 1500\nshot OUT/admin_in.png\ntype note\nkey enter\nwait 900\nshot OUT/admin_note.png\n")
kept = h + "/.cache/system-files"; check("a file of the system opens from a private copy", os.path.exists(kept + "/note.txt") and os.stat(kept).st_mode & 0o77 == 0 and open(kept + "/note.txt").read() == "only for root\n")
h = run("wrong", go + "type nonsense\nkey enter\nwait 4000\nshot OUT/admin_wrong.png\n"); check("a wrong password opens nothing", not os.path.exists(h + "/.cache/system-files"))
sys.exit(bad > 0)
