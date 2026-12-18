#include "fmt.h"
#include "ast.h"
#include "lexer.h"
#include "parser.h"
#include "util.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void fmt_expr(StrBuf *out, Node *e);
static void fmt_block(StrBuf *out, Node *block, int indent);
static void fmt_type(StrBuf *out, Node *t);

static void ind(StrBuf *out, int n) { for (int i = 0; i < n; i++) sb_append(out, "  "); }

static void fmt_type(StrBuf *out, Node *t) {
    if (!t) return;
    switch (t->tek) {
        case TY_POINTER: sb_append_char(out, '*'); fmt_type(out, t->a); break;
        case TY_NULLABLE: sb_append_char(out, '?'); fmt_type(out, t->a); break;
        case TY_GENERIC:
            sb_append(out, t->str); sb_append_char(out, '<');
            for (size_t i = 0; i < t->list.len; i++) { if (i) sb_append(out, ", "); fmt_type(out, t->list.items[i]); }
            sb_append_char(out, '>');
            break;
        default: sb_append(out, t->str); break;
    }
}

static bool is_atomic(Node *e) {
    switch (e->kind) {
        case ND_INT_LIT: case ND_FLOAT_LIT: case ND_STRING_LIT: case ND_CHAR_LIT:
        case ND_BOOL_LIT: case ND_NULL_LIT: case ND_IDENT: case ND_CALL:
        case ND_INDEX: case ND_FIELD_ACCESS: case ND_NS_ACCESS: case ND_ARRAY_LIT:
            return true;
        default: return false;
    }
}

static void fmt_expr_paren_if_needed(StrBuf *out, Node *e) {
    if (is_atomic(e)) fmt_expr(out, e);
    else { sb_append_char(out, '('); fmt_expr(out, e); sb_append_char(out, ')'); }
}

static void fmt_expr(StrBuf *out, Node *e) {
    switch (e->kind) {
        case ND_INT_LIT: sb_appendf(out, "%lld", e->ival); break;
        case ND_FLOAT_LIT: { char b[64]; snprintf(b, sizeof(b), "%g", e->fval); sb_append(out, b); break; }
        case ND_STRING_LIT: {
            sb_append_char(out, '"');
            for (char *p = e->str; *p; p++) {
                if (*p == '"' || *p == '\\') sb_append_char(out, '\\');
                if (*p == '\n') { sb_append(out, "\\n"); continue; }
                sb_append_char(out, *p);
            }
            sb_append_char(out, '"');
            break;
        }
        case ND_CHAR_LIT: sb_append_char(out, '\''); sb_append(out, e->str); sb_append_char(out, '\''); break;
        case ND_BOOL_LIT: sb_append(out, e->bval ? "true" : "false"); break;
        case ND_NULL_LIT: sb_append(out, "null"); break;
        case ND_IDENT: sb_append(out, e->str); break;
        case ND_ARRAY_LIT:
            sb_append_char(out, '[');
            for (size_t i = 0; i < e->list.len; i++) { if (i) sb_append(out, ", "); fmt_expr(out, e->list.items[i]); }
            sb_append_char(out, ']');
            break;
        case ND_BINARY:
            fmt_expr_paren_if_needed(out, e->a);
            sb_append_char(out, ' '); sb_append(out, e->str); sb_append_char(out, ' ');
            fmt_expr_paren_if_needed(out, e->b);
            break;
        case ND_UNARY:
            if (strcmp(e->str, "unwrap") == 0) { fmt_expr_paren_if_needed(out, e->a); sb_append_char(out, '!'); break; }
            sb_append(out, e->str);
            fmt_expr_paren_if_needed(out, e->a);
            break;
        case ND_SPAWN:
            sb_append(out, "spawn ");
            fmt_expr(out, e->a);
            break;
        case ND_CALL:
            fmt_expr(out, e->a);
            sb_append_char(out, '(');
            for (size_t i = 0; i < e->list.len; i++) { if (i) sb_append(out, ", "); fmt_expr(out, e->list.items[i]); }
            sb_append_char(out, ')');
            break;
        case ND_INDEX:
            fmt_expr(out, e->a); sb_append_char(out, '['); fmt_expr(out, e->b); sb_append_char(out, ']');
            break;
        case ND_FIELD_ACCESS:
            fmt_expr(out, e->a); sb_append_char(out, '.'); sb_append(out, e->str);
            break;
        case ND_NS_ACCESS:
            fmt_expr(out, e->a); sb_append(out, "::"); sb_append(out, e->str);
            break;
        case ND_IMPORT:
            sb_append(out, "@import(\""); sb_append(out, e->str); sb_append(out, "\")");
            break;
        case ND_CIMPORT:
            sb_append(out, "@c(\""); sb_append(out, e->str); sb_append(out, "\")");
            break;
        default: break;
    }
}

