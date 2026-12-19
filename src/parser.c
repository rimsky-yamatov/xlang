#include "parser.h"
#include "util.h"
#include <string.h>
#include <stdlib.h>
#include <stdio.h>

typedef struct {
    Token *toks;
    size_t len;
    size_t pos;
    const char *file;
} Parser;

static Token *cur(Parser *p) { return &p->toks[p->pos]; }
static Token *peekp(Parser *p, int off) {
    size_t i = p->pos + (size_t)off;
    if (i >= p->len) i = p->len - 1;
    return &p->toks[i];
}
static bool check(Parser *p, TokenKind k) { return cur(p)->kind == k; }
/* true when the current token starts a new source line. X has no statement
 * terminator, so tokens that could either continue an expression or begin a
 * new statement ('*', '-', '(', '[') only continue it on the same line. */
static bool nl_before(Parser *p) {
    return p->pos > 0 && p->toks[p->pos - 1].line < p->toks[p->pos].line;
}
static Token *advance_p(Parser *p) {
    Token *t = cur(p);
    if (p->pos + 1 < p->len) p->pos++;
    return t;
}
static bool match(Parser *p, TokenKind k) {
    if (check(p, k)) { advance_p(p); return true; }
    return false;
}
static Token *expect(Parser *p, TokenKind k, const char *what) {
    if (check(p, k)) return advance_p(p);
    diag_error(p->file, cur(p)->line, cur(p)->col,
               "expected %s but found %s", what, token_kind_name(cur(p)->kind));
    /* do not advance on failure; caller-side loops guarantee forward progress */
    return cur(p);
}

static Node *parse_expr(Parser *p);
static Node *parse_block(Parser *p);
static Node *parse_stmt(Parser *p);
static Node *parse_type_expr(Parser *p);
static Node *parse_fn_decl(Parser *p, bool is_method, const char *struct_name);

/* ---------------- types ---------------- */

static Node *parse_type_expr(Parser *p) {
    int line = cur(p)->line, col = cur(p)->col;
    if (match(p, TK_QUESTION)) {
        Node *n = node_new(ND_TYPE, p->file, line, col);
        n->tek = TY_NULLABLE;
        n->a = parse_type_expr(p);
        return n;
    }
    if (match(p, TK_STAR)) {
        Node *n = node_new(ND_TYPE, p->file, line, col);
        n->tek = TY_POINTER;
        n->a = parse_type_expr(p);
        return n;
    }
    if (!check(p, TK_IDENT)) {
        diag_error(p->file, line, col, "expected a type name but found %s", token_kind_name(cur(p)->kind));
        Node *n = node_new(ND_TYPE, p->file, line, col);
        n->tek = TY_NAMED;
        n->str = xstrdup("int"); /* placeholder so sema has something to chew on */
        return n;
    }
    char *name = xstrdup(advance_p(p)->text);
    while (check(p, TK_COLONCOLON) && p->toks[p->pos + 1].kind == TK_IDENT) {
        /* alias::Type: a type from an imported module */
        advance_p(p);
        const char *member = advance_p(p)->text;
        StrBuf q; sb_init(&q);
        sb_appendf(&q, "%s::%s", name, member);
        free(name);
        name = sb_take(&q);
    }
    Node *n = node_new(ND_TYPE, p->file, line, col);
    if (check(p, TK_LT)) {
        advance_p(p);
        n->tek = TY_GENERIC;
        n->str = name;
        pv_push(&n->list, parse_type_expr(p));
        while (match(p, TK_COMMA)) pv_push(&n->list, parse_type_expr(p));
        expect(p, TK_GT, "'>'");
    } else {
        n->tek = TY_NAMED;
        n->str = name;
    }
    return n;
}

/* ---------------- expressions ---------------- */

static Node *parse_arg_list(Parser *p, PtrVec *out) {
    while (!check(p, TK_RPAREN) && !check(p, TK_EOF)) {
        pv_push(out, parse_expr(p));
        if (!match(p, TK_COMMA)) break;
    }
    return NULL;
}

