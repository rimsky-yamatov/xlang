const io = @import("std.io")
const arr = @import("std.array")

fn first<T>(items: array<T>) T {
  return items[0]
}

struct Stack<T> {
  items: array<T>

  fn push(x: T) {
    arr::push(items, x)
  }

  fn size() int {
    return arr::len(items)
  }
}

fn main() {
  io::println(first([10, 20, 30]))
  io::println(first(["x", "y"]))

  let s: Stack<string> = Stack([])
  s.push("a")
  s.push("b")
  io::println(s.size())
}
