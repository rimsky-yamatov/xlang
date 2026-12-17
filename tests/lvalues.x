const t = @import("std.test")

struct Box {
  n: int
  fn bump() {
    n += 1
  }
}

fn bump_twice(b: *Box) {
  b.bump()
  b.bump()
  b.n += 10
}

fn main() {
  let nums: array<int> = [1, 2, 3]
  nums[0] = 7
  nums[1] += 5
  t::eq_int(nums[0], 7, "array element assign")
  t::eq_int(nums[1], 7, "array element compound assign")

  let words: array<string> = ["a", "b"]
  words[1] = "z"
  words[0] += "!"
  t::eq_str(words[0], "a!", "string element +=")
  t::eq_str(words[1], "z", "string element assign")

  let b = Box(0)
  bump_twice(&b)
  t::eq_int(b.n, 12, "field access and methods through a pointer")
}