static Node *parse_primary(Parser *p) {
    Token *t = cur(p);
    int line = t->line, col = t->col;

    if (t->kind == TK_INT) { advance_p(p); Node *n = node_new(ND_INT_LIT, p->file, line, col); n->ival = t->ival; return n; }
    if (t->kind == TK_FLOAT) { advance_p(p); Node *n = node_new(ND_FLOAT_LIT, p->file, line, col); n->fval = t->fval; return n; }
    if (t->kind == TK_STRING) { advance_p(p); Node *n = node_new(ND_STRING_LIT, p->file, line, col); n->str = xstrdup(t->text); return n; }
    if (t->kind == TK_CHAR) { advance_p(p); Node *n = node_new(ND_CHAR_LIT, p->file, line, col); n->str = xstrdup(t->text); return n; }
    if (t->kind == TK_TRUE) { advance_p(p); Node *n = node_new(ND_BOOL_LIT, p->file, line, col); n->bval = true; return n; }
    if (t->kind == TK_FALSE) { advance_p(p); Node *n = node_new(ND_BOOL_LIT, p->file, line, col); n->bval = false; return n; }
    if (t->kind == TK_NULL) { advance_p(p); return node_new(ND_NULL_LIT, p->file, line, col); }
    if (t->kind == TK_IDENT) { advance_p(p); Node *n = node_new(ND_IDENT, p->file, line, col); n->str = xstrdup(t->text); return n; }

    if (t->kind == TK_LPAREN) {
        advance_p(p);
        Node *e = parse_expr(p);
        expect(p, TK_RPAREN, "')'");
        return e;
    }

    if (t->kind == TK_LBRACKET) {
        advance_p(p);
        Node *n = node_new(ND_ARRAY_LIT, p->file, line, col);
        while (!check(p, TK_RBRACKET) && !check(p, TK_EOF)) {
            pv_push(&n->list, parse_expr(p));
            if (!match(p, TK_COMMA)) break;
        }
        expect(p, TK_RBRACKET, "']'");
        return n;
    }

    if (t->kind == TK_AT) {
        advance_p(p);
        if (!check(p, TK_IDENT)) {
            diag_error(p->file, line, col, "expected 'import' or 'c' after '@'");
            return node_new(ND_NULL_LIT, p->file, line, col);
        }
        char *name = advance_p(p)->text;
        bool is_import = strcmp(name, "import") == 0;
        bool is_c = strcmp(name, "c") == 0;
        if (!is_import && !is_c) {
            diag_error(p->file, line, col, "unknown compiler directive '@%s' (expected @import or @c)", name);
        }
        expect(p, TK_LPAREN, "'('");
        char *path = xstrdup("");
        if (check(p, TK_STRING)) { path = xstrdup(cur(p)->text); advance_p(p); }
        else diag_error(p->file, cur(p)->line, cur(p)->col, "expected a string literal argument");
        expect(p, TK_RPAREN, "')'");
        Node *n = node_new(is_c ? ND_CIMPORT : ND_IMPORT, p->file, line, col);
        n->str = path;
        return n;
    }

    diag_error(p->file, line, col, "unexpected token %s in expression", token_kind_name(t->kind));
    if (t->kind != TK_EOF) advance_p(p);
    return node_new(ND_NULL_LIT, p->file, line, col);
}

static Node *parse_postfix(Parser *p) {
    Node *e = parse_primary(p);
    for (;;) {
        int line = cur(p)->line, col = cur(p)->col;
        if (nl_before(p) && (check(p, TK_LPAREN) || check(p, TK_LBRACKET))) break;
        if (check(p, TK_NOT) && !nl_before(p)) {
            /* x! : unwrap a nullable value, aborting at run time if it is null */
            int ul = cur(p)->line, uc = cur(p)->col;
            advance_p(p);
            Node *u = node_new(ND_UNARY, p->file, ul, uc);
            u->str = xstrdup("unwrap");
            u->a = e;
            e = u;
            continue;
        }
        if (match(p, TK_LPAREN)) {
            Node *n = node_new(ND_CALL, p->file, line, col);
            n->a = e;
            parse_arg_list(p, &n->list);
            expect(p, TK_RPAREN, "')'");
            e = n;
        } else if (match(p, TK_LBRACKET)) {
            Node *n = node_new(ND_INDEX, p->file, line, col);
            n->a = e;
            n->b = parse_expr(p);
            expect(p, TK_RBRACKET, "']'");
            e = n;
        } else if (match(p, TK_DOT)) {
            Node *n = node_new(ND_FIELD_ACCESS, p->file, line, col);
            n->a = e;
            Token *id = expect(p, TK_IDENT, "a member name");
            n->str = xstrdup(id->text ? id->text : "?");
            e = n;
        } else if (match(p, TK_COLONCOLON)) {
            Node *n = node_new(ND_NS_ACCESS, p->file, line, col);
            n->a = e;
            Token *id = expect(p, TK_IDENT, "a member name");
            n->str = xstrdup(id->text ? id->text : "?");
            e = n;
        } else break;
    }
    return e;
}

