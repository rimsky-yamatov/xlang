/* token.h - token kinds produced by the lexer. */
#ifndef X_TOKEN_H
#define X_TOKEN_H

typedef enum {
    TK_EOF = 0,

    TK_IDENT,
    TK_INT,     /* integer literal, e.g. 10 */
    TK_FLOAT,   /* float literal, e.g. 1.5  */
    TK_STRING,  /* "..." literal (already unescaped) */
    TK_CHAR,    /* '.' literal (already unescaped, single codepoint) */

    /* keywords */
    TK_LET, TK_CONST, TK_FN, TK_IF, TK_ELSE, TK_FOR, TK_IN, TK_RETURN,
    TK_STRUCT, TK_INTERFACE, TK_TRAIT, TK_USE, TK_AS, TK_NULL,
    TK_TRUE, TK_FALSE, TK_ENUM, TK_BREAK, TK_CONTINUE,

    /* punctuation / operators */
    TK_PLUS, TK_MINUS, TK_STAR, TK_SLASH, TK_PERCENT,
    TK_ASSIGN, TK_EQ, TK_NEQ, TK_LT, TK_GT, TK_LE, TK_GE,
    TK_PLUS_ASSIGN, TK_MINUS_ASSIGN, TK_STAR_ASSIGN, TK_SLASH_ASSIGN,
    TK_AND_AND, TK_OR_OR, TK_NOT,
    TK_AMP,
    TK_LPAREN, TK_RPAREN, TK_LBRACE, TK_RBRACE, TK_LBRACKET, TK_RBRACKET,
    TK_COMMA, TK_COLON, TK_COLONCOLON, TK_DOT,
    TK_AT, TK_SEMI,
    TK_QUESTION, TK_QQ, TK_SPAWN, /* ?  and ??  (nullable types, null coalescing) */

    TK_ERROR /* lexer-level error token; message is in Token.text */
} TokenKind;

typedef struct {
    TokenKind kind;
    const char *file;
    int line;
    int col;

    /* payload */
    char *text;      /* IDENT / STRING (decoded) / CHAR (decoded, 1+ bytes utf8) / ERROR message */
    long long ival;  /* INT */
    double fval;      /* FLOAT */
} Token;

const char *token_kind_name(TokenKind k);

#endif /* X_TOKEN_H */
