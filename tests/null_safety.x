const t = @import("std/test")

struct Node {
  value: int
  next: ?Node
}

fn find(items: array<Node>, want: int) ?Node {
  for n in items {
    if n.value == want {
      return n
    }
  }
  return null
}

fn value_or(n: ?Node, fallback: int) int {
  if n == null {
    return fallback
  }
  return n.value
}

fn main() {
  let a = Node(1, null)
  let b = Node(2, a)
  let items: array<Node> = [a, b]

  let hit = find(items, 2)
  if hit != null {
    t::eq_int(hit.value, 2, "narrowed inside if != null")
  } else {
    t::assert(false, "find(2) must not be null")
  }

  let miss = find(items, 9)
  t::assert(miss == null, "find(9) is null")
  t::eq_int(value_or(miss, 7), 7, "guard: if x == null { return }")
  t::eq_int(value_or(hit, 7), 2, "guard keeps the value")

  t::eq_int(find(items, 1)!.value, 1, "x! unwraps")
  let chosen = find(items, 9) ?? a
  t::eq_int(chosen.value, 1, "?? supplies a fallback")

  let linked = b.next
  t::assert(linked != null && linked.value == 1, "narrowing across &&")
  t::assert(a.next == null, "null field")
}
