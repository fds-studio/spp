/*
(C) 2026 github.com/fds-studio @ FDS
This program is licensed under AGPLv3 terms
SPDX-License-Identifier: AGPL-3.0-only
*/

#include "sppc.h"

void charBufferInit(CharBuffer *buffer) {
    buffer->capacity = 64;
    buffer->length = 0;
    buffer->data = malloc(buffer->capacity);
    buffer->data[0] = '\0';
}

void charBufferPush(CharBuffer *buffer, char ch) {
    if (buffer->length + 2 >= buffer->capacity) {
        buffer->capacity *= 2;
        buffer->data = realloc(buffer->data, buffer->capacity);
    }
    buffer->data[buffer->length++] = ch;
    buffer->data[buffer->length] = '\0';
}

static void pushToken(TokenList *list, TokenType type, char *ownedText, int line, int column) {
    if (list->count >= list->capacity) {
        list->capacity = list->capacity == 0 ? 32 : list->capacity * 2;
        list->tokens = realloc(list->tokens, list->capacity * sizeof(Token));
    }
    list->tokens[list->count].type = type;
    list->tokens[list->count].text = ownedText;
    list->tokens[list->count].line = line;
    list->tokens[list->count].column = column;
    list->count++;
}

typedef struct {
    const char *source;
    int sourceLen;
    int pos;
    int line;
    int column;
    TokenList tokens;
} Lexer;

static char peekChar(Lexer *lexer, int offset) {
    int target = lexer->pos + offset;
    if (target < 0 || target >= lexer->sourceLen) return '\0';
    return lexer->source[target];
}

static char advanceChar(Lexer *lexer) {
    char ch = lexer->source[lexer->pos++];
    if (ch == '\n') {
        lexer->line++;
        lexer->column = 1;
    } else {
        lexer->column++;
    }
    return ch;
}

static void scanString(Lexer *lexer, bool isRaw) {
    int startCol = lexer->column;
    advanceChar(lexer);
    CharBuffer buffer;
    charBufferInit(&buffer);

    while (peekChar(lexer, 0) != '"' && peekChar(lexer, 0) != '\0') {
        if (!isRaw && peekChar(lexer, 0) == '\\') {
            advanceChar(lexer);
            char nextChar = advanceChar(lexer);
            if (nextChar == 'n') charBufferPush(&buffer, '\n');
            else if (nextChar == 't') charBufferPush(&buffer, '\t');
            else if (nextChar == '"') charBufferPush(&buffer, '"');
            else if (nextChar == '\\') charBufferPush(&buffer, '\\');
            else if (nextChar == '<') charBufferPush(&buffer, '<');
            else if (nextChar == '>') charBufferPush(&buffer, '>');
            else charBufferPush(&buffer, nextChar);
        } else {
            charBufferPush(&buffer, advanceChar(lexer));
        }
    }
    if (peekChar(lexer, 0) == '"') {
        advanceChar(lexer);
    }
    pushToken(&lexer->tokens, isRaw ? TokenRawStrLit : TokenStrLit, buffer.data, lexer->line, startCol);
}

static void scanNumber(Lexer *lexer) {
    int startCol = lexer->column;
    CharBuffer buffer;
    charBufferInit(&buffer);
    bool isFloat = false;

    while (isdigit((unsigned char)peekChar(lexer, 0)) ||
          (peekChar(lexer, 0) == '.' && !isFloat && isdigit((unsigned char)peekChar(lexer, 1)))) {
        if (peekChar(lexer, 0) == '.') isFloat = true;
        charBufferPush(&buffer, advanceChar(lexer));
    }
    pushToken(&lexer->tokens, isFloat ? TokenFloatLit : TokenIntLit, buffer.data, lexer->line, startCol);
}