static void fmt_stmt(StrBuf *out, Node *s, int indent) {
    ind(out, indent);
    switch (s->kind) {
        case ND_LET:
            sb_append(out, s->bval ? "const " : "let ");
            sb_append(out, s->str);
            if (s->type_ann) { sb_append(out, ": "); fmt_type(out, s->type_ann); }
            sb_append(out, " = ");
            fmt_expr(out, s->a);
            sb_append_char(out, '\n');
            break;
        case ND_ASSIGN:
            fmt_expr(out, s->a); sb_append_char(out, ' '); sb_append(out, s->str); sb_append_char(out, ' '); fmt_expr(out, s->b);
            sb_append_char(out, '\n');
            break;
        case ND_EXPR_STMT:
            fmt_expr(out, s->a);
            sb_append_char(out, '\n');
            break;
        case ND_IF:
            sb_append(out, "if "); fmt_expr(out, s->a); sb_append(out, " {\n");
            fmt_block(out, s->b, indent + 1);
            ind(out, indent); sb_append(out, "}");
            if (s->c) {
                sb_append(out, " else ");
                if (s->c->kind == ND_IF) {
                    StrBuf tmp; sb_init(&tmp);
                    fmt_stmt(&tmp, s->c, 0);
                    sb_append(out, tmp.data);
                    sb_free(&tmp);
                    return; /* fmt_stmt already appended the trailing newline */
                } else {
                    sb_append(out, "{\n");
                    fmt_block(out, s->c, indent + 1);
                    ind(out, indent); sb_append(out, "}\n");
                }
            } else sb_append_char(out, '\n');
            break;
        case ND_FOR_COND:
            sb_append(out, "for "); fmt_expr(out, s->a); sb_append(out, " {\n");
            fmt_block(out, s->b, indent + 1);
            ind(out, indent); sb_append(out, "}\n");
            break;
        case ND_FOR_IN:
            sb_append(out, "for "); sb_append(out, s->str); sb_append(out, " in "); fmt_expr(out, s->a); sb_append(out, " {\n");
            fmt_block(out, s->b, indent + 1);
            ind(out, indent); sb_append(out, "}\n");
            break;
        case ND_BREAK: sb_append(out, "break\n"); break;
        case ND_CONTINUE: sb_append(out, "continue\n"); break;
        case ND_RETURN:
            sb_append(out, "return");
            if (s->a) { sb_append_char(out, ' '); fmt_expr(out, s->a); }
            sb_append_char(out, '\n');
            break;
        default: break;
    }
}

static void fmt_block(StrBuf *out, Node *block, int indent) {
    for (size_t i = 0; i < block->list.len; i++) fmt_stmt(out, block->list.items[i], indent);
}

static void fmt_fn(StrBuf *out, Node *fn, int indent) {
    ind(out, indent);
    sb_append(out, "fn "); sb_append(out, fn->str);
    if (fn->list2.len) {
        sb_append_char(out, '<');
        for (size_t i = 0; i < fn->list2.len; i++) {
            if (i) sb_append(out, ", ");
            sb_append(out, ((Node *)fn->list2.items[i])->str);
        }
        sb_append_char(out, '>');
    }
    sb_append_char(out, '(');
    for (size_t i = 0; i < fn->list.len; i++) {
        if (i) sb_append(out, ", ");
        Node *p = fn->list.items[i];
        sb_append(out, p->str);
        if (p->type_ann) { sb_append(out, ": "); fmt_type(out, p->type_ann); }
    }
    sb_append_char(out, ')');
    if (fn->type_ann) { sb_append_char(out, ' '); fmt_type(out, fn->type_ann); }
    if (fn->a) {
        sb_append(out, " {\n");
        fmt_block(out, fn->a, indent + 1);
        ind(out, indent); sb_append(out, "}\n");
    } else {
        sb_append_char(out, '\n');
    }
}

