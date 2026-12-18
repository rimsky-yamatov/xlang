const io = @import("std.io")
const arr = @import("std.array")

fn is_prime(n: int) bool {
  if n < 2 {
    return false
  }
  let d = 2
  for d * d <= n {
    if n % d == 0 {
      return false
    }
    d += 1
  }
  return true
}

fn main() {
  let primes: array<int> = []
  let n = 2
  for arr::len(primes) < 10 {
    if is_prime(n) {
      arr::push(primes, n)
    }
    n += 1
  }
  for p in primes {
    io::println(p)
  }
}
