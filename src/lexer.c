#include "lexer.h"
#include "util.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

typedef struct {
    const char *file;
    const char *src;
    size_t pos;
    size_t n;
    int line;
    int col;
    PtrVec toks; /* Token* */
} Lexer;

static char peekc(Lexer *lx, int off) {
    size_t p = lx->pos + (size_t)off;
    if (p >= lx->n) return '\0';
    return lx->src[p];
}
#define CUR(lx) peekc(lx, 0)

static char advance(Lexer *lx) {
    char c = lx->src[lx->pos++];
    if (c == '\n') { lx->line++; lx->col = 1; }
    else lx->col++;
    return c;
}

static bool is_ident_start(char c) { return isalpha((unsigned char)c) || c == '_'; }
static bool is_ident_cont(char c) { return isalnum((unsigned char)c) || c == '_'; }

static Token *new_tok(Lexer *lx, TokenKind kind, int line, int col) {
    Token *t = xmalloc(sizeof(Token));
    t->kind = kind;
    t->file = lx->file;
    t->line = line;
    t->col = col;
    t->text = NULL;
    t->ival = 0;
    t->fval = 0;
    return t;
}

typedef struct { const char *word; TokenKind kind; } KwEntry;
static const KwEntry KEYWORDS[] = {
    {"let", TK_LET}, {"const", TK_CONST}, {"fn", TK_FN}, {"if", TK_IF},
    {"else", TK_ELSE}, {"for", TK_FOR}, {"in", TK_IN}, {"return", TK_RETURN},
    {"break", TK_BREAK}, {"continue", TK_CONTINUE}, {"spawn", TK_SPAWN},
    {"struct", TK_STRUCT}, {"interface", TK_INTERFACE}, {"trait", TK_TRAIT},
    {"use", TK_USE}, {"as", TK_AS}, {"null", TK_NULL},
    {"true", TK_TRUE}, {"false", TK_FALSE}, {"enum", TK_ENUM},
    {NULL, TK_EOF}
};

static TokenKind lookup_keyword(const char *s) {
    for (int i = 0; KEYWORDS[i].word; i++)
        if (strcmp(KEYWORDS[i].word, s) == 0) return KEYWORDS[i].kind;
    return TK_IDENT;
}

static void lex_string(Lexer *lx, int line, int col) {
    advance(lx); /* opening quote */
    StrBuf sb; sb_init(&sb);
    bool closed = false;
    while (CUR(lx) != '\0') {
        char c = CUR(lx);
        if (c == '"') { advance(lx); closed = true; break; }
        if (c == '\n') break; /* unterminated */
        if (c == '\\') {
            advance(lx);
            char e = CUR(lx);
            switch (e) {
                case 'n': sb_append_char(&sb, '\n'); advance(lx); break;
                case 't': sb_append_char(&sb, '\t'); advance(lx); break;
                case 'r': sb_append_char(&sb, '\r'); advance(lx); break;
                case '0': sb_append_char(&sb, '\0'); advance(lx); break;
                case '\\': sb_append_char(&sb, '\\'); advance(lx); break;
                case '"': sb_append_char(&sb, '"'); advance(lx); break;
                case '\'': sb_append_char(&sb, '\''); advance(lx); break;
                default:
                    sb_append_char(&sb, '\\');
                    if (e != '\0') { sb_append_char(&sb, e); advance(lx); }
                    break;
            }
        } else {
            sb_append_char(&sb, c);
            advance(lx);
        }
    }
    if (!closed) {
        diag_error(lx->file, line, col, "unterminated string literal");
    }
    Token *t = new_tok(lx, TK_STRING, line, col);
    t->text = sb_take(&sb);
    pv_push(&lx->toks, t);
}

static void lex_char(Lexer *lx, int line, int col) {
    advance(lx); /* opening ' */
    StrBuf sb; sb_init(&sb);
    if (CUR(lx) == '\\') {
        advance(lx);
        char e = CUR(lx);
        switch (e) {
            case 'n': sb_append_char(&sb, '\n'); advance(lx); break;
            case 't': sb_append_char(&sb, '\t'); advance(lx); break;
            case 'r': sb_append_char(&sb, '\r'); advance(lx); break;
            case '0': sb_append_char(&sb, '\0'); advance(lx); break;
            case '\\': sb_append_char(&sb, '\\'); advance(lx); break;
            case '\'': sb_append_char(&sb, '\''); advance(lx); break;
            default: if (e != '\0') { sb_append_char(&sb, e); advance(lx); } break;
        }
    } else if (CUR(lx) != '\0' && CUR(lx) != '\'') {
        sb_append_char(&sb, CUR(lx));
        advance(lx);
    }
    if (CUR(lx) == '\'') advance(lx);
    else diag_error(lx->file, line, col, "unterminated char literal");
    Token *t = new_tok(lx, TK_CHAR, line, col);
    t->text = sb_take(&sb);
    pv_push(&lx->toks, t);
}

