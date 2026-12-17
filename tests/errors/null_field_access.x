// error: cannot access field 'value' on non-struct type ?Node
struct Node {
  value: int
}
fn main() {
  let n: ?Node = null
  let v = n.value
}