static Node *parse_unary(Parser *p) {
    Token *t = cur(p);
    if (t->kind == TK_SPAWN) {
        int sl = t->line, sc2 = t->col;
        advance_p(p);
        Node *n = node_new(ND_SPAWN, p->file, sl, sc2);
        n->a = parse_unary(p);
        return n;
    }
    if (t->kind == TK_MINUS || t->kind == TK_NOT || t->kind == TK_AMP || t->kind == TK_STAR) {
        int line = t->line, col = t->col;
        const char *op = t->kind == TK_MINUS ? "-" : t->kind == TK_NOT ? "!" : t->kind == TK_AMP ? "&" : "*";
        advance_p(p);
        Node *n = node_new(ND_UNARY, p->file, line, col);
        n->str = xstrdup(op);
        n->a = parse_unary(p);
        return n;
    }
    return parse_postfix(p);
}

static Node *parse_binop_level(Parser *p, Node *(*next)(Parser *), const TokenKind *kinds, const char **ops, int nkinds) {
    Node *left = next(p);
    for (;;) {
        TokenKind k = cur(p)->kind;
        int idx = -1;
        for (int i = 0; i < nkinds; i++) if (kinds[i] == k) { idx = i; break; }
        if (idx < 0) break;
        if ((k == TK_STAR || k == TK_MINUS) && nl_before(p)) break;
        int line = cur(p)->line, col = cur(p)->col;
        advance_p(p);
        Node *right = next(p);
        Node *n = node_new(ND_BINARY, p->file, line, col);
        n->str = xstrdup(ops[idx]);
        n->a = left; n->b = right;
        left = n;
    }
    return left;
}

static Node *parse_mult(Parser *p) {
    static const TokenKind ks[] = { TK_STAR, TK_SLASH, TK_PERCENT };
    static const char *ops[] = { "*", "/", "%" };
    return parse_binop_level(p, parse_unary, ks, ops, 3);
}
static Node *parse_additive(Parser *p) {
    static const TokenKind ks[] = { TK_PLUS, TK_MINUS };
    static const char *ops[] = { "+", "-" };
    return parse_binop_level(p, parse_mult, ks, ops, 2);
}
static Node *parse_comparison(Parser *p) {
    static const TokenKind ks[] = { TK_LT, TK_GT, TK_LE, TK_GE };
    static const char *ops[] = { "<", ">", "<=", ">=" };
    return parse_binop_level(p, parse_additive, ks, ops, 4);
}
static Node *parse_equality(Parser *p) {
    static const TokenKind ks[] = { TK_EQ, TK_NEQ };
    static const char *ops[] = { "==", "!=" };
    return parse_binop_level(p, parse_comparison, ks, ops, 2);
}
static Node *parse_and(Parser *p) {
    static const TokenKind ks[] = { TK_AND_AND };
    static const char *ops[] = { "&&" };
    return parse_binop_level(p, parse_equality, ks, ops, 1);
}
static Node *parse_or(Parser *p) {
    static const TokenKind ks[] = { TK_OR_OR };
    static const char *ops[] = { "||" };
    return parse_binop_level(p, parse_and, ks, ops, 1);
}
static Node *parse_coalesce(Parser *p) {
    Node *left = parse_or(p);
    while (check(p, TK_QQ)) {
        int line = cur(p)->line, col = cur(p)->col;
        advance_p(p);
        Node *n = node_new(ND_BINARY, p->file, line, col);
        n->str = xstrdup("??");
        n->a = left;
        n->b = parse_or(p);
        left = n;
    }
    return left;
}
static Node *parse_expr(Parser *p) { return parse_coalesce(p); }

/* ---------------- statements ---------------- */

