const t = @import("std.test")
const arr = @import("std.array")

fn identity<T>(x: T) T {
  return x
}

fn first<T>(items: array<T>) T {
  return items[0]
}

fn pick<A, B>(a: A, b: B, use_a: bool) A {
  if use_a {
    return a
  }
  return a
}

fn count_where<T>(items: array<T>, pred: bool) int {
  let n = 0
  for it in items {
    n += 1
  }
  return n
}

fn main() {
  t::eq_int(identity(41) + 1, 42, "identity<int>")
  t::eq_str(identity("hi"), "hi", "identity<string>")
  t::eq_int(first([7, 8, 9]), 7, "first<int>")
  t::eq_str(first(["a", "b"]), "a", "first<string>")
  t::eq_int(pick(5, "x", true), 5, "two type parameters")
  t::eq_int(count_where(["a", "b", "c"], true), 3, "generic loop")
}
