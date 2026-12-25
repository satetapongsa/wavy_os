"""Uses the network page with a pretended Wi-Fi card, playing the part of the session. Usage: network.py WAVY OUT_DIR"""
import os, socket, subprocess, sys, threading, time
wavy, out = sys.argv[1:3]; os.makedirs(out, exist_ok=True); log = []
SECRET = os.urandom(5).hex()
def names(): # as wpa_supplicant writes them: bytes outside ASCII in printf style, tricky characters too
    rows = [("-48", "[WPA2-PSK-CCMP][ESS]", "บ้านเรา"), ("-60", "[WPA2-PSK+SAE-CCMP][ESS]", "Cafe \\ \"quoted\" {x}"), ("-71", "[ESS]", "Free WiFi"), ("-80", "[WPA2-EAP-CCMP][ESS]", "Office"), ("-88", "[WEP][ESS]", "old"), ("-50", "[ESS]", "")]
    esc = lambda s: "".join(chr(c) if 32 <= c < 127 and c not in (34, 92) else "\\" + chr(c) if c in (34, 92) else f"\\x{c:02x}" for c in s.encode())
    return [(a, f, esc(n)) for a, f, n in rows]
def run(tag, script, card):
    a, b = socket.socketpair(socket.AF_UNIX, socket.SOCK_SEQPACKET); st = dict(on=True, ssid="", want="", bad=set(), saved=[])
    def serve():
        while True:
            m = a.recv(600)
            if not m: return
            w = [x.decode() for x in m.split(b"\0")[:-1]]; r = "open"
            if w[0] == "net":
                if w[1] not in ("state", "list", "saved", "scan"): log.append(w[1:3])
                k = w[1]; r = "yes"
                if k == "state": r = "none" if not card else "off" if not st["on"] else f"bssid=00:11:22:33:44:55\nssid={st['ssid']}\nwpa_state=COMPLETED\nip_address=192.168.1.23\n" if st["ssid"] else "wpa_state=SCANNING\n"
                elif k == "list": r = "bssid / frequency / signal level / flags / ssid\n" + "".join(f"00:11:22:33:44:{i:02x}\t2412\t{s}\t{f}\t{n}\n" for i, (s, f, n) in enumerate(names()))
                elif k == "saved": r = "network id / ssid / bssid / flags\n" + "".join(f"{i}\t{n}\tany\t{'[TEMP-DISABLED]' if n in st['bad'] else ''}\n" for i, n in enumerate(st["saved"]))
                elif k == "join":
                    if w[2] not in st["saved"]: st["saved"].append(w[2])
                    if w[3] == SECRET: st["ssid"] = w[2]
                    else: st["bad"].add(w[2])
                elif k == "forget": st["saved"].remove(w[2]); st["bad"].discard(w[2])
                elif k in ("on", "off"): st["on"] = k == "on"
            time.sleep(.01); a.send(r.encode())
    threading.Thread(target=serve, daemon=True).start()
    home = f"{out}/home-{tag}"; os.makedirs(home + "/.config", exist_ok=True); open(home + "/.config/welcomed", "w").close()
    env = dict(os.environ, WAVY_LIB="/w/system/lib", WAVY_SYS="/w/system", WAVY_HEADLESS="1100x720", HOME=home, WAVY_BIN=wavy, WAVY_GREET="", WAVY_SESSION=str(b.fileno()))
    r = subprocess.run([wavy, "/w/system/desktop.wv", "settings"], input=script.replace("OUT", out), text=True, env=env, pass_fds=[b.fileno()], capture_output=True, timeout=50)
    a.close(); print(tag, "exit", r.returncode, r.stdout.strip()[-900:], r.stderr.strip()[-900:])
def main():
    go = "wait 500\nclick 260 330\nwait 2500\n"
    t1 = threading.Thread(target=run, args=("none", go + "shot OUT/net_none.png\nquit\n", False)); t1.start()
    run("wifi", go + f"shot OUT/net_list.png\nclick 600 310\nwait 200\ntype {'wrongpass'}\nwait 100\nshot OUT/net_ask.png\nkey enter\nwait 5000\nshot OUT/net_wrong.png\nclick 600 335\nwait 200\ntype {SECRET}\nkey enter\nwait 4500\nshot OUT/net_in.png\nquit\n", True); t1.join()
    print(log); print("password in the log:", any(SECRET in str(x) for x in log))
main()
