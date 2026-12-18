const io = @import("std.io")
const str = @import("std.string")

fn main() {
  let i = 1
  for i <= 15 {
    if i % 15 == 0 {
      io::println("FizzBuzz")
    } else if i % 3 == 0 {
      io::println("Fizz")
    } else if i % 5 == 0 {
      io::println("Buzz")
    } else {
      io::println(str::from_int(i))
    }
    i += 1
  }
}
