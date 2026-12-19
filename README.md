# X

A statically typed language with strong type inference that transpiles to C. The
compiler (`x`) is written in C11 and ships with its own copy of
[TinyCC](https://repo.or.cz/tinycc.git) (vendored as a git submodule), so building and
running X programs needs nothing else installed.

## Quick start

```sh
git clone --recurse-submodules https://github.com/rimsky-yamatov/xlang.git
cd xlang
make                # builds ./x and the bundled TinyCC (toolchain/tcc)
./x new hello
cd hello && ../x run
```

If you cloned without `--recurse-submodules`: `git submodule update --init`.

`make` compiles TinyCC out-of-tree from `third_party/tinycc` into `toolchain/tcc`. `x`
only ever uses that copy (override with `X_TCC=/path/to/tcc`, or move the toolchain with
`X_TOOLCHAIN_DIR`). There is no download or auto-install step.

## Layout

```
src/            the compiler (lexer, parser, sema, codegen, driver)
runtime/        runtime + standard library, compiled into every X program
tests/          x test programs (assertions via std.test)
examples/       sample programs
third_party/    tinycc (submodule)
toolchain/      build output of the bundled TinyCC (not committed)
```

## CLI

```
x new <name>        create a project (alias: x init)
x std [module]      list the standard library and its signatures
x build [--release] / x run [-- args] / x check [file] / x emit-c [file] [-o out.c]
x fmt [file] / x test / x repl / x clean / x get <url> / x list / x remove <name>
```

`x new` creates:

```
myproj/
  src/main.x
  x.toml
  expansion/            extensions live here, at the project root
    std/                the standard library, one directory per module
      io/    std_io.c  std_io.h  api.txt
      string/ array/ map/ mem/ os/ fs/ path/ random/ http/ zip/ sqlite3/ test/ sync/ ...
```

Each `expansion/std/<module>/` holds the runtime source behind that module plus `api.txt`
(its signatures). Builds use these project-local copies when present (so you can read or
edit them) and fall back to the toolchain's copy otherwise. `x std install` refreshes
`expansion/std/` in an existing project; `x get <url>` fetches third-party extensions into
`expansion/` next to `std/`. The compiler core (`xruntime.c/h`) stays in the toolchain.

## Language notes

- `let` / `const` / `fn` / `struct` (fields + methods, implicit `self`) / `enum` /
  `interface` / `trait`, `array<T>`, `map<K,V>`, pointers (`&`, `*`), `null`,
  `error(...)`, `@import`, `@c("header.h")`, `use ... as`.
- Statements are newline separated. A line starting with `*`, `-`, `(` or `[` begins a
  new statement; it never continues the previous expression.
- `for cond { }`, `for x in array_or_string { }`, with `break` and `continue`.
- Assignments: variables, fields (also through a pointer: `p.x = 1`), array elements
  (`a[i] = v`, `a[i] += v`), and `*p = v`.
- **Interfaces are types.** A struct declares `struct Sq : Shape`; any such struct can be
  passed, stored in `array<Shape>`, or returned as `Shape`. Calls go through a vtable.
  Traits (which use `Self`) are compile-time only and cannot be used as types.
- **Generics** (monomorphized, one copy per distinct type-argument list):
  - Functions: `fn first<T>(items: array<T>) T { ... }`. Type arguments are inferred
    from the call's arguments (`first([1, 2])`).
  - Structs: `struct Stack<T> { items: array<T> ... }`, used as `Stack<int>`. Constructing
    one takes the type arguments from the annotation (`let s: Stack<int> = Stack([])`)
    or infers them from the field values (`Pair(5, "five")`).
  - Generic methods, explicit call-site type arguments (`f<int>(x)`), and constraints
    on type parameters are not supported. The body of a generic function is only
    checked when it is instantiated.
- **Null safety.** `null` is only accepted by nullable types `?T` (T = struct, interface,
  pointer, array or map). A `?T` value cannot be used as a `T` (field access, method
  calls, indexing, arguments...) until it is known to be non-null:
  - `if x != null { ... }` (also `else` of `x == null`, and `x != null && x.f`) narrows `x`;
  - `if x == null { return }` (or `break`/`continue`) narrows `x` for the rest of the block;
  - `x!` unwraps, aborting at run time if it is null; `x ?? fallback` supplies a default.
  Narrowing works on variables and parameters (not fields), and assigning to a narrowed
  variable inside the narrowed region is rejected. `?string` and `?int` are not supported yet.
- **Concurrency** (`const sync = @import("std/sync")`):
  - `let h = spawn worker(a, b)` runs a plain function on a new OS thread and yields an
    int thread id; `sync::join(h)` waits for it.
  - `chan<T>`: `sync::chan(capacity)`, `sync::send(c, v)`, `sync::recv(c)`,
    `sync::close(c)`, `sync::wait(c)` (blocks until a value is available, or returns false once
    the channel is closed and empty: `for sync::wait(c) { let v = sync::recv(c) ... }`),
    `sync::drained(c)`. Capacity is at least 1; `recv` on a drained channel returns the zero value.
    With several consumers on one channel `wait` can race with another `recv`.
  - `sync::mutex()`, `sync::lock(m)`, `sync::unlock(m)`, `sync::sleep_ms(n)`.
  - There is no `select`, and memory is shared: protect shared structs with a mutex or
    pass them through channels. Spawned functions cannot be methods.
- Struct values are heap references (`X_Foo*` in C). Every struct begins with a hidden
  type-info pointer used for interface dispatch.
- `x test` builds and runs every `tests/*.x`; a test passes when it exits with status 0.
  `std/test` provides `assert`, `eq_int`, `eq_str`.

## Modules and imports

**A file is a module and a folder is a module.** A module's name is its path below a
search root, without the `.x`:

| on disk | module name |
|---|---|
| `src/util.x` | `util` |
| `src/net/client.x` | `net/client` |
| `src/geometry/` (all `.x` files inside) | `geometry` |
| `expansion/vendor/strings.x` | `vendor/strings` |
| `expansion/std/io/` | `std/io` |

The search roots are the entry file's folder (normally `src/`) and `expansion/`.
**`expansion` is not part of a module's name**, which is why `expansion/std/io/` is simply
`std/io`. The entry file is the unnamed root module. All `.x` files directly inside a folder
form one module (they see each other's names); a nested folder is a separate module.

```
const io = @import("std/io")          // standard module: the project's expansion/std/io/
const client = @import("net/client")  // src/net/client.x
const geo = @import("geometry")       // the folder src/geometry/
const c = @c("math.h")                // a C header

client::connect(1)                    // function, struct constructor, global: alias::name
let p = geo::Point(3, 4)              // a struct of the module
fn area(p: geo::Point) int { ... }    // ... and its type
let lv: geo::Level = geo::Level::High // enums too
```

- Every module has its own namespace: its names are visible to other modules only through
  the import alias, and two modules may both declare `helper`. A module's own imports are
  private to it. Everything a module declares at the top level is public (no visibility
  modifiers yet).
- Inside a project, `std/<module>` names the project's `expansion/std/<module>/` (it must
  exist; `x std install` restores it). Outside a project (a single file, or this
  repository's `tests/`) the toolchain's copy is used.
- `@import("util.x")` and `@import("std.io")` are not accepted any more.
- The alias is used with `::` (`io::println`), the operator also used for enum variants;
  `.` is only for fields and methods.

## Standard library

`io string array map mem os fs path random test sync` are implemented in `runtime/`.
`http` (libcurl), `zip` (zlib) and `sqlite3` need those system libraries at build time
and are linked only for programs that import them.

## Not implemented yet

- A C ABI, and self-hosting. No `select`, `?string`/`?int`, or field-level null narrowing.
- `std.sqlite3` row iteration (only `exec`, `query_int`, `query_string`).
- `std.http`, `std.zip`, `std.sqlite3` were not rebuilt/tested in the last revision of
  this repository (no dev headers were available in the build environment).
- Map keys are strings only; array/map elements use 8-byte slots.
- Windows: `build.bat` is provided but has never been run on a real Windows host.

## Continuous integration

`.github/workflows/ci.yml` builds (including the bundled TinyCC), runs `make test`,
type-checks the examples, creates a fresh project, and builds `dist/xlang-<os>-<arch>.zip`
(`make dist`), checking that the zip works with the in-tree toolchain hidden. macOS and
Windows jobs run as experimental (`continue-on-error`). Pushing a tag `v*` runs
`release.yml`, which attaches the Linux zip to a GitHub release.

## Windows

`build.bat` builds `x.exe` (MinGW-w64 gcc) and builds the bundled TinyCC with
`third_party\tinycc\win32\build-tcc.bat` into `toolchain\tcc`. Untested.
