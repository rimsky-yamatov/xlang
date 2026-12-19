const limit = 100

fn add(a: int, b: int) int {
  return a + b
}

fn helper() int {
  return 1
}

fn bounded(n: int) int {
  if n > limit {
    return limit
  }
  return n
}

fn first<T>(items: array<T>) T {
  return items[0]
}

enum Level {
  Low, High
}
