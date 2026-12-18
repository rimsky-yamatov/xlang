const io = @import("std/io")
const mem = @import("std/mem")

fn main() {
  let x = 10
  let p: *int = &x
  io::println(*p)

  let buffer = mem::alloc(1024)
  mem::free(buffer)
}
