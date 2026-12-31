"""Runs the Network Test app with stand-in ping and curl, so it works offline. Usage: net.py WAVY OUT_DIR"""
import os, shutil, subprocess, sys
wavy, out = sys.argv[1:3]; shutil.rmtree(out, ignore_errors=True); root = os.path.dirname(os.path.dirname(os.path.abspath(__file__))); bad = 0
def check(what, good, more=""):
    global bad; bad += not good; print(("ok   " if good else "FAIL ") + what, "" if good else more)
home = out + "/home"; b = home + "/bin"; os.makedirs(home + "/.config"); os.makedirs(b)
open(home + "/.config/welcomed", "w").close(); open(home + "/.config/wavy.json", "w").write('{"scale":100,"lang":"en"}')
open(b + "/ping", "w").write('''#!/bin/sh
case "$*" in *" -c "*) ;; *) echo "64 bytes from h: icmp_seq=1 ttl=57 time=12.3 ms"; echo "no answer yet for icmp_seq=2"; sleep 0.3; exit 0;; esac
echo "PING h: 56 data bytes"
echo "64 bytes from h: icmp_seq=1 ttl=57 time=12.3 ms"
echo ""
echo "--- h ping statistics ---"
echo "20 packets transmitted, 19 received, 5% packet loss, time 3808ms"
echo "rtt min/avg/max/mdev = 11.812/12.456/13.102/0.512 ms"
''')
open(b + "/curl", "w").write('''#!/bin/sh
case "$*" in *speed_upload*) cat >/dev/null 2>/dev/null; printf 3100000;; *) printf 9400000;; esac
''')
os.chmod(b + "/ping", 0o755); os.chmod(b + "/curl", 0o755)
env = dict(os.environ, HOME=home, PATH=b + ":" + os.environ["PATH"], WAVY_HEADLESS="1100x720", WAVY_LIB=root + "/system/lib", WAVY_SYS=root + "/system", WAVY_BIN=wavy, SHELL="/bin/sh")
script = ("wait 700\nshot OUT/net_idle.png\n"
          "click 125 226\nwait 4000\nshot OUT/net_done.png\n"
          "click 795 226\nwait 1800\nshot OUT/net_watch.png\n"
          "click 795 226\nwait 300\nquit\n").replace("OUT", out)
r = subprocess.run([wavy, root + "/system/desktop.wv", "nettest"], input=script, text=True, env=env, capture_output=True, timeout=50)
log = r.stdout + r.stderr
check("runs cleanly", r.returncode == 0 and "error" not in log, next((l for l in log.split("\n") if "error" in l), "")[:300])
sys.exit(bad > 0)
