const io = @import("std/io")
const t = @import("std/test")

fn swap(a: *int, b: *int) {
  let tmp = *a
  *a = *b
  *b = tmp
}

fn main() {
  let x = 1
  let y = 2
  swap(&x, &y)
  t::eq_int(x, 2, "swap: x")
  t::eq_int(y, 1, "swap: y")
}
