const io = @import("std/io")
const std_array = @import("std/array")
const std_map = @import("std/map")

fn main() {
  const numbers = [1, 2, 3]
  let values: array<int> = [1, 2, 3]
  std_array::push(values, 4)

  let users = std_map::new()
  std_map::set(users, "alice", 15)

  for item in values {
    io::println(item)
  }
}
