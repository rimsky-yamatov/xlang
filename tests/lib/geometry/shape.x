interface Shape {
  fn area() int
}

struct Square : Shape {
  side: int

  fn area() int {
    return side * side
  }
}

fn origin() Point {
  return Point(0, 0)
}

fn describe(s: Shape) int {
  return s.area() + helper()
}
