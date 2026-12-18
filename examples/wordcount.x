const io = @import("std/io")
const str = @import("std/string")
const map = @import("std/map")

fn main() {
  let text = "the quick brown fox jumps over the lazy dog the end"
  let counts: map<string, int> = map::new()
  for word in str::split(text, " ") {
    if map::has(counts, word) {
      map::set(counts, word, map::get(counts, word) + 1)
    } else {
      map::set(counts, word, 1)
    }
  }
  io::println(map::get(counts, "the"))
  io::println(map::get(counts, "fox"))
}
