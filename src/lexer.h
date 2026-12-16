/* lexer.h - turns X source text into a flat array of Tokens. */
#ifndef X_LEXER_H
#define X_LEXER_H

#include "token.h"
#include <stddef.h>

typedef struct {
    Token *items;
    size_t len;
} TokenList;

/* Tokenizes `src` (NUL-terminated) attributed to `filename` for diagnostics.
 * Always returns a list ending in a TK_EOF token. Lexer errors are recorded
 * via diag_error() (see util.h) and represented in-stream as TK_ERROR so the
 * parser can keep going and collect more diagnostics in one pass. */
TokenList lex(const char *filename, const char *src);

void token_list_free(TokenList *tl);

#endif /* X_LEXER_H */
