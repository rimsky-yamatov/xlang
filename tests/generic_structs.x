const t = @import("std.test")
const arr = @import("std.array")

struct Stack<T> {
  items: array<T>

  fn push(x: T) {
    arr::push(items, x)
  }

  fn pop() T {
    let last = items[arr::len(items) - 1]
    arr::pop(items)
    return last
  }

  fn size() int {
    return arr::len(items)
  }
}

struct Pair<A, B> {
  first: A
  second: B

  fn get_first() A {
    return first
  }
}

fn sum_stack(s: Stack<int>) int {
  let total = 0
  for v in s.items {
    total += v
  }
  return total
}

fn main() {
  let nums: Stack<int> = Stack([])
  nums.push(3)
  nums.push(4)
  t::eq_int(sum_stack(nums), 7, "Stack<int> passed to a function")
  t::eq_int(nums.pop(), 4, "pop")
  t::eq_int(nums.size(), 1, "size")

  let words: Stack<string> = Stack([])
  words.push("a")
  words.push("b")
  t::eq_str(words.pop(), "b", "Stack<string>")

  let p = Pair(5, "five")
  t::eq_int(p.get_first(), 5, "inferred Pair<int, string>")
  t::eq_str(p.second, "five", "second field")
}