static void lex_number(Lexer *lx, int line, int col) {
    size_t start = lx->pos;
    bool is_float = false;

    if (CUR(lx) == '0' && (peekc(lx, 1) == 'x' || peekc(lx, 1) == 'X')) {
        advance(lx); advance(lx);
        while (isxdigit((unsigned char)CUR(lx)) || CUR(lx) == '_') advance(lx);
        char *buf = xstrndup(lx->src + start, lx->pos - start);
        Token *t = new_tok(lx, TK_INT, line, col);
        t->ival = strtoll(buf, NULL, 16);
        free(buf);
        pv_push(&lx->toks, t);
        return;
    }

    while (isdigit((unsigned char)CUR(lx)) || CUR(lx) == '_') advance(lx);
    if (CUR(lx) == '.' && isdigit((unsigned char)peekc(lx, 1))) {
        is_float = true;
        advance(lx); /* . */
        while (isdigit((unsigned char)CUR(lx)) || CUR(lx) == '_') advance(lx);
    }
    if (CUR(lx) == 'e' || CUR(lx) == 'E') {
        size_t save = lx->pos;
        int save_line = lx->line, save_col = lx->col;
        advance(lx);
        if (CUR(lx) == '+' || CUR(lx) == '-') advance(lx);
        if (isdigit((unsigned char)CUR(lx))) {
            is_float = true;
            while (isdigit((unsigned char)CUR(lx))) advance(lx);
        } else {
            lx->pos = save; lx->line = save_line; lx->col = save_col;
        }
    }

    size_t len = lx->pos - start;
    char *raw = xstrndup(lx->src + start, len);
    /* strip underscores used as digit separators */
    StrBuf clean; sb_init(&clean);
    for (size_t i = 0; i < len; i++) if (raw[i] != '_') sb_append_char(&clean, raw[i]);
    free(raw);
    char *num = sb_take(&clean);

    Token *t;
    if (is_float) {
        t = new_tok(lx, TK_FLOAT, line, col);
        t->fval = strtod(num, NULL);
    } else {
        t = new_tok(lx, TK_INT, line, col);
        t->ival = strtoll(num, NULL, 10);
    }
    free(num);
    pv_push(&lx->toks, t);
}

static void skip_ws_and_comments(Lexer *lx) {
    for (;;) {
        char c = CUR(lx);
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') { advance(lx); continue; }
        if (c == '/' && peekc(lx, 1) == '/') {
            while (CUR(lx) != '\0' && CUR(lx) != '\n') advance(lx);
            continue;
        }
        if (c == '/' && peekc(lx, 1) == '*') {
            int line = lx->line, col = lx->col;
            advance(lx); advance(lx);
            bool closed = false;
            while (CUR(lx) != '\0') {
                if (CUR(lx) == '*' && peekc(lx, 1) == '/') { advance(lx); advance(lx); closed = true; break; }
                advance(lx);
            }
            if (!closed) diag_error(lx->file, line, col, "unterminated block comment");
            continue;
        }
        break;
    }
}

#define PUSH1(kind) do { pv_push(&lx.toks, new_tok(&lx, (kind), line, col)); advance(&lx); } while (0)
#define PUSH2(kind) do { pv_push(&lx.toks, new_tok(&lx, (kind), line, col)); advance(&lx); advance(&lx); } while (0)