static Node *parse_let(Parser *p, bool is_const, int line, int col) {
    Token *name = expect(p, TK_IDENT, "a variable name");
    Node *n = node_new(ND_LET, p->file, line, col);
    n->str = xstrdup(name->text ? name->text : "?");
    n->bval = is_const;
    if (match(p, TK_COLON)) n->type_ann = parse_type_expr(p);
    expect(p, TK_ASSIGN, "'='");
    n->a = parse_expr(p);
    return n;
}

static bool is_assign_op(TokenKind k) {
    return k == TK_ASSIGN || k == TK_PLUS_ASSIGN || k == TK_MINUS_ASSIGN ||
           k == TK_STAR_ASSIGN || k == TK_SLASH_ASSIGN;
}
static const char *assign_op_text(TokenKind k) {
    switch (k) {
        case TK_ASSIGN: return "=";
        case TK_PLUS_ASSIGN: return "+=";
        case TK_MINUS_ASSIGN: return "-=";
        case TK_STAR_ASSIGN: return "*=";
        case TK_SLASH_ASSIGN: return "/=";
        default: return "=";
    }
}

static Node *parse_if(Parser *p) {
    int line = cur(p)->line, col = cur(p)->col;
    expect(p, TK_IF, "'if'");
    Node *n = node_new(ND_IF, p->file, line, col);
    n->a = parse_expr(p);
    n->b = parse_block(p);
    if (match(p, TK_ELSE)) {
        if (check(p, TK_IF)) n->c = parse_if(p);
        else n->c = parse_block(p);
    }
    return n;
}

static Node *parse_for(Parser *p) {
    int line = cur(p)->line, col = cur(p)->col;
    expect(p, TK_FOR, "'for'");
    if (check(p, TK_IDENT) && peekp(p, 1)->kind == TK_IN) {
        char *var = xstrdup(advance_p(p)->text);
        advance_p(p); /* in */
        Node *n = node_new(ND_FOR_IN, p->file, line, col);
        n->str = var;
        n->a = parse_expr(p);
        n->b = parse_block(p);
        return n;
    }
    Node *n = node_new(ND_FOR_COND, p->file, line, col);
    n->a = parse_expr(p);
    n->b = parse_block(p);
    return n;
}

static Node *parse_stmt(Parser *p) {
    while (match(p, TK_SEMI)) { /* skip stray separators */ }
    Token *t = cur(p);
    int line = t->line, col = t->col;

    if (t->kind == TK_LET) { advance_p(p); return parse_let(p, false, line, col); }
    if (t->kind == TK_CONST) { advance_p(p); return parse_let(p, true, line, col); }
    if (t->kind == TK_IF) return parse_if(p);
    if (t->kind == TK_FOR) return parse_for(p);
    if (t->kind == TK_BREAK || t->kind == TK_CONTINUE) {
        advance_p(p);
        return node_new(t->kind == TK_BREAK ? ND_BREAK : ND_CONTINUE, p->file, line, col);
    }
    if (t->kind == TK_RETURN) {
        advance_p(p);
        Node *n = node_new(ND_RETURN, p->file, line, col);
        if (!check(p, TK_RBRACE) && !check(p, TK_EOF)) n->a = parse_expr(p);
        return n;
    }

    Node *e = parse_expr(p);
    if (is_assign_op(cur(p)->kind)) {
        const char *op = assign_op_text(cur(p)->kind);
        advance_p(p);
        Node *n = node_new(ND_ASSIGN, p->file, line, col);
        n->str = xstrdup(op);
        n->a = e;
        n->b = parse_expr(p);
        return n;
    }
    Node *n = node_new(ND_EXPR_STMT, p->file, line, col);
    n->a = e;
    return n;
}

static Node *parse_block(Parser *p) {
    int line = cur(p)->line, col = cur(p)->col;
    expect(p, TK_LBRACE, "'{'");
    Node *n = node_new(ND_BLOCK, p->file, line, col);
    while (!check(p, TK_RBRACE) && !check(p, TK_EOF)) {
        size_t before = p->pos;
        Node *s = parse_stmt(p);
        if (s) pv_push(&n->list, s);
        if (p->pos == before) advance_p(p); /* guarantee forward progress on error */
    }
    expect(p, TK_RBRACE, "'}'");
    return n;
}

/* ---------------- declarations ---------------- */

