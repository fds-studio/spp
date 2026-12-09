/*
(C) 2026 github.com/fds-studio @ FDS
This program is licensed under AGPLv3 terms
SPDX-License-Identifier: AGPL-3.0-only
*/

#ifndef SPPC_H
#define SPPC_H

#ifdef _WIN32
#ifndef _CRT_SECURE_NO_WARNINGS
#define _CRT_SECURE_NO_WARNINGS
#endif
#ifndef _CRT_NONSTDC_NO_DEPRECATE
#define _CRT_NONSTDC_NO_DEPRECATE
#endif
#else
#define _POSIX_C_SOURCE 200809L
#endif

#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <ctype.h>
#include <stdbool.h>
#include <stdarg.h>
#include <limits.h>
#include <sys/stat.h>
#include <sys/types.h>

#ifdef _WIN32
#include <io.h>
#include <direct.h>
#ifndef PATH_MAX
#define PATH_MAX 4096
#endif
#ifndef S_ISREG
#define S_ISREG(m) (((m) & _S_IFMT) == _S_IFREG)
#endif
#ifndef S_ISDIR
#define S_ISDIR(m) (((m) & _S_IFMT) == _S_IFDIR)
#endif
#endif

#define SPP_MAX_SOURCE_BYTES (64u * 1024u * 1024u)

typedef enum {
    LogLevelDebug,
    LogLevelInfo,
    LogLevelWarn,
    LogLevelError,
    LogLevelFatal
} LogLevel;

void logMessage(LogLevel level, const char *format, ...);
void printSourceSnippet(const char *source, const char *filePath, int line, int column, const char *message);
void printDiagnosticNote(const char *source, const char *filePath, int line, int column, const char *message);

typedef enum {
    TokenIdent,
    TokenIntLit,
    TokenFloatLit,
    TokenStrLit,
    TokenRawStrLit,
    TokenDeclare,
    TokenExport,
    TokenVar,
    TokenInt,
    TokenFloat,
    TokenStr,
    TokenBool,
    TokenArray,
    TokenPath,
    TokenUndef,
    TokenStruct,
    TokenFunction,
    TokenReturn,
    TokenGlobal,
    TokenOverwrite,
    TokenIf,
    TokenElseif,
    TokenElse,
    TokenWhile,
    TokenFor,
    TokenBreak,
    TokenContinue,
    TokenRun,
    TokenInquire,
    TokenAttempt,
    TokenCatch,
    TokenSabotage,
    TokenExit,
    TokenUsing,
    TokenPackage,
    TokenImport,
    TokenNil,
    TokenTrue,
    TokenFalse,
    TokenPlus,
    TokenMinus,
    TokenStar,
    TokenSlash,
    TokenPercent,
    TokenAssign,
    TokenPlusAssign,
    TokenMinusAssign,
    TokenStarAssign,
    TokenSlashAssign,
    TokenPercentAssign,
    TokenBitAnd,
    TokenBitOr,
    TokenBitXor,
    TokenBitNot,
    TokenShl,
    TokenShr,
    TokenBitAndAssign,
    TokenBitOrAssign,
    TokenBitXorAssign,
    TokenShlAssign,
    TokenShrAssign,
    TokenInc,
    TokenDec,
    TokenEq,
    TokenNeq,
    TokenLt,
    TokenGt,
    TokenLte,
    TokenGte,
    TokenAnd,
    TokenOr,
    TokenNot,
    TokenLparen,
    TokenRparen,
    TokenLbrace,
    TokenRbrace,
    TokenLbracket,
    TokenRbracket,
    TokenComma,
    TokenSemi,
    TokenColon,
    TokenDot,
    TokenArrow,
    TokenEofTok,
    TokenEofKw
} TokenType;

typedef struct {
    TokenType type;
    char *text;
    int line;
    int column;
} Token;

typedef struct {
    Token *tokens;
    int count;
    int capacity;
} TokenList;

typedef struct {
    char *data;
    int length;
    int capacity;
} CharBuffer;

void charBufferInit(CharBuffer *buffer);
void charBufferPush(CharBuffer *buffer, char ch);

typedef struct Node Node;
typedef struct Stmt Stmt;

typedef enum {
    NodeLiteral,
    NodeVariable,
    NodeUnary,
    NodeBinary,
    NodePostfix,
    NodeCall,
    NodeMethod,
    NodeArray,
    NodeRange,
    NodeIndex,
    NodeMemberAccess,
    NodeRawC,
    NodeRawAsm
} NodeType;

struct Node {
    NodeType type;
    int line;
    int column;
    union {
        struct { char *value; TokenType kind; } literal;
        struct { char *name; } variable;
        struct { TokenType opCode; Node *operand; } unary;
        struct { TokenType opCode; Node *left; Node *right; } binary;
        struct { TokenType opCode; Node *operand; } postfix;
        struct { char *callee; Node **args; char **argNames; int argCount; } call;
        struct { Node *object; char *method; Node **args; int argCount; } method;
        struct { Node **elements; int count; } array;
        struct { Node *start; Node *end; } range;
        struct { Node *object; Node *index; } index;
        struct { Node *object; char *field; } memberAccess;
        struct { char *code; bool skipped; bool isDeprecatedStdc; } rawC;
        struct { char *code; bool skipped; bool hasStringLiterals; } rawAsm;
    } as;
};

