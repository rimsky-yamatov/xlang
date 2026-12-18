const io = @import("std/io")
const str = @import("std/string")

interface Shape {
  fn area() int
  fn name() string
}

struct Square : Shape {
  side: int
  fn area() int {
    return side * side
  }
  fn name() string {
    return "square"
  }
}

struct Rect : Shape {
  w: int
  h: int
  fn area() int {
    return w * h
  }
  fn name() string {
    return "rect"
  }
}

fn main() {
  let shapes: array<Shape> = [Square(3), Rect(2, 5)]
  for s in shapes {
    io::println(s.name() + ": " + str::from_int(s.area()))
  }
}
