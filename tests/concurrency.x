const t = @import("std.test")
const sync = @import("std.sync")

struct Shared {
  n: int
}

fn producer(c: chan<int>, from: int, count: int) {
  let i = 0
  for i < count {
    sync::send(c, from + i)
    i += 1
  }
}

fn bump(s: Shared, m: int, times: int) {
  let i = 0
  for i < times {
    sync::lock(m)
    s.n += 1
    sync::unlock(m)
    i += 1
  }
}

fn greeter(c: chan<string>) {
  sync::send(c, "hello")
  sync::send(c, "world")
  sync::close(c)
}

fn main() {
  let c: chan<int> = sync::chan(4)
  let h1 = spawn producer(c, 0, 50)
  let h2 = spawn producer(c, 100, 50)
  let sum = 0
  let got = 0
  for got < 100 {
    sum += sync::recv(c)
    got += 1
  }
  sync::join(h1)
  sync::join(h2)
  t::eq_int(sum, 7450, "two producers, one consumer")

  let shared = Shared(0)
  let m = sync::mutex()
  let a = spawn bump(shared, m, 2000)
  let b = spawn bump(shared, m, 2000)
  let d = spawn bump(shared, m, 2000)
  sync::join(a)
  sync::join(b)
  sync::join(d)
  t::eq_int(shared.n, 6000, "mutex protects a shared counter")

  let words: chan<string> = sync::chan(1)
  let g = spawn greeter(words)
  let joined = ""
  for !sync::drained(words) {
    let w = sync::recv(words)
    if w != "" {
      joined += w + " "
    }
  }
  sync::join(g)
  t::eq_str(joined, "hello world ", "string channel with close/drained")
}
