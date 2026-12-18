const io = @import("std/io")

interface Printable {
  fn print()
}

trait Addable {
  fn add(other: Self) Self
}

struct User : Printable {
  name: string
  age: int

  fn hello() {
    io::println(name)
  }

  fn print() {
    io::println(name)
  }
}

fn main() {
  let user = User("Alice", 15)
  user.hello()
  user.print()
}
