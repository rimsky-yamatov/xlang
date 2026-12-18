const t = @import("std/test")

interface Shape {
  fn area() int
  fn scale(k: int) int
}

struct Sq : Shape {
  s: int
  fn area() int {
    return s * s
  }
  fn scale(k: int) int {
    return s * k
  }
}

struct Rect : Shape {
  w: int
  h: int
  fn area() int {
    return w * h
  }
  fn scale(k: int) int {
    return w * h * k
  }
}

fn area_of(sh: Shape) int {
  return sh.area()
}

fn make(big: bool) Shape {
  if big {
    return Rect(10, 10)
  }
  return Sq(2)
}

fn main() {
  t::eq_int(area_of(Sq(3)), 9, "Sq through interface")
  t::eq_int(area_of(Rect(2, 5)), 10, "Rect through interface")
  let shapes: array<Shape> = [Sq(1), Rect(2, 2), make(true)]
  let total = 0
  for s in shapes {
    total += s.area()
  }
  t::eq_int(total, 105, "array of interface values")
  let s: Shape = make(false)
  t::eq_int(s.scale(5), 10, "method with argument through vtable")
}
