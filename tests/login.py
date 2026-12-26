"""Signs in on a desktop without a screen, playing the part of the session. Usage: login.py WAVY OUT_DIR"""
import os, socket, subprocess, sys, time, threading
wavy, out = sys.argv[1:3]; pw = os.urandom(4).hex(); log = []
def run(name, greet, state, script):
    a, b = socket.socketpair(socket.AF_UNIX, socket.SOCK_SEQPACKET); st = [state]
    def serve():
        while True:
            m = a.recv(600)
            if not m: return
            w = m.split(b"\0")[:-1]; log.append(w[0].decode())
            if w[0] == b"state": r = b"password" if st[0] else b"open"
            elif w[0] == b"enter": r = b"yes" if w[1] == pw.encode() else b"no"
            elif w[0] == b"change": st[0] = True; assert w[2] == pw.encode(); r = b"changed"
            else: r = b"bye"
            time.sleep(.05); a.send(r)
    threading.Thread(target=serve, daemon=True).start()
    home = f"{out}/home-{name}"; os.makedirs(home + "/.config", exist_ok=True)
    if name != "setup": open(home + "/.config/welcomed", "w").close()
    env = dict(os.environ, WAVY_LIB="/w/system/lib", WAVY_SYS="/w/system", WAVY_HEADLESS=os.environ.get("SIZE", "1100x720"), HOME=home, WAVY_BIN=wavy, WAVY_GREET=greet, WAVY_SESSION=str(b.fileno()))
    r = subprocess.run([wavy, "/w/system/desktop.wv", "notes"], input=script.replace("OUT", out), text=True, env=env, pass_fds=[b.fileno()], capture_output=True, timeout=50)
    a.close(); print(name, "exit", r.returncode, r.stdout.strip()[-600:], r.stderr.strip()[-600:]); return r.returncode
word = lambda s: f"type {s}\n"
run("setup", "", False, f"wait 500\nshot OUT/lk_setup.png\nkey tab\n{word(pw)}key tab\n{word('bad')}key enter\nwait 200\nshot OUT/lk_differ.png\nkey tab\nkey tab\n{word(pw)}key tab\n{word(pw)}key enter\nwait 900\nshot OUT/lk_in.png\nquit\n")
run("locked", "password", True, f"wait 500\nkey f4\nkey f3\nkey print\nshot OUT/lk_ask.png\n{word('wrong')}key enter\nwait 600\nshot OUT/lk_wrong.png\n{word(pw)}key enter\nwait 900\nshot OUT/lk_open.png\nclick 1080 12\nwait 200\nshot OUT/lk_menu.png\nquit\n")
run("out", "open", False, "wait 500\nshot OUT/lk_plain.png\nkey enter\nwait 700\nclick 1080 12\nwait 100\nclick 950 89\nwait 300\nshot OUT/lk_dialog.png\nkey enter\nwait 1500\nshot OUT/lk_late.png\nquit\n")
print(log); print("screenshots taken while locked:", sum(len(f) for d, _, f in os.walk(out) if d.endswith("Pictures")))
