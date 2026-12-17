const t = @import("std.test")

fn main() {
  let sum = 0
  let i = 0
  for i < 100 {
    i += 1
    if i % 2 == 0 {
      continue
    }
    if i > 9 {
      break
    }
    sum += i
  }
  t::eq_int(sum, 25, "while-style loop with break/continue")

  let nums: array<int> = [1, 2, 3, 4, 5, 6]
  let total = 0
  for n in nums {
    if n == 2 {
      continue
    }
    if n == 5 {
      break
    }
    total += n
  }
  t::eq_int(total, 8, "for-in with break/continue")
}