static void fmt_item(StrBuf *out, Node *item) {
    switch (item->kind) {
        case ND_LET:
            sb_append(out, item->bval ? "const " : "let ");
            sb_append(out, item->str);
            if (item->type_ann) { sb_append(out, ": "); fmt_type(out, item->type_ann); }
            sb_append(out, " = ");
            fmt_expr(out, item->a);
            sb_append_char(out, '\n');
            break;
        case ND_FN_DECL:
            fmt_fn(out, item, 0);
            break;
        case ND_STRUCT_DECL:
            sb_append(out, "struct "); sb_append(out, item->str);
            if (item->a && item->a->list.len) {
                sb_append_char(out, '<');
                for (size_t q = 0; q < item->a->list.len; q++) {
                    if (q) sb_append(out, ", ");
                    sb_append(out, ((Node *)item->a->list.items[q])->str);
                }
                sb_append_char(out, '>');
            }
            if (item->list2.len) {
                sb_append(out, " : ");
                for (size_t i = 0; i < item->list2.len; i++) { if (i) sb_append(out, ", "); sb_append(out, ((Node *)item->list2.items[i])->str); }
            }
            sb_append(out, " {\n");
            for (size_t i = 0; i < item->list.len; i++) {
                Node *m = item->list.items[i];
                if (m->kind == ND_FN_DECL) { fmt_fn(out, m, 1); sb_append_char(out, '\n'); }
                else { ind(out, 1); sb_append(out, m->str); sb_append(out, ": "); fmt_type(out, m->type_ann); sb_append_char(out, '\n'); }
            }
            sb_append(out, "}\n");
            break;
        case ND_INTERFACE_DECL: case ND_TRAIT_DECL:
            sb_append(out, item->kind == ND_INTERFACE_DECL ? "interface " : "trait ");
            sb_append(out, item->str); sb_append(out, " {\n");
            for (size_t i = 0; i < item->list.len; i++) { fmt_fn(out, item->list.items[i], 1); }
            sb_append(out, "}\n");
            break;
        case ND_ENUM_DECL:
            sb_append(out, "enum "); sb_append(out, item->str); sb_append(out, " {\n");
            ind(out, 1);
            for (size_t i = 0; i < item->list.len; i++) { if (i) sb_append(out, ", "); sb_append(out, ((Node *)item->list.items[i])->str); }
            sb_append_char(out, '\n');
            sb_append(out, "}\n");
            break;
        case ND_USE_DECL:
            sb_append(out, "use "); sb_append(out, item->str); sb_append(out, " as "); sb_append(out, item->str2); sb_append_char(out, '\n');
            break;
        default: break;
    }
}

int cmd_fmt(const char *path) {
    const char *file = path ? path : "src/main.x";
    FILE *f = fopen(file, "rb");
    if (!f) { fprintf(stderr, "x: cannot open '%s'\n", file); return 1; }
    fseek(f, 0, SEEK_END); long sz = ftell(f); fseek(f, 0, SEEK_SET);
    char *buf = xmalloc((size_t)sz + 1);
    size_t got = fread(buf, 1, (size_t)sz, f);
    fclose(f);
    buf[got] = '\0';

    TokenList toks = lex(file, buf);
    Node *prog = parse(&toks, file);
    if (diag_has_errors()) { diag_print_all(); return 1; }

    StrBuf out; sb_init(&out);
    for (size_t i = 0; i < prog->list.len; i++) {
        if (i) sb_append_char(&out, '\n');
        fmt_item(&out, prog->list.items[i]);
    }
    fputs(out.data, stdout);
    sb_free(&out);
    return 0;
}