static TokenType keywordLookup(const char *buf) {
    if (strcmp(buf, "and") == 0) return TokenAnd;
    if (strcmp(buf, "array") == 0) return TokenArray;
    if (strcmp(buf, "attempt") == 0) return TokenAttempt;
    if (strcmp(buf, "bool") == 0) return TokenBool;
    if (strcmp(buf, "break") == 0) return TokenBreak;
    if (strcmp(buf, "catch") == 0) return TokenCatch;
    if (strcmp(buf, "continue") == 0) return TokenContinue;
    if (strcmp(buf, "declare") == 0) return TokenDeclare;
    if (strcmp(buf, "else") == 0) return TokenElse;
    if (strcmp(buf, "elseif") == 0) return TokenElseif;
    if (strcmp(buf, "EOF") == 0) return TokenEofKw;
    if (strcmp(buf, "exit") == 0) return TokenExit;
    if (strcmp(buf, "export") == 0) return TokenExport;
    if (strcmp(buf, "false") == 0) return TokenFalse;
    if (strcmp(buf, "float") == 0) return TokenFloat;
    if (strcmp(buf, "for") == 0) return TokenFor;
    if (strcmp(buf, "function") == 0) return TokenFunction;
    if (strcmp(buf, "global") == 0) return TokenGlobal;
    if (strcmp(buf, "if") == 0) return TokenIf;
    if (strcmp(buf, "import") == 0) return TokenImport;
    if (strcmp(buf, "inquire") == 0) return TokenInquire;
    if (strcmp(buf, "int") == 0) return TokenInt;
    if (strcmp(buf, "nil") == 0) return TokenNil;
    if (strcmp(buf, "not") == 0) return TokenNot;
    if (strcmp(buf, "or") == 0) return TokenOr;
    if (strcmp(buf, "overwrite") == 0) return TokenOverwrite;
    if (strcmp(buf, "package") == 0) return TokenPackage;
    if (strcmp(buf, "path") == 0) return TokenPath;
    if (strcmp(buf, "return") == 0) return TokenReturn;
    if (strcmp(buf, "run") == 0) return TokenRun;
    if (strcmp(buf, "sabotage") == 0) return TokenSabotage;
    if (strcmp(buf, "str") == 0 || strcmp(buf, "string") == 0) return TokenStr;
    if (strcmp(buf, "struct") == 0) return TokenStruct;
    if (strcmp(buf, "true") == 0) return TokenTrue;
    if (strcmp(buf, "undef") == 0) return TokenUndef;
    if (strcmp(buf, "using") == 0) return TokenUsing;
    if (strcmp(buf, "var") == 0) return TokenVar;
    if (strcmp(buf, "while") == 0) return TokenWhile;
    return TokenIdent;
}

static void scanIdent(Lexer *lexer) {
    int startCol = lexer->column;
    CharBuffer buffer;
    charBufferInit(&buffer);
    while (isalnum((unsigned char)peekChar(lexer, 0)) || peekChar(lexer, 0) == '_') {
        charBufferPush(&buffer, advanceChar(lexer));
    }
    TokenType type = keywordLookup(buffer.data);
    pushToken(&lexer->tokens, type, buffer.data, lexer->line, startCol);
}

