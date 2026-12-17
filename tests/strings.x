const io = @import("std.io")
const str = @import("std.string")

fn main() {
  if str::upper("abc") == "ABC" {
    io::println("strings ok")
  } else {
    io::println("FAIL")
  }
}
