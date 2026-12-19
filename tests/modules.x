const t = @import("std/test")
const mx = @import("lib/mathx")
const geo = @import("lib/geometry")
const strs = @import("vendor/strings")

fn helper() int {
  return 99
}

fn area_of(p: geo::Point) int {
  return p.sum()
}

fn main() {
  t::eq_int(mx::add(2, 3), 5, "function through an alias")
  t::eq_int(mx::helper(), 1, "helper in lib/mathx")
  t::eq_int(geo::helper(), 2, "helper in lib/geometry")
  t::eq_int(helper(), 99, "the entry module keeps its own helper")
  t::eq_int(mx::limit, 100, "global through an alias")
  t::eq_int(mx::bounded(500), 100, "a module function uses its own global")
  let p = geo::Point(3, 4)
  t::eq_int(area_of(p), 7, "struct from a module: constructor and type")
  let s: geo::Shape = geo::Square(3)
  t::eq_int(geo::describe(s), 11, "interface, struct and functions across the files of a folder module")
  t::eq_int(geo::origin().x, 0, "function returning a module's struct")
  t::eq_int(mx::first([7, 8]), 7, "generic function in a module")
  let lv: mx::Level = mx::Level::High
  t::assert(lv == mx::Level::High, "enum of a module: type and variant")
  t::assert(lv != mx::Level::Low, "enum variants differ")
  t::eq_str(strs::shout("hi"), "hi!", "module found under expansion/ (not part of its name)")
}