static Node *parse_param_list(Parser *p) {
    Node *dummy_holder = node_new(ND_BLOCK, p->file, cur(p)->line, cur(p)->col); /* reuse .list */
    while (!check(p, TK_RPAREN) && !check(p, TK_EOF)) {
        Token *name = expect(p, TK_IDENT, "a parameter name");
        Node *param = node_new(ND_PARAM, p->file, name->line, name->col);
        param->str = xstrdup(name->text ? name->text : "?");
        if (match(p, TK_COLON)) param->type_ann = parse_type_expr(p);
        pv_push(&dummy_holder->list, param);
        if (!match(p, TK_COMMA)) break;
    }
    return dummy_holder;
}

static Node *parse_fn_decl(Parser *p, bool is_method, const char *struct_name) {
    int line = cur(p)->line, col = cur(p)->col;
    expect(p, TK_FN, "'fn'");
    Token *name = expect(p, TK_IDENT, "a function name");
    Node *n = node_new(ND_FN_DECL, p->file, line, col);
    n->str = xstrdup(name->text ? name->text : "?");
    n->bval = is_method;
    if (struct_name) n->str2 = xstrdup(struct_name);

    if (check(p, TK_LT)) {
        /* fn name<T, U>(...): generic function, instantiated per use */
        int gl = cur(p)->line, gc = cur(p)->col;
        advance_p(p);
        while (check(p, TK_IDENT)) {
            Node *tp = node_new(ND_IDENT, p->file, cur(p)->line, cur(p)->col);
            tp->str = xstrdup(advance_p(p)->text);
            pv_push(&n->list2, tp);
            if (!match(p, TK_COMMA)) break;
        }
        expect(p, TK_GT, "'>'");
        if (is_method) diag_error(p->file, gl, gc, "generic methods are not supported yet");
        if (n->list2.len == 0) diag_error(p->file, gl, gc, "expected at least one type parameter");
    }

    expect(p, TK_LPAREN, "'('");
    Node *params = parse_param_list(p);
    for (size_t i = 0; i < params->list.len; i++) pv_push(&n->list, params->list.items[i]);
    expect(p, TK_RPAREN, "')'");

    if (check(p, TK_IDENT) || check(p, TK_STAR) || check(p, TK_QUESTION)) {
        n->type_ann = parse_type_expr(p);
    }
    if (check(p, TK_LBRACE)) n->a = parse_block(p);
    return n;
}

static Node *parse_struct_decl(Parser *p) {
    int line = cur(p)->line, col = cur(p)->col;
    expect(p, TK_STRUCT, "'struct'");
    Token *name = expect(p, TK_IDENT, "a struct name");
    Node *n = node_new(ND_STRUCT_DECL, p->file, line, col);
    n->str = xstrdup(name->text ? name->text : "?");

    if (check(p, TK_LT)) {
        /* struct Name<T, U> { ... }: type parameters live in a holder node (n->a) */
        advance_p(p);
        Node *holder = node_new(ND_BLOCK, p->file, line, col);
        while (check(p, TK_IDENT)) {
            Node *tp = node_new(ND_IDENT, p->file, cur(p)->line, cur(p)->col);
            tp->str = xstrdup(advance_p(p)->text);
            pv_push(&holder->list, tp);
            if (!match(p, TK_COMMA)) break;
        }
        expect(p, TK_GT, "'>'");
        n->a = holder;
    }

    if (match(p, TK_COLON)) {
        for (;;) {
            Token *iface = expect(p, TK_IDENT, "an interface/trait name");
            Node *in = node_new(ND_IDENT, p->file, iface->line, iface->col);
            in->str = xstrdup(iface->text ? iface->text : "?");
            pv_push(&n->list2, in);
            if (!match(p, TK_COMMA)) break;
        }
    }

    expect(p, TK_LBRACE, "'{'");
    while (!check(p, TK_RBRACE) && !check(p, TK_EOF)) {
        size_t before = p->pos;
        if (check(p, TK_FN)) {
            pv_push(&n->list, parse_fn_decl(p, true, n->str));
        } else if (check(p, TK_IDENT)) {
            Token *fname = advance_p(p);
            Node *f = node_new(ND_FIELD_DECL, p->file, fname->line, fname->col);
            f->str = xstrdup(fname->text ? fname->text : "?");
            expect(p, TK_COLON, "':'");
            f->type_ann = parse_type_expr(p);
            pv_push(&n->list, f);
        } else {
            diag_error(p->file, cur(p)->line, cur(p)->col,
                       "expected a field or method declaration inside struct '%s' but found %s",
                       n->str, token_kind_name(cur(p)->kind));
        }
        if (p->pos == before) advance_p(p);
    }
    expect(p, TK_RBRACE, "'}'");
    return n;
}

