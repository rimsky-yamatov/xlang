#include "ast.h"

Node *node_new(NodeKind kind, const char *file, int line, int col) {
    Node *n = xmalloc(sizeof(Node));
    n->kind = kind;
    n->file = file;
    n->line = line;
    n->col = col;
    n->str = NULL;
    n->str2 = NULL;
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
