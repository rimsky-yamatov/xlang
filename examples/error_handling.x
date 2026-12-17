const io = @import("std.io")
const fs = @import("std.fs")

struct User {
  name: string
}

fn read_file(path: string) {
  if !fs::exists(path) {
    return error("file not found")
  }
  io::println("found it")
}

fn main() {
  let user: ?User = null
  read_file("test.txt")
}
