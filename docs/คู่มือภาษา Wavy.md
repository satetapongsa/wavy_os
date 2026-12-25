# คู่มือภาษา Wavy

ภาษา Wavy เป็นภาษาเขียนโปรแกรมของ Wavy OS หน้าจอและแอปทุกตัวในระบบเขียนด้วยภาษานี้
เปิดแอป **สตูดิโอ** แล้วกด `Ctrl+R` เพื่อรัน หรือสั่งในเทอร์มินัลว่า `wavy ไฟล์.wv`

คำสั่งทุกคำมีทั้งภาษาอังกฤษและภาษาไทย ใช้ปนกันได้

## เริ่มต้น

```wavy
let name = "โลก"
print("สวัสดี {name}!")        // ใส่ค่าลงในข้อความด้วย { }

ให้ อายุ = 20
พิมพ์("อีก 5 ปีจะอายุ {อายุ + 5}")
```

จบบรรทัดคือจบคำสั่ง ไม่ต้องใส่ `;`

## ชนิดข้อมูล

```wavy
let n = 3.5                    // ตัวเลข
let s = "ข้อความ"              // ข้อความ
let raw = 'ไม่แปล {อะไรเลย}'
let ok = true                  // จริง / เท็จ
let none = null                // ว่าง
let list = [1, 2, 3]           // รายการ
let map = {ชื่อ: "ฟ้า", อายุ: 9}   // ตารางชื่อกับค่า
print(list[0], map.ชื่อ, map["อายุ"], map.ไม่มี ?? "ไม่พบ")
```

## เงื่อนไขและการวน

```wavy
let score = 72
if score >= 80 { print("ดีมาก") } else if score >= 50 { print("ผ่าน") } else { print("ลองใหม่") }

for i in 0..3 { print(i) }              // 0 1 2
for x in ["ก", "ข"] { print(x) }
for i, x in ["ก", "ข"] { print(i, x) }   // ลำดับและค่า
for k, v in {a: 1, b: 2} { print(k, v) }

let n = 3
while n > 0 { n -= 1 }

match score { 0 => print("ศูนย์")
  70, 71, 72 => print("เจ็ดสิบต้น ๆ")
  else => print("อื่น ๆ") }
```

## ฟังก์ชัน

```wavy
fn add(a, b = 1) { return a + b }
fn double(x) => x * 2                    // แบบบรรทัดเดียว
print(add(2), add(2, 5), double(4))

let big = [5, 12, 8].filter(fn(x) => x > 6).map(double)
print(big)

งาน ทักทาย(ใคร) { คืนค่า "สวัสดี {ใคร}" }
พิมพ์(ทักทาย("ทะเล"))
```

## สร้างชนิดของตัวเอง

```wavy
type Animal {
  fn init(name) { self.name = name }
  fn speak() => "..."
  fn show() { print("{self.name}: {self.speak()}") }
}
type Cat < Animal { fn speak() => "เหมียว" }
Cat("ส้ม").show()
```

## จัดการข้อผิดพลาด

```wavy
try { throw "มีบางอย่างผิด" } catch e { print("จับได้:", e) }
```

## คำสั่งของข้อมูล

| ชนิด | คำสั่ง |
|---|---|
| ข้อความ | `len sub find has starts ends split chars trim upper lower replace repeat pad` |
| รายการ | `len push pop first last insert remove remove_at index has slice reverse sort map filter find reduce extend join copy clear` |
| ตาราง | `len keys values has get remove merge copy` |
| ทั่วไป | `print input str num int len type_of abs floor ceil round min max clamp chr ord` |
| `math` | `sin cos tan sqrt pow log exp random pi` |
| `time` | `now unix date sleep` |
| `fs` | `read write append list stat exists mkdir rename remove error` |
| `json` | `str parse` |

```wavy
let people = [{name: "นก", age: 30}, {name: "ปลา", age: 25}]
people.sort(fn(a, b) => a.age - b.age)
print(people.map(fn(p) => p.name).join(", "))
print(json.parse(json.str({x: [1, 2]})).x[1])
```

## แยกไฟล์

`use "ชื่อไฟล์.wv" as ชื่อ` โหลดไฟล์ข้าง ๆ แล้วเรียก `ชื่อ.ฟังก์ชัน()`

## คำไทยทั้งหมด

| อังกฤษ | ไทย | อังกฤษ | ไทย |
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

## เขียนแอปของตัวเอง

เก็บไฟล์ไว้ในโฟลเดอร์ `Apps` แล้วกด `Ctrl+R` ในสตูดิโอ แอปจะขึ้นในเครื่องทันที

```wavy
let app = {name: "นับเลข", w: 320, h: 200}

fn start(win, arg) {
  let n = 0
  return {draw: fn(ui) {
    ui.titlebar("นับเลข")
    ui.text(160, 80, str(n), 40, null, 700, 1)
    if ui.button(110, 130, 100, 32, "เพิ่ม", "primary") { n += 1 }
  }}
}
```

- `app` บอกชื่อและขนาดหน้าต่าง ใส่ `min_w` `min_h` หรือ `fixed: true` เพิ่มได้
- `start` ถูกเรียกเมื่อเปิดแอป ต้องคืนตารางที่มี `draw`
- `draw(ui)` วาดหน้าต่างใหม่ทุกครั้งที่มีอะไรเปลี่ยน ขนาดอยู่ใน `ui.w` และ `ui.h`
- อยากให้ขยับเอง ใส่ `tick: fn(now) => true` และ `live: true`

ของที่วาดได้จาก `ui`: `text label paragraph button icon_button switch slider segments row field scroll titlebar hit`

วาดภาพเองได้จาก `ui.g`:

| คำสั่ง | ความหมาย |
|---|---|
| `fill(x, y, w, h, สี)` | สี่เหลี่ยมทึบ |
| `rect(x, y, w, h, มุมโค้ง, สี)` | สี่เหลี่ยมมุมโค้ง |
| `circle(x, y, รัศมี, สี)` | วงกลม |
| `line(x1, y1, x2, y2, หนา, สี)` | เส้น |
| `path(เส้นทาง, x, y, ขนาด, สี)` | รูปทรงแบบ SVG |
| `text(x, y, ข้อความ, ขนาด, สี, ความหนา, จัดแนว)` | ตัวอักษร |

สีเขียนเป็น `0xRRGGBB` เช่น `0xff8800`

ดูตัวอย่างเต็มได้ที่ `Apps/คลื่น.wv` และโค้ดของแอปในระบบที่ `/system/apps`