TokenList lex(const char *source) {
    Lexer lexer = { source, (int)strlen(source), 0, 1, 1, {NULL, 0, 0} };

    while (lexer.pos < lexer.sourceLen) {
        char ch = peekChar(&lexer, 0);
        if (isspace((unsigned char)ch)) {
            advanceChar(&lexer);
            continue;
        }
        if (ch == '/' && peekChar(&lexer, 1) == '/') {
            while (peekChar(&lexer, 0) != '\n' && peekChar(&lexer, 0) != '\0') advanceChar(&lexer);
            continue;
        }
        if (ch == '/' && peekChar(&lexer, 1) == '*') {
            advanceChar(&lexer); advanceChar(&lexer);
            while (peekChar(&lexer, 0) != '\0' && !(peekChar(&lexer, 0) == '*' && peekChar(&lexer, 1) == '/')) {
                advanceChar(&lexer);
            }
            if (peekChar(&lexer, 0) != '\0') {
                advanceChar(&lexer); advanceChar(&lexer);
            }
            continue;
        }
        if (ch == 'r' && peekChar(&lexer, 1) == '"') {
            advanceChar(&lexer);
            scanString(&lexer, true);
            continue;
        }
        if (ch == '"') {
            scanString(&lexer, false);
            continue;
        }
        if (isdigit((unsigned char)ch)) {
            scanNumber(&lexer);
            continue;
        }
        if (isalpha((unsigned char)ch) || ch == '_') {
            scanIdent(&lexer);
            continue;
        }

        int startCol = lexer.column;
        advanceChar(&lexer);

        switch (ch) {
            case '+':
                if (peekChar(&lexer, 0) == '+') { advanceChar(&lexer); pushToken(&lexer.tokens, TokenInc, strdup("++"), lexer.line, startCol); }
                else if (peekChar(&lexer, 0) == '=') { advanceChar(&lexer); pushToken(&lexer.tokens, TokenPlusAssign, strdup("+="), lexer.line, startCol); }
                else pushToken(&lexer.tokens, TokenPlus, strdup("+"), lexer.line, startCol);
                break;
            case '-':
                if (peekChar(&lexer, 0) == '-') { advanceChar(&lexer); pushToken(&lexer.tokens, TokenDec, strdup("--"), lexer.line, startCol); }
                else if (peekChar(&lexer, 0) == '=') { advanceChar(&lexer); pushToken(&lexer.tokens, TokenMinusAssign, strdup("-="), lexer.line, startCol); }
                else if (peekChar(&lexer, 0) == '>') { advanceChar(&lexer); pushToken(&lexer.tokens, TokenArrow, strdup("->"), lexer.line, startCol); }
                else pushToken(&lexer.tokens, TokenMinus, strdup("-"), lexer.line, startCol);
                break;
            case '*':
                if (peekChar(&lexer, 0) == '=') { advanceChar(&lexer); pushToken(&lexer.tokens, TokenStarAssign, strdup("*="), lexer.line, startCol); }
                else pushToken(&lexer.tokens, TokenStar, strdup("*"), lexer.line, startCol);
                break;
            case '/':
                if (peekChar(&lexer, 0) == '=') { advanceChar(&lexer); pushToken(&lexer.tokens, TokenSlashAssign, strdup("/="), lexer.line, startCol); }
                else pushToken(&lexer.tokens, TokenSlash, strdup("/"), lexer.line, startCol);
                break;
            case '%':
                if (peekChar(&lexer, 0) == '=') { advanceChar(&lexer); pushToken(&lexer.tokens, TokenPercentAssign, strdup("%="), lexer.line, startCol); }
                else pushToken(&lexer.tokens, TokenPercent, strdup("%"), lexer.line, startCol);
                break;
            case '^':
                if (peekChar(&lexer, 0) == '=') { advanceChar(&lexer); pushToken(&lexer.tokens, TokenBitXorAssign, strdup("^="), lexer.line, startCol); }
                else pushToken(&lexer.tokens, TokenBitXor, strdup("^"), lexer.line, startCol);
                break;
            case '~':
                pushToken(&lexer.tokens, TokenBitNot, strdup("~"), lexer.line, startCol);
                break;
            case '=':
                if (peekChar(&lexer, 0) == '=') { advanceChar(&lexer); pushToken(&lexer.tokens, TokenEq, strdup("=="), lexer.line, startCol); }
                else pushToken(&lexer.tokens, TokenAssign, strdup("="), lexer.line, startCol);
                break;
            case '!':
                if (peekChar(&lexer, 0) == '=') { advanceChar(&lexer); pushToken(&lexer.tokens, TokenNeq, strdup("!="), lexer.line, startCol); }
                else pushToken(&lexer.tokens, TokenNot, strdup("!"), lexer.line, startCol);
                break;
            case '<':
                if (peekChar(&lexer, 0) == '<') {
                    advanceChar(&lexer);
                    if (peekChar(&lexer, 0) == '=') { advanceChar(&lexer); pushToken(&lexer.tokens, TokenShlAssign, strdup("<<="), lexer.line, startCol); }
                    else pushToken(&lexer.tokens, TokenShl, strdup("<<"), lexer.line, startCol);
                } else if (peekChar(&lexer, 0) == '=') {
                    advanceChar(&lexer); pushToken(&lexer.tokens, TokenLte, strdup("<="), lexer.line, startCol);
                } else {
                    pushToken(&lexer.tokens, TokenLt, strdup("<"), lexer.line, startCol);
                }
                break;
            case '>':
                if (peekChar(&lexer, 0) == '>') {
                    advanceChar(&lexer);
                    if (peekChar(&lexer, 0) == '=') { advanceChar(&lexer); pushToken(&lexer.tokens, TokenShrAssign, strdup(">>="), lexer.line, startCol); }
                    else pushToken(&lexer.tokens, TokenShr, strdup(">>"), lexer.line, startCol);
                } else if (peekChar(&lexer, 0) == '=') {
                    advanceChar(&lexer); pushToken(&lexer.tokens, TokenGte, strdup(">="), lexer.line, startCol);
                } else {
                    pushToken(&lexer.tokens, TokenGt, strdup(">"), lexer.line, startCol);
                }
                break;
            case '&':
                if (peekChar(&lexer, 0) == '&') { advanceChar(&lexer); pushToken(&lexer.tokens, TokenAnd, strdup("&&"), lexer.line, startCol); }
                else if (peekChar(&lexer, 0) == '=') { advanceChar(&lexer); pushToken(&lexer.tokens, TokenBitAndAssign, strdup("&="), lexer.line, startCol); }
                else pushToken(&lexer.tokens, TokenBitAnd, strdup("&"), lexer.line, startCol);
                break;
            case '|':
                if (peekChar(&lexer, 0) == '|') { advanceChar(&lexer); pushToken(&lexer.tokens, TokenOr, strdup("||"), lexer.line, startCol); }
                else if (peekChar(&lexer, 0) == '=') { advanceChar(&lexer); pushToken(&lexer.tokens, TokenBitOrAssign, strdup("|="), lexer.line, startCol); }
                else pushToken(&lexer.tokens, TokenBitOr, strdup("|"), lexer.line, startCol);
                break;
            case '(': pushToken(&lexer.tokens, TokenLparen, strdup("("), lexer.line, startCol); break;
            case ')': pushToken(&lexer.tokens, TokenRparen, strdup(")"), lexer.line, startCol); break;
            case '{': pushToken(&lexer.tokens, TokenLbrace, strdup("{"), lexer.line, startCol); break;
            case '}': pushToken(&lexer.tokens, TokenRbrace, strdup("}"), lexer.line, startCol); break;
            case '[': pushToken(&lexer.tokens, TokenLbracket, strdup("["), lexer.line, startCol); break;
            case ']': pushToken(&lexer.tokens, TokenRbracket, strdup("]"), lexer.line, startCol); break;
            case ',': pushToken(&lexer.tokens, TokenComma, strdup(","), lexer.line, startCol); break;
            case ';': pushToken(&lexer.tokens, TokenSemi, strdup(";"), lexer.line, startCol); break;
            case ':': pushToken(&lexer.tokens, TokenColon, strdup(":"), lexer.line, startCol); break;
            case '.': pushToken(&lexer.tokens, TokenDot, strdup("."), lexer.line, startCol); break;
            default: break;
        }
    }
    pushToken(&lexer.tokens, TokenEofTok, strdup(""), lexer.line, lexer.column);
    return lexer.tokens;
}