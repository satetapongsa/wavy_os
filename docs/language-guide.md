# The Wavy language guide

Wavy is the programming language of Wavy OS. The desktop and its built-in apps are written in it.
Open the **Studio** app and press `Ctrl+R` to run a program, or type `wavy file.wv` in the terminal.

Every keyword has an English and a Thai form, and you can mix them. This guide is also available [in Thai](คู่มือภาษา%20Wavy.md).

## First steps

```wavy
let name = "world"
print("Hello {name}!")         // { } puts a value into the text

ให้ age = 20                    // the same as let
พิมพ์("In 5 years: {age + 5}")   // the same as print
```

A statement ends at the end of the line. No `;` is needed.

## Types of data

```wavy
let n = 3.5                    // number
let s = "text"                 // text
let raw = 'nothing {here} is replaced'
let ok = true                  // true / false
let none = null                // empty
let list = [1, 2, 3]           // list
let map = {name: "Fah", age: 9}   // names and values
print(list[0], map.name, map["age"], map.missing ?? "not found")
```

## Conditions and loops

```wavy
let score = 72
if score >= 80 { print("very good") } else if score >= 50 { print("passed") } else { print("try again") }

for i in 0..3 { print(i) }              // 0 1 2
for x in ["a", "b"] { print(x) }
for i, x in ["a", "b"] { print(i, x) }   // position and value
for k, v in {a: 1, b: 2} { print(k, v) }

let n = 3
while n > 0 { n -= 1 }

match score { 0 => print("zero")
  70, 71, 72 => print("low seventies")
  else => print("something else") }
```

## Functions

```wavy
fn add(a, b = 1) { return a + b }
fn double(x) => x * 2                    // one-line form
print(add(2), add(2, 5), double(4))

let big = [5, 12, 8].filter(fn(x) => x > 6).map(double)
print(big)

งาน greet(who) { คืนค่า "Hello {who}" }   // fn and return in Thai
พิมพ์(greet("sea"))
```

## Your own types

```wavy
type Animal {
  fn init(name) { self.name = name }
  fn speak() => "..."
  fn show() { print("{self.name}: {self.speak()}") }
}
type Cat < Animal { fn speak() => "meow" }
Cat("Som").show()
```

## Errors

```wavy
try { throw "something went wrong" } catch e { print("caught:", e) }
```

## Built-in functions

| Type | Functions |
|---|---|
| Text | `len sub find has starts ends split chars trim upper lower replace repeat pad` |
| List | `len push pop first last insert remove remove_at index has slice reverse sort map filter find reduce extend join copy clear` |
| Map | `len keys values has get remove merge copy` |
| General | `print input str num int len type_of abs floor ceil round min max clamp chr ord` |
| `math` | `sin cos tan sqrt pow log exp random pi` |
| `time` | `now unix date sleep` |
| `fs` | `read write append list stat exists mkdir rename remove error` |
| `json` | `str parse` |

```wavy
let people = [{name: "Nok", age: 30}, {name: "Pla", age: 25}]
people.sort(fn(a, b) => a.age - b.age)
print(people.map(fn(p) => p.name).join(", "))
print(json.parse(json.str({x: [1, 2]})).x[1])
```

## Several files

`use "file.wv" as name` loads a file from the same folder. Call its functions with `name.function()`.

## All Thai keywords

| English | Thai | English | Thai |
|---|---|---|---|
| `let` | `ให้` | `true` | `จริง` |
| `fn` | `งาน` | `false` | `เท็จ` |
| `if` | `ถ้า` | `null` | `ว่าง` |
| `else` | `ไม่งั้น` | `and` | `และ` |
| `for` | `วน` | `or` | `หรือ` |
| `in` | `ใน` | `not` | `ไม่` |
| `while` | `ขณะที่` | `try` | `ลอง` |
| `return` | `คืนค่า` | `catch` | `ดักจับ` |
| `break` | `หยุด` | `throw` | `โยน` |
| `continue` | `ข้าม` | `type` | `แบบ` |
| `use` | `ใช้` | `self` | `ตัวเอง` |
| `as` | `เป็น` | `super` | `ตัวแม่` |
| `match` | `เทียบ` | `print` | `พิมพ์` |

## Write your own app

Save the file in the `Apps` folder and press `Ctrl+R` in Studio. The app appears on the machine at once.

```wavy
let app = {name: "Counter", w: 320, h: 200}

fn start(win, arg) {
  let n = 0
  return {draw: fn(ui) {
    ui.titlebar("Counter")
    ui.text(160, 80, str(n), 40, null, 700, 1)
    if ui.button(110, 130, 100, 32, "Add", "primary") { n += 1 }
  }}
}
```

- `app` gives the name and the window size. You can add `min_w`, `min_h` or `fixed: true`.
- `start` is called when the app opens. It must return a map with `draw`.
- `draw(ui)` draws the window again whenever something changes. The size is in `ui.w` and `ui.h`.
- For movement, add `tick: fn(now) => true` and `live: true`.

`ui` can draw: `text label paragraph button icon_button switch slider segments row field scroll titlebar hit`

Draw your own pictures with `ui.g`:

| Function | Meaning |
|---|---|
| `fill(x, y, w, h, colour)` | Filled rectangle |
| `rect(x, y, w, h, radius, colour)` | Rectangle with round corners |
| `circle(x, y, radius, colour)` | Circle |
| `line(x1, y1, x2, y2, width, colour)` | Line |
| `path(path, x, y, size, colour)` | SVG-style shape |
| `text(x, y, text, size, colour, weight, align)` | Text |

Colours are written as `0xRRGGBB`, for example `0xff8800`.

For a full example, see `Apps/คลื่น.wv`. The code of the built-in apps is in `/system/apps`.
