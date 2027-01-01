#!/usr/bin/env python3
"""Random use of the desktop: python3 monkey.py SEED COUNT prints commands for the headless mode."""
import random, sys
r = random.Random(int(sys.argv[1])); count = int(sys.argv[2]); w, h = 1100, 720
apps = "files surf notes studio terminal calendar photos paint calc clock 2048 wifi nettest downloads monitor settings".split()
names = ["Files", "Surf", "Notes", "Studio", "Terminal", "Calendar", "Photos", "Paint", "Calculator", "Clock", "2048", "Monitor", "Settings"]
keys = ("enter esc tab backspace delete up down left right home end pageup pagedown f1 f2 f3 f4 f5 f11 print ctrl+a ctrl+c ctrl+v ctrl+x ctrl+z ctrl+shift+z ctrl+n "
        "ctrl+s ctrl+f ctrl+r ctrl+w ctrl+m ctrl+, ctrl+t ctrl+l alt+tab ctrl+space alt+space ctrl+shift+n ctrl+up ctrl+left shift+left shift+down cmd+q numlock capslock kp7 kp5 kp. kpplus ctrl+= ctrl+- ctrl+0 ctrl+kpplus shift+tab").split()
words = ["hello", "สวัสดี", "น้ำผึ้ง", "123", "a b", "0", "{x}", "\"", "let x = 1", "กรุงเทพ", "é", "(", "ๆ", "/", "..", "echo hi", "ls"]
print("wait 600")
for _ in range(count):
    k = r.random(); x, y = r.randrange(-5, w + 5), r.randrange(-5, h + 5)
    if k < .06: print("key alt+space"); print("type " + r.choice(names)); print("wait 60"); print("key enter")
    elif k < .34: print(f"click {x} {y}")
    elif k < .38: print(f"click {r.randrange(330, 1000)} {h - 40}")
    elif k < .42: print(f"click {r.randrange(0, w)} 12")
    elif k < .47: print(f"rclick {x} {y}")
    elif k < .60:
        print(f"move {x} {y}"); print("down")
        for _ in range(r.randrange(1, 5)): print(f"move {r.randrange(-5, w + 5)} {r.randrange(-5, h + 5)}"); print("wait 17")
        print("up")
    elif k < .80: print("key " + r.choice(keys))
    elif k < .90: print("type " + r.choice(words))
    elif k < .97: print(f"scroll {r.choice([-9, -3, -1, 1, 3, 9])}")
    elif k < .985: w, h = r.choice([(1100, 720), (800, 600), (1440, 900), (640, 480), (1920, 1080)]); print(f"size {w} {h}")
    if r.random() < .5: print(f"wait {r.choice([5, 17, 40, 150])}")
print("wait 300"); print("shot end.png"); print("quit")