typedef enum {
    StmtDeclaration,
    StmtStructDeclaration,
    StmtOverwrite,
    StmtGlobal,
    StmtExpression,
    StmtConditional,
    StmtWhile,
    StmtFor,
    StmtBreak,
    StmtContinue,
    StmtReturn,
    StmtScope,
    StmtFunction,
    StmtAttempt,
    StmtSabotage,
    StmtExit,
    StmtUsing,
    StmtImport
} StmtType;

struct Stmt {
    StmtType type;
    int line;
    int column;
    bool isExported;
    bool isPrivate;
    bool isReachable;
    char *modulePrefix;
    char *originFile;
    char *originSource;
    union {
        struct { TokenType varType; char *name; Node *init; } declaration;
        struct { char *name; char **fieldNames; TokenType *fieldTypes; int fieldCount; } structDecl;
        struct { char *name; Node *value; TokenType forcedType; } overwrite;
        struct { char *name; } globalDecl;
        struct { Node *expr; } expression;
        struct { Node *cond; Stmt *thenBranch; Stmt *elseBranch; } conditional;
        struct { Stmt *init; Node *cond; Stmt *body; } whileLoop;
        struct { Stmt *init; Node *cond; Node *step; Stmt *body; } forLoop;
        struct { Node *value; } returnStmt;
        struct { Stmt **body; int count; } scope;
        struct {
            char *name;
            char **paramNames;
            TokenType *paramTypes;
            Node **paramDefaults;
            int paramCount;
            TokenType returnType;
            Stmt *body;
        } function;
        struct { Stmt *tryBlock; Stmt *catchBlock; } attempt;
        struct { Node *errorExpr; } sabotage;
        struct { Node *codeExpr; } exitStmt;
        struct { char *packageName; } usingPackage;
        struct { char *moduleName; } importModule;
    } as;
};

typedef struct {
    char *name;
    uint64_t nameHash;
    char **paramNames;
    TokenType *paramTypes;
    Node **paramDefaults;
    TokenType returnType;
    int arity;
    int defLine;
    int defColumn;
    const char *defFile;
    const char *defSource;
} FunctionSignature;

typedef struct {
    char *name;
    uint64_t nameHash;
    TokenType varType;
    bool isRead;
    bool isParam;
    int line;
    int column;
} ScopeVar;

typedef struct {
    ScopeVar *variables;
    int count;
} ScopeTable;

typedef struct {
    char *name;
    char *configPath;
} PackageMapping;

typedef struct {
    char *name;
    char **exportedFuncs;
    int funcCount;
    char **exportedVars;
    int varCount;
} ImportedModule;

typedef struct {
    FunctionSignature *functions;
    int functionCount;
    char **globals;
    TokenType *globalTypes;
    int globalCount;
    TokenType currentReturnType;
    const char *source;
    const char *filePath;
    bool allowForeign;
    int errorCount;
} SemanticContext;

typedef struct {
    const char *inputPath;
    const char *binaryOutput;
    const char *cOutput;
    const char *optLevel;
    const char *targetTriple;
    bool allowForeign;
    bool checkOnly;
    bool keepC;
    bool sanitize;
    PackageMapping *packages;
    int packageCount;
} CompilerOptions;

#if defined(__x86_64__)
extern uint64_t spp_asm_hash64(const uint8_t *data, size_t len);
extern void spp_asm_pause(void);
#endif

static inline uint64_t sppHashString(const char *str) {
    if (!str) return 0;
    size_t len = strlen(str);
#if defined(__x86_64__)
    return spp_asm_hash64((const uint8_t *)str, len);
#else
    uint64_t hash = 0xcbf29ce484222325ULL;
    for (size_t i = 0; i < len; i++) {
        hash ^= (unsigned char)str[i];
        hash *= 0x100000001b3ULL;
    }
    return hash;
#endif
}

static inline char* readRegularFile(const char *filePath, size_t *outSize) {
    FILE *file = fopen(filePath, "rb");
    if (!file) return NULL;
#ifdef _MSC_VER
    struct _stat64 fileStat;
    if (_fstat64(_fileno(file), &fileStat) != 0 || !S_ISREG(fileStat.st_mode) || fileStat.st_size < 0) {
        fclose(file);
        return NULL;
    }
#else
    struct stat fileStat;
    if (fstat(fileno(file), &fileStat) != 0 || !S_ISREG(fileStat.st_mode) || fileStat.st_size < 0) {
        fclose(file);
        return NULL;
    }
#endif
    size_t fileSize = (size_t)fileStat.st_size;
    if (fileSize > SPP_MAX_SOURCE_BYTES) {
        fclose(file);
        return NULL;
    }
    char *buffer = malloc(fileSize + 1);
    if (!buffer) {
        fclose(file);
        return NULL;
    }
    size_t readBytes = fread(buffer, 1, fileSize, file);
    buffer[readBytes] = '\0';
    fclose(file);
    if (outSize) *outSize = readBytes;
    return buffer;
}

TokenList lex(const char *source);
Stmt** parseProgram(TokenList tokens, int *stmtCount, char **error, int *errorLine, int *errorCol);
bool resolveImports(Stmt ***stmts, int *count, CompilerOptions *options, const char *source, const char *filePath);
bool validateProgram(Stmt **stmts, int count, const char *source, const char *filePath, bool allowForeign);
void eliminateDeadCode(Stmt ***stmts, int *count);
bool emitProgram(FILE *out, Stmt **stmts, int count, char **error);
bool formatSppFile(const char *filePath, bool checkOnly);

const char* getGcRuntimeCode(void);
void emitStdlibRuntime(FILE *out);
void freeTokenList(TokenList *list);
void freeStmt(Stmt *stmt);
void freeProgram(Stmt **stmts, int count);

#endif