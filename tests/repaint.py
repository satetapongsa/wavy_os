"""Changes the front window in several ways and compares the screen with a complete repaint. Usage: repaint.py WAVY OUT_DIR"""
import os, struct, subprocess, sys, zlib
wavy, out = sys.argv[1:3]; home = out + "/home"; os.makedirs(home + "/.config", exist_ok=True); open(home + "/.config/welcomed", "w").write("1")
W, H = 1700, 900; root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
def app(name): return f"key alt+space\ntype {name}\nwait 150\nkey enter\nwait 900\n"
steps = [("open", app("Settings") + app("Calculator")), ("close", "key ctrl+w\nwait 600\n"), ("third", app("Calendar")), ("switch", app("Settings")), ("minimise", "key ctrl+m\nwait 900\n")]
script = "wait 500\n"
for n, s in steps: script += s + f"move 3 400\nwait 300\nshot {out}/{n}-a.png\nwait 100\nsize {W} {H}\nwait 500\nshot {out}/{n}-b.png\nwait 100\n"
env = dict(os.environ, HOME=home, WAVY_HEADLESS=f"{W}x{H}", WAVY_LIB=root + "/system/lib", WAVY_SYS=root + "/system", WAVY_BIN=wavy, SHELL="/bin/sh")
subprocess.run([wavy, root + "/system/desktop.wv"], input=script + "quit\n", text=True, env=env, timeout=50, stdout=subprocess.DEVNULL)
def rows(path): # the lines of a PNG with 8-bit RGB pixels
    b = open(path, "rb").read(); i = 8; data = b""
    while i < len(b):
        n, kind = struct.unpack(">I4s", b[i:i + 8]); data += b[i + 8:i + 8 + n] if kind == b"IDAT" else b""; i += 12 + n
    d = zlib.decompress(data); size = W * 3; last = bytearray(size); lines = []
    for y in range(H):
        f = d[y * (size + 1)]; r = bytearray(d[y * (size + 1) + 1:(y + 1) * (size + 1)])
        for x in range(size) if f else ():
            a = r[x - 3] if x > 2 else 0; u = last[x]; c = last[x - 3] if x > 2 else 0
            if f == 4: p = a + u - c; q = min((abs(p - a), 0, a), (abs(p - u), 1, u), (abs(p - c), 2, c))[2]
            else: q = (0, a, u, (a + u) // 2)[f]
            r[x] = (r[x] + q) & 255
        lines.append(bytes(r)); last = r
    return lines
bad = 0
for n, _ in steps:
    if open(f"{out}/{n}-a.png", "rb").read() == open(f"{out}/{n}-b.png", "rb").read(): print("ok   " + n); continue
    a, b = rows(f"{out}/{n}-a.png"), rows(f"{out}/{n}-b.png"); wrong = [y for y in range(40, H) if a[y] != b[y]] # the clock is above
    print(("ok   " if not wrong else "FAIL ") + n, f"lines {wrong[0]} to {wrong[-1]} differ" if wrong else ""); bad += bool(wrong)
sys.exit(bad > 0)
