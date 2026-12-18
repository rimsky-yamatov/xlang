const io = @import("std/io")

struct User {
  name: string
  age: int
}

fn find(users: array<User>, name: string) ?User {
  for u in users {
    if u.name == name {
      return u
    }
  }
  return null
}

fn main() {
  let users: array<User> = [User("alice", 30), User("bob", 25)]

  let a = find(users, "alice")
  if a != null {
    io::println(a.age)
  }

  let c = find(users, "carol")
  if c == null {
    io::println("carol not found")
    return
  }
  io::println(c.age)
}
