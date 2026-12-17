const t = @import("std.test")

fn main() {
  let a = 6
  let b = 3
  let p = &a
  *p = 10
  t::eq_int(a, 10, "deref assignment on its own line")
  let c = a
  -b
  t::eq_int(c, 10, "a leading '-' starts a new expression")
}
