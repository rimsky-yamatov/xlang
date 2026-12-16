/* fmt.h - `x fmt`: a small AST-driven pretty-printer for X source.
 * Always emits syntactically valid X that reparses to an equivalent AST;
 * it favors clear, consistent output (2-space indent, one blank line
 * between top-level items) over preserving the input's exact layout or
 * comments (comments are not attached to AST nodes in this draft and are
 * dropped by `x fmt` - see README). */
#ifndef X_FMT_H
#define X_FMT_H

/* Formats the file at `path` (or the project's src/main.x if NULL) and
 * prints the result to stdout. Returns 0 on success. */
int cmd_fmt(const char *path);

#endif /* X_FMT_H */