static Node *parse_interface_or_trait(Parser *p, bool is_trait) {
    int line = cur(p)->line, col = cur(p)->col;
    advance_p(p); /* interface | trait */
    Token *name = expect(p, TK_IDENT, "a name");
    Node *n = node_new(is_trait ? ND_TRAIT_DECL : ND_INTERFACE_DECL, p->file, line, col);
    n->str = xstrdup(name->text ? name->text : "?");
    expect(p, TK_LBRACE, "'{'");
    while (!check(p, TK_RBRACE) && !check(p, TK_EOF)) {
        size_t before = p->pos;
        if (check(p, TK_FN)) {
            pv_push(&n->list, parse_fn_decl(p, true, n->str));
        } else {
            diag_error(p->file, cur(p)->line, cur(p)->col,
                       "expected a method signature but found %s", token_kind_name(cur(p)->kind));
        }
        if (p->pos == before) advance_p(p);
    }
    expect(p, TK_RBRACE, "'}'");
    return n;
}

static Node *parse_enum_decl(Parser *p) {
    int line = cur(p)->line, col = cur(p)->col;
    expect(p, TK_ENUM, "'enum'");
    Token *name = expect(p, TK_IDENT, "an enum name");
    Node *n = node_new(ND_ENUM_DECL, p->file, line, col);
    n->str = xstrdup(name->text ? name->text : "?");
    expect(p, TK_LBRACE, "'{'");
    while (!check(p, TK_RBRACE) && !check(p, TK_EOF)) {
        Token *v = expect(p, TK_IDENT, "an enum variant name");
        Node *vn = node_new(ND_IDENT, p->file, v->line, v->col);
        vn->str = xstrdup(v->text ? v->text : "?");
        pv_push(&n->list, vn);
        if (!match(p, TK_COMMA)) break;
    }
    expect(p, TK_RBRACE, "'}'");
    return n;
}

static Node *parse_use_decl(Parser *p) {
    int line = cur(p)->line, col = cur(p)->col;
    expect(p, TK_USE, "'use'");
    Token *name = expect(p, TK_IDENT, "a module name");
    Node *n = node_new(ND_USE_DECL, p->file, line, col);
    n->str = xstrdup(name->text ? name->text : "?");
    expect(p, TK_AS, "'as'");
    Token *alias = expect(p, TK_IDENT, "an alias name");
    n->str2 = xstrdup(alias->text ? alias->text : "?");
    return n;
}

static Node *parse_item(Parser *p) {
    Token *t = cur(p);
    switch (t->kind) {
        case TK_LET: { advance_p(p); return parse_let(p, false, t->line, t->col); }
        case TK_CONST: { advance_p(p); return parse_let(p, true, t->line, t->col); }
        case TK_FN: return parse_fn_decl(p, false, NULL);
        case TK_STRUCT: return parse_struct_decl(p);
        case TK_INTERFACE: return parse_interface_or_trait(p, false);
        case TK_TRAIT: return parse_interface_or_trait(p, true);
        case TK_ENUM: return parse_enum_decl(p);
        case TK_USE: return parse_use_decl(p);
        case TK_SEMI: advance_p(p); return NULL;
        default:
            diag_error(p->file, t->line, t->col,
                       "expected a top-level declaration (let/const/fn/struct/interface/trait/enum/use) but found %s",
                       token_kind_name(t->kind));
            advance_p(p);
            return NULL;
    }
}

Node *parse(TokenList *toks, const char *filename) {
    Parser p;
    p.toks = toks->items;
    p.len = toks->len;
    p.pos = 0;
    p.file = filename;

    Node *prog = node_new(ND_PROGRAM, filename, 1, 1);
    while (!check(&p, TK_EOF)) {
        size_t before = p.pos;
        Node *item = parse_item(&p);
        if (item) pv_push(&prog->list, item);
        if (p.pos == before) advance_p(&p);
    }
    return prog;
}
