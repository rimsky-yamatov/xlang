const io = @import("std.io")

fn add(a: int, b: int) int {
  return a + b
}

fn main() {
  if add(2, 3) != 5 {
    io::println("FAIL")
  } else {
    io::println("basic ok")
  }
}
