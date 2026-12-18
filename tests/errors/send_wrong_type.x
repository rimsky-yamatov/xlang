// error: cannot send string on chan<int>
const sync = @import("std.sync")
fn main() {
  let c: chan<int> = sync::chan(1)
  sync::send(c, "x")
}
