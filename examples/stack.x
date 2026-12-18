const io = @import("std/io")
const arr = @import("std/array")

struct Stack<T> {
  items: array<T>

  fn push(x: T) {
    arr::push(items, x)
  }

  fn pop() T {
    return arr::pop(items)
  }

  fn size() int {
    return arr::len(items)
  }
}

fn main() {
  let s: Stack<string> = Stack([])
  s.push("a")
  s.push("b")
  s.push("c")
  io::println(s.pop())
  io::println(s.pop())
  io::println(s.size())
}
