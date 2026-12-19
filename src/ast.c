#include "ast.h"

Node *node_new(NodeKind kind, const char *file, int line, int col) {
    Node *n = xmalloc(sizeof(Node));
    n->kind = kind;
    n->file = file;
    n->line = line;
    n->col = col;
    n->str = NULL;
    n->str2 = NULL;
    n->mod = NULL;
    n->plain = NULL;
    n->ival = 0;
    n->fval = 0;
    n->bval = false;
    n->a = n->b = n->c = NULL;
    pv_init(&n->list);
    pv_init(&n->list2);
    n->type_ann = NULL;
    n->sema_type = NULL;
    n->sema_ref = NULL;
    n->tek = TY_INFER;
    return n;
}

Node *node_clone(const Node *n) {
    if (!n) return NULL;
    Node *c = node_new(n->kind, n->file, n->line, n->col);
    c->str = n->str ? xstrdup(n->str) : NULL;
    c->str2 = n->str2 ? xstrdup(n->str2) : NULL;
    c->mod = n->mod;
    c->plain = n->plain ? xstrdup(n->plain) : NULL;
    c->ival = n->ival; c->fval = n->fval; c->bval = n->bval;
    c->tek = n->tek;
    c->a = node_clone(n->a); c->b = node_clone(n->b); c->c = node_clone(n->c);
    c->type_ann = node_clone(n->type_ann);
    for (size_t i = 0; i < n->list.len; i++) pv_push(&c->list, node_clone(n->list.items[i]));
    for (size_t i = 0; i < n->list2.len; i++) pv_push(&c->list2, node_clone(n->list2.items[i]));
    if (n->tek == TY_RESOLVED) c->sema_type = n->sema_type;
    return c;
}
