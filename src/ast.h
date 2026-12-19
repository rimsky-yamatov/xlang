/* ast.h - AST node representation.
 *
 * A single Node struct is reused for every node kind, with generically
 * named payload fields whose meaning depends on `kind`. This trades a
 * little type safety for a much smaller/simpler implementation, which is
 * the right tradeoff for a compiler this size. Field usage per NodeKind
 * is documented next to each enum value below.
 */
#ifndef X_AST_H
#define X_AST_H

#include "util.h"
#include <stdbool.h>

typedef enum {
    ND_PROGRAM,        /* list = top-level items                                   */
    ND_FN_DECL,        /* str=name list=params(ND_PARAM) type_ann=ret a=body(block; NULL for a bare signature)
                           bval=is_method str2=enclosing struct name (methods only) */
    ND_STRUCT_DECL,    /* str=name list=members(ND_FIELD_DECL/ND_FN_DECL) list2=conformances(ND_IDENT) */
    ND_INTERFACE_DECL, /* str=name list=method signatures (ND_FN_DECL, a=NULL)      */
    ND_TRAIT_DECL,     /* str=name list=method signatures (ND_FN_DECL, a=NULL)      */
    ND_ENUM_DECL,      /* str=name list=variants (ND_IDENT-like, .str=variant name) */
    ND_USE_DECL,       /* str=original name str2=alias                             */
    ND_LET,            /* str=name type_ann=opt a=init bval=is_const                */
    ND_FIELD_DECL,     /* str=name type_ann=required                               */
    ND_PARAM,          /* str=name type_ann=opt                                    */
    ND_BLOCK,          /* list=statements                                          */
    ND_ASSIGN,         /* str=op("=","+=","-=","*=","/=") a=lvalue b=rvalue        */
    ND_EXPR_STMT,      /* a=expr                                                   */
    ND_IF,             /* a=cond b=then-block c=else-block-or-if (nullable)        */
    ND_FOR_COND,       /* a=cond b=body                                            */
    ND_FOR_IN,         /* str=loopvar a=iterable b=body                            */
    ND_RETURN,         /* a=expr (nullable)                                        */
    ND_SPAWN,          /* a=call expression: run it on a new thread (yields an int id) */
    ND_BREAK,          /* (no payload)                                             */
    ND_CONTINUE,       /* (no payload)                                             */

    ND_INT_LIT,        /* ival                                                     */
    ND_FLOAT_LIT,      /* fval                                                     */
    ND_STRING_LIT,     /* str=value                                                */
    ND_CHAR_LIT,       /* str=utf8 bytes of the single char                        */
    ND_BOOL_LIT,       /* bval                                                     */
    ND_NULL_LIT,
    ND_IDENT,          /* str=name                                                 */
    ND_ARRAY_LIT,      /* list=elements                                            */
    ND_BINARY,         /* str=op a=left b=right                                    */
    ND_UNARY,          /* str=op("-","!","&","*") a=operand                        */
    ND_CALL,           /* a=callee list=args                                       */
    ND_INDEX,          /* a=base b=index                                           */
    ND_FIELD_ACCESS,   /* a=base str=name  (the `.` operator)                      */
    ND_NS_ACCESS,      /* a=base str=name  (the `::` operator)                     */
    ND_IMPORT,         /* str=path (contents of @import("..."))                    */
    ND_CIMPORT,        /* str=header (contents of @c("..."))                       */

    ND_TYPE            /* type expression, see TypeExprKind                        */
} NodeKind;

typedef enum { TY_NAMED, TY_POINTER, TY_GENERIC, TY_INFER, TY_RESOLVED /* sema_type already known (generic instantiation) */, TY_NULLABLE /* ?T: a=inner */ } TypeExprKind;

typedef struct Node Node;

struct Node {
    NodeKind kind;
    const char *file;
    int line, col;

    char *str;
    char *str2;
    const char *mod;    /* module path of a top-level declaration ("" / NULL = the entry module) */
    char *plain;        /* declared name before module qualification (non-entry modules) */
    long long ival;
    double fval;
    bool bval;

    Node *a, *b, *c;
    PtrVec list;   /* of Node* */
    PtrVec list2;  /* of Node* */

    Node *type_ann; /* ND_TYPE or NULL */

    void *sema_type; /* Type*, filled in by sema.c */
    void *sema_ref;  /* Symbol*, filled in by sema.c */

    TypeExprKind tek;
};

Node *node_clone(const Node *n); /* deep copy (sema fields reset) */
Node *node_new(NodeKind kind, const char *file, int line, int col);

#endif /* X_AST_H */
