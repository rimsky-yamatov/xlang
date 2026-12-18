const io = @import("std/io")
const str = @import("std/string")
const arr = @import("std/array")
const std_map = @import("std/map")

enum Color {
  Red, Green, Blue
}

struct Point {
  x: int
  y: int

  fn sum() int {
    return x + y
  }
}

fn add(a: int, b: int) int {
  return a + b
}

fn greet(name) {
  io::println("Hello, " + name + "!")
}

fn classify(n: int) string {
  if n < 0 {
    return "negative"
  } else if n == 0 {
    return "zero"
  } else {
    return "positive"
  }
}

fn main() {
  // arithmetic + inference
  io::println(add(3, 4))
  let x = 10
  let y = 3.5
  io::println(x)
  io::println(y)

  // strings
  greet("World")
  let s = "  Hello X  "
  io::println(str::trim(s))
  io::println(str::upper("abc"))
  io::println(str::len("hello"))

  // control flow
  io::println(classify(-5))
  io::println(classify(0))
  io::println(classify(5))

  // loops
  let i = 0
  for i < 5 {
    io::print(i)
    io::print(" ")
    i += 1
  }
  io::println("")

  // arrays
  let nums: array<int> = [5, 3, 1, 4, 2]
  arr::sort(nums)
  for n in nums {
    io::print(n)
    io::print(" ")
  }
  io::println("")
  io::println(arr::len(nums))

  // maps
  let m = std_map::new()
  std_map::set(m, "a", 1)
  std_map::set(m, "b", 2)
  io::println(std_map::get(m, "a"))
  io::println(std_map::has(m, "c"))

  // structs + enums
  let p = Point(3, 4)
  io::println(p.sum())
  io::println(Color::Green)

  // bool logic
  let ok = (x > 5) && (y < 10.0)
  io::println(ok)

  // array of strings
  let words: array<string> = ["foo", "bar", "baz"]
  for w in words {
    io::println(w)
  }
}
