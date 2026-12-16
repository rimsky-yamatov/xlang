/* parser.h - recursive-descent parser: TokenList -> AST (Node* ND_PROGRAM). */
#ifndef X_PARSER_H
#define X_PARSER_H

#include "ast.h"
#include "lexer.h"

/* Parses a single file's tokens into an ND_PROGRAM node containing that
 * file's top-level items. Errors are recorded via diag_error(); parsing
 * continues on a best-effort basis afterward so multiple errors can be
 * reported in one pass. */
Node *parse(TokenList *toks, const char *filename);

#endif /* X_PARSER_H */
