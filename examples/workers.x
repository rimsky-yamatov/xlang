const io = @import("std/io")
const sync = @import("std/sync")

fn square_all(input: chan<int>, output: chan<int>) {
  for sync::wait(input) {
    let n = sync::recv(input)
    sync::send(output, n * n)
  }
  sync::close(output)
}

fn main() {
  let input: chan<int> = sync::chan(4)
  let output: chan<int> = sync::chan(4)
  let worker = spawn square_all(input, output)

  let i = 1
  for i <= 5 {
    sync::send(input, i)
    i += 1
  }
  sync::close(input)

  for sync::wait(output) {
    io::println(sync::recv(output))
  }
  sync::join(worker)
}
