// error: expected Node, found ?Node
struct Node {
  value: int
}
fn take(n: Node) int {
  return n.value
}
fn main() {
  let m: ?Node = null
  take(m)
}