TokenList lex(const char *filename, const char *src) {
    Lexer lx;
    lx.file = filename;
    lx.src = src;
    lx.pos = 0;
    lx.n = strlen(src);
    lx.line = 1;
    lx.col = 1;
    pv_init(&lx.toks);

    for (;;) {
        skip_ws_and_comments(&lx);
        int line = lx.line, col = lx.col;
        char c = CUR(&lx);
        if (c == '\0') { pv_push(&lx.toks, new_tok(&lx, TK_EOF, line, col)); break; }

        if (is_ident_start(c)) {
            size_t start = lx.pos;
            while (is_ident_cont(CUR(&lx))) advance(&lx);
            char *word = xstrndup(lx.src + start, lx.pos - start);
            TokenKind kw = lookup_keyword(word);
            Token *t = new_tok(&lx, kw, line, col);
            if (kw == TK_IDENT) t->text = word; else free(word);
            pv_push(&lx.toks, t);
            continue;
        }
        if (isdigit((unsigned char)c)) { lex_number(&lx, line, col); continue; }
        if (c == '"') { lex_string(&lx, line, col); continue; }
        if (c == '\'') { lex_char(&lx, line, col); continue; }

        switch (c) {
            case '+': if (peekc(&lx,1)=='=') PUSH2(TK_PLUS_ASSIGN); else PUSH1(TK_PLUS); continue;
            case '-': if (peekc(&lx,1)=='=') PUSH2(TK_MINUS_ASSIGN); else PUSH1(TK_MINUS); continue;
            case '*': if (peekc(&lx,1)=='=') PUSH2(TK_STAR_ASSIGN); else PUSH1(TK_STAR); continue;
            case '/': if (peekc(&lx,1)=='=') PUSH2(TK_SLASH_ASSIGN); else PUSH1(TK_SLASH); continue;
            case '%': PUSH1(TK_PERCENT); continue;
            case '=': if (peekc(&lx,1)=='=') PUSH2(TK_EQ); else PUSH1(TK_ASSIGN); continue;
            case '!': if (peekc(&lx,1)=='=') PUSH2(TK_NEQ); else PUSH1(TK_NOT); continue;
            case '<': if (peekc(&lx,1)=='=') PUSH2(TK_LE); else PUSH1(TK_LT); continue;
            case '>': if (peekc(&lx,1)=='=') PUSH2(TK_GE); else PUSH1(TK_GT); continue;
            case '&': if (peekc(&lx,1)=='&') PUSH2(TK_AND_AND); else PUSH1(TK_AMP); continue;
            case '|': if (peekc(&lx,1)=='|') PUSH2(TK_OR_OR); else { diag_error(lx.file,line,col,"unexpected character '|'"); advance(&lx); } continue;
            case '?': if (peekc(&lx,1)=='?') PUSH2(TK_QQ); else PUSH1(TK_QUESTION); continue;
            case '(': PUSH1(TK_LPAREN); continue;
            case ')': PUSH1(TK_RPAREN); continue;
            case '{': PUSH1(TK_LBRACE); continue;
            case '}': PUSH1(TK_RBRACE); continue;
            case '[': PUSH1(TK_LBRACKET); continue;
            case ']': PUSH1(TK_RBRACKET); continue;
            case ',': PUSH1(TK_COMMA); continue;
            case ':': if (peekc(&lx,1)==':') PUSH2(TK_COLONCOLON); else PUSH1(TK_COLON); continue;
            case '.': PUSH1(TK_DOT); continue;
            case '@': PUSH1(TK_AT); continue;
            case ';': PUSH1(TK_SEMI); continue;
            default:
                diag_error(lx.file, line, col, "unexpected character '%c'", c);
                advance(&lx);
                continue;
        }
    }

    TokenList out;
    out.len = lx.toks.len;
    out.items = xmalloc(sizeof(Token) * out.len);
    for (size_t i = 0; i < out.len; i++) {
        Token *t = (Token *)lx.toks.items[i];
        out.items[i] = *t;
        free(t);
    }
    pv_free(&lx.toks);
    return out;
}

void token_list_free(TokenList *tl) {
    for (size_t i = 0; i < tl->len; i++) free(tl->items[i].text);
    free(tl->items);
    tl->items = NULL;
    tl->len = 0;
}

const char *token_kind_name(TokenKind k) {
    switch (k) {
        case TK_EOF: return "EOF";
        case TK_IDENT: return "identifier";
        case TK_INT: return "integer literal";
        case TK_FLOAT: return "float literal";
        case TK_STRING: return "string literal";
        case TK_CHAR: return "char literal";
        case TK_LET: return "'let'"; case TK_CONST: return "'const'";
        case TK_FN: return "'fn'"; case TK_IF: return "'if'"; case TK_ELSE: return "'else'";
        case TK_FOR: return "'for'"; case TK_IN: return "'in'"; case TK_RETURN: return "'return'";
        case TK_BREAK: return "'break'"; case TK_CONTINUE: return "'continue'";
        case TK_STRUCT: return "'struct'"; case TK_INTERFACE: return "'interface'";
        case TK_TRAIT: return "'trait'"; case TK_USE: return "'use'"; case TK_AS: return "'as'";
        case TK_NULL: return "'null'"; case TK_TRUE: return "'true'"; case TK_FALSE: return "'false'";
        case TK_ENUM: return "'enum'";
        case TK_PLUS: return "'+'"; case TK_MINUS: return "'-'"; case TK_STAR: return "'*'";
        case TK_SLASH: return "'/'"; case TK_PERCENT: return "'%'";
        case TK_ASSIGN: return "'='"; case TK_EQ: return "'=='"; case TK_NEQ: return "'!='";
        case TK_LT: return "'<'"; case TK_GT: return "'>'"; case TK_LE: return "'<='"; case TK_GE: return "'>='";
        case TK_PLUS_ASSIGN: return "'+='"; case TK_MINUS_ASSIGN: return "'-='";
        case TK_STAR_ASSIGN: return "'*='"; case TK_SLASH_ASSIGN: return "'/='";
        case TK_AND_AND: return "'&&'"; case TK_OR_OR: return "'||'"; case TK_NOT: return "'!'";
        case TK_SPAWN: return "'spawn'"; case TK_QUESTION: return "'?'"; case TK_QQ: return "'?" "?'";
        case TK_AMP: return "'&'";
        case TK_LPAREN: return "'('"; case TK_RPAREN: return "')'";
        case TK_LBRACE: return "'{'"; case TK_RBRACE: return "'}'";
        case TK_LBRACKET: return "'['"; case TK_RBRACKET: return "']'";
        case TK_COMMA: return "','"; case TK_COLON: return "':'"; case TK_COLONCOLON: return "'::'";
        case TK_DOT: return "'.'"; case TK_AT: return "'@'"; case TK_SEMI: return "';'";
        case TK_ERROR: return "<error>";
    }
    return "?";
}
