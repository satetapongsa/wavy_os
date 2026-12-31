"""Shows the Wi-Fi scanner pretended networks, as the helper on the host computer sends them. Usage: wifi.py WAVY OUT_DIR"""
import os, shutil, subprocess, sys
from concurrent.futures import ThreadPoolExecutor
wavy, out = sys.argv[1:3]; shutil.rmtree(out, ignore_errors=True); root = os.path.dirname(os.path.dirname(os.path.abspath(__file__))); bad = 0
esc = lambda s: "".join(chr(c) if 48 <= c < 58 or 65 <= c < 91 or 97 <= c < 123 else f"\\x{c:02x}" for c in s.encode())
def row(i, f, v, flags, wide, center, name): return f"0a:11:22:33:44:{i:02x}|{f}|{v}|{flags}|{wide}|{center}|{esc(name)}"
good = [row(1, 2412, -48, "[WPA2-PSK]", 20, 2412, "บ้านเรา"), row(2, 2437, -71, "[ESS]", 40, 2447, "Free {x} | ^ \"WiFi\""), row(3, 5180, -55, "[SAE][ON]", 80, 5210, "Home 5G"), row(4, 5785, -80, "[EAP]", 40, 5795, "Office"), row(5, 2462, -88, "[WEP]", 20, 2462, ""), row(6, 6135, -66, "[SAE]", 160, 6185, "Six")]
good += [row(16 + i, 2412 + 5 * (i % 13), -60 - i, "[PSK]", 20, 2412 + 5 * (i % 13), f"Neighbour {i}") for i in range(30)]
def props(rows, state="ok", torn=False):
    text = "^".join(rows); parts = [text[i:i + 900] for i in range(0, len(text), 900)]; line = lambda k, v: f"Name: /Wavy/Wifi/{k}, value: {v}, timestamp: 1234, flags: TRANSIENT, RDONLYGUEST"
    return "\n".join([line(i, f"{'$N' if not (torn and i) else 'old'}:{p}") for i, p in enumerate(parts)] + [line("Info", f"$N|{len(parts)}|{state}")])
hostile = ["x" * 400, "|||||", "0a:11:22:33:44:55|9|9|9|9|9|9", "0a:11:22:33:44:5'|2412|-40||20|2412|a", "0a:11:22:33:44:56|2412|-40|[PSK]|99|1|\\x1b[31m\\xff\\xfe\\x", "0a:11:22:33:44:57|2412|nan||||", "|" * 3000, "0a:11:22:33:44:58|2412|-40|[PSK]|20|2412|" + "\\x41" * 300]
cases = {"good": props(good), "hostile": props(hostile), "torn": props(good, torn=True), "off": props([], "off"), "denied": props([], "denied"), "odd": "Name: /Wavy/Wifi/Info, value: 1|999999999|ok, timestamp\nName: /Wavy/Wifi/, value: \nName: /Wavy/Wifi/Info, value: ||", "none": None}
def run(tag):
    global bad; home = f"{out}/{tag}"; os.makedirs(home + "/.config"); os.makedirs(home + "/bin"); open(home + "/.config/welcomed", "w").close(); open(home + "/.config/wavy.json", "w").write('{"scale":80,"lang":"%s"}' % ("th" if tag in ("none", "denied") else "en"))
    if cases[tag] is not None:
        open(home + "/data", "w").write(cases[tag]); open(home + "/bin/VBoxControl", "w").write(f"#!/bin/sh\nN=$(date +%s)\nsed \"s/\\$N/$N/g\" {home}/data\n"); os.chmod(home + "/bin/VBoxControl", 0o755)
    env = dict(os.environ, HOME=home, PATH=home + "/bin:" + os.environ["PATH"], WAVY_HEADLESS="1200x800", WAVY_LIB=root + "/system/lib", WAVY_SYS=root + "/system", WAVY_BIN=wavy)
    r = subprocess.run([wavy, root + "/system/desktop.wv", "wifi"], input=f"wait 5500\nshot {out}/wifi_{tag}.png\nkey down\nkey down\nscroll 3\nwait 200\nquit\n", text=True, env=env, capture_output=True, timeout=50)
    log = r.stdout + r.stderr; good = r.returncode == 0 and "error" not in log; bad += not good; print("ok  " if good else "FAIL", tag, "" if good else log[:900])
with ThreadPoolExecutor(4) as pool: list(pool.map(run, cases))
sys.exit(bad > 0)
