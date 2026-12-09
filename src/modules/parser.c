/*
(C) 2026 github.com/fds-studio @ FDS
This program is licensed under AGPLv3 terms
SPDX-License-Identifier: AGPL-3.0-only
*/

#include "sppc.h"

#define MAX_PARSE_DEPTH 256

typedef struct {
    Token *tokens;
    int pos;
    int depth;
    char *error;
    int errorLine;
    int errorColumn;
} Parser;

static Token* peekToken(Parser *parser) {
    return &parser->tokens[parser->pos];
}

static Token* advanceToken(Parser *parser) {
    return &parser->tokens[parser->pos++];
}

static bool matchToken(Parser *parser, TokenType type) {
    if (peekToken(parser)->type == type) {
        advanceToken(parser);
        return true;
    }
    return false;
}

static void setParseError(Parser *parser, const char *msg) {
    if (!parser->error) {
        char buf[512];
        snprintf(buf, sizeof(buf), "%s (got '%s')", msg, peekToken(parser)->text);
        parser->error = strdup(buf);
        parser->errorLine = peekToken(parser)->line;
        parser->errorColumn = peekToken(parser)->column;
    }
}

static bool expectToken(Parser *parser, TokenType type, const char *msg) {
    if (peekToken(parser)->type == type) {
        advanceToken(parser);
        return true;
    }
    setParseError(parser, msg);
    return false;
}

static bool enterRecursion(Parser *parser) {
    if (parser->depth >= MAX_PARSE_DEPTH) {
        setParseError(parser, "maximum nesting depth exceeded");
        return false;
    }
    parser->depth++;
    return true;
}

static void leaveRecursion(Parser *parser) {
    if (parser->depth > 0) parser->depth--;
}

static bool isTypeToken(TokenType type) {
    return type == TokenInt || type == TokenFloat || type == TokenStr ||
           type == TokenBool || type == TokenArray || type == TokenPath ||
           type == TokenUndef || type == TokenVar;
}

static char* parseRawForeignBlock(Parser *parser, bool *hasStringLiterals) {
    *hasStringLiterals = false;
    if (!expectToken(parser, TokenLparen, "missing '('") ||
        !expectToken(parser, TokenLbrace, "missing '{'")) {
        return NULL;
    }
    CharBuffer rawCode;
    charBufferInit(&rawCode);
    int braceDepth = 1;
    while (peekToken(parser)->type != TokenEofTok) {
        if (peekToken(parser)->type == TokenLbrace) braceDepth++;
        else if (peekToken(parser)->type == TokenRbrace) {
            braceDepth--;
            if (braceDepth == 0) {
                advanceToken(parser);
                break;
            }
        }
        Token *token = advanceToken(parser);
        if (token->type == TokenStrLit || token->type == TokenRawStrLit) {
            *hasStringLiterals = true;
            charBufferPush(&rawCode, '"');
            for (int i = 0; token->text[i]; i++) {
                if (token->text[i] == '"') {
                    charBufferPush(&rawCode, '\\');
                    charBufferPush(&rawCode, '"');
                } else if (token->text[i] == '\\') {
                    charBufferPush(&rawCode, '\\');
                    charBufferPush(&rawCode, '\\');
                } else if (token->text[i] == '\n') {
                    charBufferPush(&rawCode, '\\');
                    charBufferPush(&rawCode, 'n');
                } else if (token->text[i] == '\r') {
                    charBufferPush(&rawCode, '\\');
                    charBufferPush(&rawCode, 'r');
                } else if (token->text[i] == '\t') {
                    charBufferPush(&rawCode, '\\');
                    charBufferPush(&rawCode, 't');
                } else {
                    charBufferPush(&rawCode, token->text[i]);
                }
            }
            charBufferPush(&rawCode, '"');
        } else {
            for (int i = 0; token->text[i]; i++) charBufferPush(&rawCode, token->text[i]);
        }
        charBufferPush(&rawCode, ' ');
    }
    if (braceDepth != 0) {
        setParseError(parser, "missing '}' in inline block");
        free(rawCode.data);
        return NULL;
    }
    if (!expectToken(parser, TokenRparen, "missing ')' after inline block")) {
        free(rawCode.data);
        return NULL;
    }
    return rawCode.data;
}

static Node* parseExpression(Parser *parser);
static Stmt* parseStatement(Parser *parser);
static Stmt* parseDeclarationTail(Parser *parser);

static Node* parsePrimary(Parser *parser) {
    if (!enterRecursion(parser)) return NULL;
    Token *current = peekToken(parser);
    int line = current->line;
    int col = current->column;
    Node *resultNode = NULL;

    if (matchToken(parser, TokenIntLit) || matchToken(parser, TokenFloatLit) ||
        matchToken(parser, TokenStrLit) || matchToken(parser, TokenRawStrLit)) {
        resultNode = calloc(1, sizeof(Node));
        resultNode->type = NodeLiteral;
        resultNode->line = line;
        resultNode->column = col;
        resultNode->as.literal.value = strdup(parser->tokens[parser->pos - 1].text);
        resultNode->as.literal.kind = parser->tokens[parser->pos - 1].type;
    } else if (matchToken(parser, TokenTrue) || matchToken(parser, TokenFalse)) {
        resultNode = calloc(1, sizeof(Node));
        resultNode->type = NodeLiteral;
        resultNode->line = line;
        resultNode->column = col;
        resultNode->as.literal.value = strdup(parser->tokens[parser->pos - 1].type == TokenTrue ? "1" : "0");
        resultNode->as.literal.kind = TokenBool;
    } else if (matchToken(parser, TokenNil)) {
        resultNode = calloc(1, sizeof(Node));
        resultNode->type = NodeLiteral;
        resultNode->line = line;
        resultNode->column = col;
        resultNode->as.literal.value = strdup("nil");
        resultNode->as.literal.kind = TokenNil;
    } else if (matchToken(parser, TokenEofKw)) {
        resultNode = calloc(1, sizeof(Node));
        resultNode->type = NodeLiteral;
        resultNode->line = line;
        resultNode->column = col;
        resultNode->as.literal.value = strdup("-1");
        resultNode->as.literal.kind = TokenIntLit;
    } else if (matchToken(parser, TokenLbracket)) {
        resultNode = calloc(1, sizeof(Node));
        resultNode->type = NodeArray;
        resultNode->line = line;
        resultNode->column = col;
        if (!matchToken(parser, TokenRbracket)) {
            do {
                Node *elem = parseExpression(parser);
                if (!elem) {
                    leaveRecursion(parser);
                    return resultNode;
                }
                resultNode->as.array.elements = realloc(resultNode->as.array.elements, (size_t)(resultNode->as.array.count + 1) * sizeof(Node*));
                resultNode->as.array.elements[resultNode->as.array.count++] = elem;
            } while (matchToken(parser, TokenComma));
            if (!expectToken(parser, TokenRbracket, "missing ']' after array elements")) {
                leaveRecursion(parser);
                return NULL;
            }
        }
    } else if (matchToken(parser, TokenIdent) || matchToken(parser, TokenPath)) {
        char *name = strdup(parser->tokens[parser->pos - 1].text);
        bool isLegacyStdcRunC = (strcmp(name, "stdc") == 0 &&
                                 peekToken(parser)->type == TokenColon &&
                                 parser->tokens[parser->pos + 1].type == TokenIdent &&
                                 strcmp(parser->tokens[parser->pos + 1].text, "RunC") == 0);
        bool isInlineC = (strcmp(name, "runC") == 0);
        bool isInlineAsm = (strcmp(name, "runAsm") == 0);

        if (isLegacyStdcRunC) {
            advanceToken(parser);
            advanceToken(parser);
            bool hasStrings = false;
            char *code = parseRawForeignBlock(parser, &hasStrings);
            free(name);
            if (!code) {
                leaveRecursion(parser);
                return NULL;
            }
            resultNode = calloc(1, sizeof(Node));
            resultNode->type = NodeRawC;
            resultNode->line = line;
            resultNode->column = col;
            resultNode->as.rawC.code = code;
            resultNode->as.rawC.isDeprecatedStdc = true;
        } else if ((isInlineC || isInlineAsm) &&
                   peekToken(parser)->type == TokenLparen &&
                   parser->tokens[parser->pos + 1].type == TokenLbrace) {
            bool hasStrings = false;
            char *code = parseRawForeignBlock(parser, &hasStrings);
            free(name);
            if (!code) {
                leaveRecursion(parser);
                return NULL;
            }
            resultNode = calloc(1, sizeof(Node));
            resultNode->line = line;
            resultNode->column = col;
            if (isInlineC) {
                resultNode->type = NodeRawC;
                resultNode->as.rawC.code = code;
            } else {
                resultNode->type = NodeRawAsm;
                resultNode->as.rawAsm.code = code;
                resultNode->as.rawAsm.hasStringLiterals = hasStrings;
            }
        } else {
            resultNode = calloc(1, sizeof(Node));
            resultNode->type = NodeVariable;
            resultNode->line = line;
            resultNode->column = col;
            resultNode->as.variable.name = name;
        }
    } else if (matchToken(parser, TokenLparen)) {
        resultNode = parseExpression(parser);
        if (!resultNode || !expectToken(parser, TokenRparen, "missing ')'")) {
            leaveRecursion(parser);
            return NULL;
        }
    } else {
        setParseError(parser, "expected expression");
    }

    leaveRecursion(parser);
    return resultNode;
}

static Node* parsePostfix(Parser *parser) {
    Node *node = parsePrimary(parser);
    while (node) {
        if (matchToken(parser, TokenLparen)) {
            Node *call = calloc(1, sizeof(Node));
            call->type = NodeCall;
            call->line = node->line;
            call->column = node->column;
            call->as.call.callee = node->type == NodeVariable ? strdup(node->as.variable.name) : strdup("anonymous");
            if (!matchToken(parser, TokenRparen)) {
                do {
                    char *argName = NULL;
                    if (peekToken(parser)->type == TokenIdent && parser->tokens[parser->pos + 1].type == TokenAssign) {
                        argName = strdup(advanceToken(parser)->text);
                        advanceToken(parser);
                    }
                    Node *argExpr = parseExpression(parser);
                    if (!argExpr) {
                        free(argName);
                        return NULL;
                    }
                    call->as.call.args = realloc(call->as.call.args, (size_t)(call->as.call.argCount + 1) * sizeof(Node*));
                    call->as.call.argNames = realloc(call->as.call.argNames, (size_t)(call->as.call.argCount + 1) * sizeof(char*));
                    call->as.call.args[call->as.call.argCount] = argExpr;
                    call->as.call.argNames[call->as.call.argCount] = argName;
                    call->as.call.argCount++;
                } while (matchToken(parser, TokenComma));
                if (!expectToken(parser, TokenRparen, "missing ')' after arguments")) return NULL;
            }
            node = call;
        } else if (peekToken(parser)->type == TokenColon &&
                   (parser->tokens[parser->pos + 1].type == TokenIdent || parser->tokens[parser->pos + 1].type == TokenExit) &&
                   parser->tokens[parser->pos + 2].type == TokenLparen) {
            advanceToken(parser);
            char *methodName = strdup(advanceToken(parser)->text);
            advanceToken(parser);
            Node *method = calloc(1, sizeof(Node));
            method->type = NodeMethod;
            method->line = node->line;
            method->column = node->column;
            method->as.method.object = node;
            method->as.method.method = methodName;
            if (!matchToken(parser, TokenRparen)) {
                do {
                    Node *argExpr = parseExpression(parser);
                    if (!argExpr) return NULL;
                    method->as.method.args = realloc(method->as.method.args, (size_t)(method->as.method.argCount + 1) * sizeof(Node*));
                    method->as.method.args[method->as.method.argCount++] = argExpr;
                } while (matchToken(parser, TokenComma));
                if (!expectToken(parser, TokenRparen, "missing ')' after method arguments")) return NULL;
            }
            node = method;
        } else if (matchToken(parser, TokenDot)) {
            if (!expectToken(parser, TokenIdent, "expected field identifier after '.'")) return NULL;
            char *field = strdup(parser->tokens[parser->pos - 1].text);
            Node *access = calloc(1, sizeof(Node));
            access->type = NodeMemberAccess;
            access->line = node->line;
            access->column = node->column;
            access->as.memberAccess.object = node;
            access->as.memberAccess.field = field;
            node = access;
        } else if (matchToken(parser, TokenLbracket)) {
            Node *indexExpr = parseExpression(parser);
            if (!indexExpr) return NULL;
            if (!expectToken(parser, TokenRbracket, "missing ']'")) return NULL;
            Node *idx = calloc(1, sizeof(Node));
            idx->type = NodeIndex;
            idx->line = node->line;
            idx->column = node->column;
            idx->as.index.object = node;
            idx->as.index.index = indexExpr;
            node = idx;
        } else if (matchToken(parser, TokenInc) || matchToken(parser, TokenDec)) {
            TokenType opCode = parser->tokens[parser->pos - 1].type;
            Node *post = calloc(1, sizeof(Node));
            post->type = NodePostfix;
            post->line = node->line;
            post->column = node->column;
            post->as.postfix.opCode = opCode;
            post->as.postfix.operand = node;
            node = post;
        } else {
            break;
        }
    }
    return node;
}

static Node* parseUnary(Parser *parser) {
    if (!enterRecursion(parser)) return NULL;
    Token *current = peekToken(parser);
    Node *resultNode = NULL;
    if (matchToken(parser, TokenNot) || matchToken(parser, TokenBitNot) || matchToken(parser, TokenMinus) ||
        matchToken(parser, TokenPlus) || matchToken(parser, TokenInc) || matchToken(parser, TokenDec) ||
        matchToken(parser, TokenRun) || matchToken(parser, TokenInquire)) {
        TokenType opCode = parser->tokens[parser->pos - 1].type;
        Node *operand = parseUnary(parser);
        if (operand) {
            resultNode = calloc(1, sizeof(Node));
            resultNode->type = NodeUnary;
            resultNode->line = current->line;
            resultNode->column = current->column;
            resultNode->as.unary.opCode = opCode;
            resultNode->as.unary.operand = operand;
        }
    } else {
        resultNode = parsePostfix(parser);
    }
    leaveRecursion(parser);
    return resultNode;
}

static Node* makeBinaryNode(Node *left, Node *right, TokenType opCode) {
    Node *binary = calloc(1, sizeof(Node));
    binary->type = NodeBinary;
    binary->line = left->line;
    binary->column = left->column;
    binary->as.binary.left = left;
    binary->as.binary.right = right;
    binary->as.binary.opCode = opCode;
    return binary;
}

static Node* parseFactor(Parser *parser) {
    Node *node = parseUnary(parser);
    if (!node) return NULL;
    while (matchToken(parser, TokenStar) || matchToken(parser, TokenSlash) || matchToken(parser, TokenPercent)) {
        TokenType opCode = parser->tokens[parser->pos - 1].type;
        Node *right = parseUnary(parser);
        if (!right) return NULL;
        node = makeBinaryNode(node, right, opCode);
    }
    return node;
}

static Node* parseTerm(Parser *parser) {
    Node *node = parseFactor(parser);
    if (!node) return NULL;
    while (matchToken(parser, TokenPlus) || matchToken(parser, TokenMinus)) {
        TokenType opCode = parser->tokens[parser->pos - 1].type;
        Node *right = parseFactor(parser);
        if (!right) return NULL;
        node = makeBinaryNode(node, right, opCode);
    }
    return node;
}

static Node* parseRange(Parser *parser) {
    Node *node = parseTerm(parser);
    if (!node) return NULL;
    if (matchToken(parser, TokenColon)) {
        Node *right = parseTerm(parser);
        if (!right) return NULL;
        Node *range = calloc(1, sizeof(Node));
        range->type = NodeRange;
        range->line = node->line;
        range->column = node->column;
        range->as.range.start = node;
        range->as.range.end = right;
        return range;
    }
    return node;
}

static Node* parseShift(Parser *parser) {
    Node *node = parseRange(parser);
    if (!node) return NULL;
    while (matchToken(parser, TokenShl) || matchToken(parser, TokenShr)) {
        TokenType opCode = parser->tokens[parser->pos - 1].type;
        Node *right = parseRange(parser);
        if (!right) return NULL;
        node = makeBinaryNode(node, right, opCode);
    }
    return node;
}

static Node* parseComparison(Parser *parser) {
    Node *node = parseShift(parser);
    if (!node) return NULL;
    while (matchToken(parser, TokenLt) || matchToken(parser, TokenGt) || matchToken(parser, TokenLte) || matchToken(parser, TokenGte)) {
        TokenType opCode = parser->tokens[parser->pos - 1].type;
        Node *right = parseShift(parser);
        if (!right) return NULL;
        node = makeBinaryNode(node, right, opCode);
    }
    return node;
}

static Node* parseEquality(Parser *parser) {
    Node *node = parseComparison(parser);
    if (!node) return NULL;
    while (matchToken(parser, TokenEq) || matchToken(parser, TokenNeq)) {
        TokenType opCode = parser->tokens[parser->pos - 1].type;
        Node *right = parseComparison(parser);
        if (!right) return NULL;
        node = makeBinaryNode(node, right, opCode);
    }
    return node;
}

static Node* parseBitwiseAnd(Parser *parser) {
    Node *node = parseEquality(parser);
    if (!node) return NULL;
    while (matchToken(parser, TokenBitAnd)) {
        Node *right = parseEquality(parser);
        if (!right) return NULL;
        node = makeBinaryNode(node, right, TokenBitAnd);
    }
    return node;
}

static Node* parseBitwiseXor(Parser *parser) {
    Node *node = parseBitwiseAnd(parser);
    if (!node) return NULL;
    while (matchToken(parser, TokenBitXor)) {
        Node *right = parseBitwiseAnd(parser);
        if (!right) return NULL;
        node = makeBinaryNode(node, right, TokenBitXor);
    }
    return node;
}

static Node* parseBitwiseOr(Parser *parser) {
    Node *node = parseBitwiseXor(parser);
    if (!node) return NULL;
    while (matchToken(parser, TokenBitOr)) {
        Node *right = parseBitwiseXor(parser);
        if (!right) return NULL;
        node = makeBinaryNode(node, right, TokenBitOr);
    }
    return node;
}

static Node* parseLogicalAnd(Parser *parser) {
    Node *node = parseBitwiseOr(parser);
    if (!node) return NULL;
    while (peekToken(parser)->type == TokenAnd) {
        if (parser->tokens[parser->pos + 1].type == TokenIdent &&
            strcmp(parser->tokens[parser->pos + 1].text, "type") == 0 &&
            parser->tokens[parser->pos + 2].type == TokenColon) {
            break;
        }
        advanceToken(parser);
        Node *right = parseBitwiseOr(parser);
        if (!right) return NULL;
        node = makeBinaryNode(node, right, TokenAnd);
    }
    return node;
}

static Node* parseLogicalOr(Parser *parser) {
    Node *node = parseLogicalAnd(parser);
    if (!node) return NULL;
    while (matchToken(parser, TokenOr)) {
        Node *right = parseLogicalAnd(parser);
        if (!right) return NULL;
        node = makeBinaryNode(node, right, TokenOr);
    }
    return node;
}

static Node* parseAssignment(Parser *parser) {
    Node *node = parseLogicalOr(parser);
    if (!node) return NULL;
    if (matchToken(parser, TokenAssign) || matchToken(parser, TokenPlusAssign) || matchToken(parser, TokenMinusAssign) ||
        matchToken(parser, TokenStarAssign) || matchToken(parser, TokenSlashAssign) || matchToken(parser, TokenPercentAssign) ||
        matchToken(parser, TokenBitAndAssign) || matchToken(parser, TokenBitOrAssign) || matchToken(parser, TokenBitXorAssign) ||
        matchToken(parser, TokenShlAssign) || matchToken(parser, TokenShrAssign)) {
        TokenType opCode = parser->tokens[parser->pos - 1].type;
        Node *right = parseAssignment(parser);
        if (!right) return NULL;
        return makeBinaryNode(node, right, opCode);
    }
    return node;
}

static Node* parseExpression(Parser *parser) {
    if (!enterRecursion(parser)) return NULL;
    Node *node = parseAssignment(parser);
    leaveRecursion(parser);
    return node;
}

static Stmt* parseIfChain(Parser *parser) {
    if (!enterRecursion(parser)) return NULL;
    Token *current = peekToken(parser);
    if (!expectToken(parser, TokenLparen, "missing '(' after if condition")) {
        leaveRecursion(parser);
        return NULL;
    }
    Node *condition = parseExpression(parser);
    if (!condition || !expectToken(parser, TokenRparen, "missing ')' after if condition")) {
        leaveRecursion(parser);
        return NULL;
    }
    Stmt *thenBranch = parseStatement(parser);
    if (parser->error) {
        leaveRecursion(parser);
        return NULL;
    }

    Stmt *elseBranch = NULL;
    if (matchToken(parser, TokenElseif)) {
        elseBranch = parseIfChain(parser);
    } else if (matchToken(parser, TokenElse)) {
        elseBranch = parseStatement(parser);
    }

    leaveRecursion(parser);
    if (parser->error) return NULL;

    Stmt *stmt = calloc(1, sizeof(Stmt));
    stmt->type = StmtConditional;
    stmt->line = current->line;
    stmt->column = current->column;
    stmt->as.conditional.cond = condition;
    stmt->as.conditional.thenBranch = thenBranch;
    stmt->as.conditional.elseBranch = elseBranch;
    return stmt;
}

static Stmt* parseDeclarationTail(Parser *parser) {
    Token *current = peekToken(parser);
    TokenType varType = TokenUndef;
    char *name = NULL;

    if (matchToken(parser, TokenVar)) {
        if (peekToken(parser)->type != TokenIdent && peekToken(parser)->type != TokenPath) {
            setParseError(parser, "expected identifier after 'var'");
            return NULL;
        }
        name = strdup(advanceToken(parser)->text);
        if (!expectToken(parser, TokenColon, "missing ': <type>' annotation after variable name")) {
            free(name);
            return NULL;
        }
        if (!isTypeToken(peekToken(parser)->type) && peekToken(parser)->type != TokenIdent) {
            setParseError(parser, "expected explicit type after ':'");
            free(name);
            return NULL;
        }
        varType = advanceToken(parser)->type;
    } else {
        if (!isTypeToken(peekToken(parser)->type) && peekToken(parser)->type != TokenIdent) {
            setParseError(parser, "expected explicit type annotation in declaration");
            return NULL;
        }
        varType = advanceToken(parser)->type;
        if (peekToken(parser)->type != TokenIdent && peekToken(parser)->type != TokenPath) {
            setParseError(parser, "expected identifier after type annotation");
            return NULL;
        }
        name = strdup(advanceToken(parser)->text);
    }

    Node *init = NULL;
    if (matchToken(parser, TokenAssign)) {
        init = parseExpression(parser);
        if (!init) {
            free(name);
            return NULL;
        }
    }
    if (peekToken(parser)->type == TokenSemi) {
        advanceToken(parser);
    }

    Stmt *stmt = calloc(1, sizeof(Stmt));
    stmt->type = StmtDeclaration;
    stmt->line = current->line;
    stmt->column = current->column;
    stmt->as.declaration.varType = varType;
    stmt->as.declaration.name = name;
    stmt->as.declaration.init = init;
    return stmt;
}

static Stmt* parseStatement(Parser *parser) {
    if (!enterRecursion(parser)) return NULL;
    Token *current = peekToken(parser);
    int line = current->line;
    int col = current->column;
    Stmt *resultStmt = NULL;

    if (matchToken(parser, TokenUsing)) {
        expectToken(parser, TokenPackage, "expected 'package' after 'using'");
        if (!expectToken(parser, TokenIdent, "expected package name")) {
            leaveRecursion(parser);
            return NULL;
        }
        char *packageName = strdup(parser->tokens[parser->pos - 1].text);
        expectToken(parser, TokenSemi, "missing ';' after using statement");
        resultStmt = calloc(1, sizeof(Stmt));
        resultStmt->type = StmtUsing;
        resultStmt->line = line;
        resultStmt->column = col;
        resultStmt->as.usingPackage.packageName = packageName;
    } else if (matchToken(parser, TokenImport)) {
        if (!matchToken(parser, TokenIdent) && !matchToken(parser, TokenStrLit)) {
            expectToken(parser, TokenIdent, "expected module name after 'import'");
            leaveRecursion(parser);
            return NULL;
        }
        char *moduleName = strdup(parser->tokens[parser->pos - 1].text);
        expectToken(parser, TokenSemi, "missing ';' after import");
        resultStmt = calloc(1, sizeof(Stmt));
        resultStmt->type = StmtImport;
        resultStmt->line = line;
        resultStmt->column = col;
        resultStmt->as.importModule.moduleName = moduleName;
    } else {
        bool isExport = matchToken(parser, TokenExport);
        if (isExport || matchToken(parser, TokenDeclare)) {
            if (matchToken(parser, TokenStruct)) {
                if (peekToken(parser)->type != TokenIdent) {
                    setParseError(parser, "expected struct name");
                    leaveRecursion(parser);
                    return NULL;
                }
                char *structName = strdup(advanceToken(parser)->text);
                if (!expectToken(parser, TokenLbrace, "missing '{' after struct name")) {
                    free(structName);
                    leaveRecursion(parser);
                    return NULL;
                }

                char **fieldNames = NULL;
                TokenType *fieldTypes = NULL;
                int fieldCount = 0;

                while (!matchToken(parser, TokenRbrace)) {
                    if (peekToken(parser)->type == TokenEofTok) {
                        setParseError(parser, "missing '}' in struct declaration");
                        free(structName);
                        for (int i = 0; i < fieldCount; i++) free(fieldNames[i]);
                        free(fieldNames);
                        free(fieldTypes);
                        leaveRecursion(parser);
                        return NULL;
                    }
                    char *fieldName = NULL;
                    TokenType ftype = TokenUndef;
                    bool isTypeFirst = (isTypeToken(peekToken(parser)->type) || peekToken(parser)->type == TokenIdent) &&
                                       (parser->tokens[parser->pos + 1].type == TokenIdent || parser->tokens[parser->pos + 1].type == TokenPath);

                    if (isTypeFirst) {
                        ftype = advanceToken(parser)->type;
                        fieldName = strdup(advanceToken(parser)->text);
                    } else {
                        if (peekToken(parser)->type != TokenIdent && peekToken(parser)->type != TokenPath) {
                            setParseError(parser, "expected field name");
                            free(structName);
                            for (int i = 0; i < fieldCount; i++) free(fieldNames[i]);
                            free(fieldNames);
                            free(fieldTypes);
                            leaveRecursion(parser);
                            return NULL;
                        }
                        fieldName = strdup(advanceToken(parser)->text);
                        if (!expectToken(parser, TokenColon, "missing ':' after field name")) {
                            free(fieldName);
                            free(structName);
                            for (int i = 0; i < fieldCount; i++) free(fieldNames[i]);
                            free(fieldNames);
                            free(fieldTypes);
                            leaveRecursion(parser);
                            return NULL;
                        }
                        ftype = advanceToken(parser)->type;
                    }
                    matchToken(parser, TokenComma);
                    matchToken(parser, TokenSemi);

                    fieldNames = realloc(fieldNames, (size_t)(fieldCount + 1) * sizeof(char*));
                    fieldTypes = realloc(fieldTypes, (size_t)(fieldCount + 1) * sizeof(TokenType));
                    fieldNames[fieldCount] = fieldName;
                    fieldTypes[fieldCount] = ftype;
                    fieldCount++;
                }
                matchToken(parser, TokenSemi);
                resultStmt = calloc(1, sizeof(Stmt));
                resultStmt->type = StmtStructDeclaration;
                resultStmt->line = line;
                resultStmt->column = col;
                resultStmt->isExported = isExport;
                resultStmt->as.structDecl.name = structName;
                resultStmt->as.structDecl.fieldNames = fieldNames;
                resultStmt->as.structDecl.fieldTypes = fieldTypes;
                resultStmt->as.structDecl.fieldCount = fieldCount;
            } else if (matchToken(parser, TokenFunction)) {
                if (peekToken(parser)->type != TokenIdent && peekToken(parser)->type != TokenExit) {
                    setParseError(parser, "expected function name");
                    leaveRecursion(parser);
                    return NULL;
                }
                char *name = strdup(advanceToken(parser)->text);
                if (!expectToken(parser, TokenLparen, "missing '(' after function name")) {
                    free(name);
                    leaveRecursion(parser);
                    return NULL;
                }

                char **paramNames = NULL;
                TokenType *paramTypes = NULL;
                Node **paramDefaults = NULL;
                int paramCount = 0;

                if (peekToken(parser)->type != TokenRparen) {
                    do {
                        char *pname = NULL;
                        TokenType ptype = TokenUndef;
                        bool isTypeFirst = (isTypeToken(peekToken(parser)->type) || peekToken(parser)->type == TokenIdent) &&
                                           (parser->tokens[parser->pos + 1].type == TokenIdent || parser->tokens[parser->pos + 1].type == TokenPath);

                        if (isTypeFirst) {
                            ptype = advanceToken(parser)->type;
                            pname = strdup(advanceToken(parser)->text);
                        } else {
                            if (peekToken(parser)->type != TokenIdent && peekToken(parser)->type != TokenPath) {
                                setParseError(parser, "expected parameter name");
                                free(name);
                                leaveRecursion(parser);
                                return NULL;
                            }
                            pname = strdup(advanceToken(parser)->text);
                            if (!expectToken(parser, TokenColon, "missing ': <type>' on parameter")) {
                                free(pname);
                                free(name);
                                leaveRecursion(parser);
                                return NULL;
                            }
                            ptype = advanceToken(parser)->type;
                        }
                        Node *defaultVal = NULL;
                        if (matchToken(parser, TokenAssign)) {
                            defaultVal = parseExpression(parser);
                            if (!defaultVal) {
                                free(pname);
                                free(name);
                                leaveRecursion(parser);
                                return NULL;
                            }
                        }
                        paramNames = realloc(paramNames, (size_t)(paramCount + 1) * sizeof(char*));
                        paramTypes = realloc(paramTypes, (size_t)(paramCount + 1) * sizeof(TokenType));
                        paramDefaults = realloc(paramDefaults, (size_t)(paramCount + 1) * sizeof(Node*));
                        paramNames[paramCount] = pname;
                        paramTypes[paramCount] = ptype;
                        paramDefaults[paramCount] = defaultVal;
                        paramCount++;
                    } while (matchToken(parser, TokenComma));
                }
                if (!expectToken(parser, TokenRparen, "missing ')' after parameters")) {
                    free(name);
                    leaveRecursion(parser);
                    return NULL;
                }

                TokenType retType = TokenUndef;
                if (matchToken(parser, TokenArrow)) {
                    retType = advanceToken(parser)->type;
                }

                Stmt *body = NULL;
                if (!matchToken(parser, TokenSemi)) {
                    body = parseStatement(parser);
                }
                resultStmt = calloc(1, sizeof(Stmt));
                resultStmt->type = StmtFunction;
                resultStmt->line = line;
                resultStmt->column = col;
                resultStmt->isExported = isExport;
                resultStmt->as.function.name = name;
                resultStmt->as.function.paramNames = paramNames;
                resultStmt->as.function.paramTypes = paramTypes;
                resultStmt->as.function.paramDefaults = paramDefaults;
                resultStmt->as.function.paramCount = paramCount;
                resultStmt->as.function.returnType = retType;
                resultStmt->as.function.body = body;
            } else if (matchToken(parser, TokenGlobal)) {
                if (peekToken(parser)->type != TokenIdent) {
                    setParseError(parser, "expected global variable name");
                    leaveRecursion(parser);
                    return NULL;
                }
                char *name = strdup(advanceToken(parser)->text);
                expectToken(parser, TokenSemi, "missing ';' after global");
                resultStmt = calloc(1, sizeof(Stmt));
                resultStmt->type = StmtGlobal;
                resultStmt->line = line;
                resultStmt->column = col;
                resultStmt->as.globalDecl.name = name;
            } else {
                resultStmt = parseDeclarationTail(parser);
                if (resultStmt) resultStmt->isExported = isExport;
            }
        } else if (matchToken(parser, TokenGlobal)) {
            if (peekToken(parser)->type != TokenIdent) {
                setParseError(parser, "expected identifier after global");
                leaveRecursion(parser);
                return NULL;
            }
            char *name = strdup(advanceToken(parser)->text);
            expectToken(parser, TokenSemi, "missing ';' after global");
            resultStmt = calloc(1, sizeof(Stmt));
            resultStmt->type = StmtGlobal;
            resultStmt->line = line;
            resultStmt->column = col;
            resultStmt->as.globalDecl.name = name;
        } else if (matchToken(parser, TokenOverwrite)) {
            if (peekToken(parser)->type != TokenIdent) {
                setParseError(parser, "expected variable name after overwrite");
                leaveRecursion(parser);
                return NULL;
            }
            char *name = strdup(advanceToken(parser)->text);
            if (!expectToken(parser, TokenColon, "missing ':' in overwrite")) {
                free(name);
                leaveRecursion(parser);
                return NULL;
            }
            Node *val = parseExpression(parser);
            if (!val) {
                free(name);
                leaveRecursion(parser);
                return NULL;
            }
            TokenType forcedType = TokenUndef;
            if (matchToken(parser, TokenAnd)) {
                if (!expectToken(parser, TokenIdent, "expected 'type' after '&&'") ||
                    !expectToken(parser, TokenColon, "missing ':' after 'type'")) {
                    free(name);
                    leaveRecursion(parser);
                    return NULL;
                }
                forcedType = advanceToken(parser)->type;
            }
            expectToken(parser, TokenSemi, "missing ';' after overwrite");
            resultStmt = calloc(1, sizeof(Stmt));
            resultStmt->type = StmtOverwrite;
            resultStmt->line = line;
            resultStmt->column = col;
            resultStmt->as.overwrite.name = name;
            resultStmt->as.overwrite.value = val;
            resultStmt->as.overwrite.forcedType = forcedType;
        } else if (matchToken(parser, TokenIf)) {
            resultStmt = parseIfChain(parser);
        } else if (matchToken(parser, TokenWhile)) {
            if (!expectToken(parser, TokenLparen, "missing '(' after while")) {
                leaveRecursion(parser);
                return NULL;
            }
            Stmt *initStmt = NULL;
            Node *condExpr = NULL;
            if (matchToken(parser, TokenDeclare)) {
                initStmt = parseDeclarationTail(parser);
                if (!initStmt || !expectToken(parser, TokenComma, "missing ',' after while initialization")) {
                    freeStmt(initStmt);
                    leaveRecursion(parser);
                    return NULL;
                }
                condExpr = parseExpression(parser);
            } else {
                Node *firstExpr = parseExpression(parser);
                if (!firstExpr) {
                    leaveRecursion(parser);
                    return NULL;
                }
                if (matchToken(parser, TokenComma)) {
                    initStmt = calloc(1, sizeof(Stmt));
                    initStmt->type = StmtExpression;
                    initStmt->line = line;
                    initStmt->column = col;
                    initStmt->as.expression.expr = firstExpr;
                    condExpr = parseExpression(parser);
                } else {
                    condExpr = firstExpr;
                }
            }
            if (!condExpr || !expectToken(parser, TokenRparen, "missing ')' after while condition")) {
                freeStmt(initStmt);
                leaveRecursion(parser);
                return NULL;
            }
            Stmt *body = parseStatement(parser);
            resultStmt = calloc(1, sizeof(Stmt));
            resultStmt->type = StmtWhile;
            resultStmt->line = line;
            resultStmt->column = col;
            resultStmt->as.whileLoop.init = initStmt;
            resultStmt->as.whileLoop.cond = condExpr;
            resultStmt->as.whileLoop.body = body;
        } else if (matchToken(parser, TokenFor)) {
            if (!expectToken(parser, TokenLparen, "missing '(' after for")) {
                leaveRecursion(parser);
                return NULL;
            }
            Stmt *initStmt = NULL;
            if (matchToken(parser, TokenDeclare)) {
                initStmt = parseDeclarationTail(parser);
                if (!initStmt) {
                    leaveRecursion(parser);
                    return NULL;
                }
            } else if (peekToken(parser)->type != TokenComma) {
                Node *initExpr = parseExpression(parser);
                if (!initExpr) {
                    leaveRecursion(parser);
                    return NULL;
                }
                initStmt = calloc(1, sizeof(Stmt));
                initStmt->type = StmtExpression;
                initStmt->line = line;
                initStmt->column = col;
                initStmt->as.expression.expr = initExpr;
            }
            if (!expectToken(parser, TokenComma, "missing ',' after for initializer")) {
                freeStmt(initStmt);
                leaveRecursion(parser);
                return NULL;
            }
            Node *condExpr = NULL;
            if (peekToken(parser)->type != TokenComma) {
                condExpr = parseExpression(parser);
                if (!condExpr) {
                    freeStmt(initStmt);
                    leaveRecursion(parser);
                    return NULL;
                }
            }
            if (!expectToken(parser, TokenComma, "missing ',' after for condition")) {
                freeStmt(initStmt);
                leaveRecursion(parser);
                return NULL;
            }
            Node *stepExpr = NULL;
            if (peekToken(parser)->type != TokenRparen) {
                stepExpr = parseExpression(parser);
                if (!stepExpr) {
                    freeStmt(initStmt);
                    leaveRecursion(parser);
                    return NULL;
                }
            }
            if (!expectToken(parser, TokenRparen, "missing ')' after for step")) {
                freeStmt(initStmt);
                leaveRecursion(parser);
                return NULL;
            }
            Stmt *body = parseStatement(parser);
            resultStmt = calloc(1, sizeof(Stmt));
            resultStmt->type = StmtFor;
            resultStmt->line = line;
            resultStmt->column = col;
            resultStmt->as.forLoop.init = initStmt;
            resultStmt->as.forLoop.cond = condExpr;
            resultStmt->as.forLoop.step = stepExpr;
            resultStmt->as.forLoop.body = body;
        } else if (matchToken(parser, TokenBreak)) {
            expectToken(parser, TokenSemi, "missing ';' after break");
            resultStmt = calloc(1, sizeof(Stmt));
            resultStmt->type = StmtBreak;
            resultStmt->line = line;
            resultStmt->column = col;
        } else if (matchToken(parser, TokenContinue)) {
            expectToken(parser, TokenSemi, "missing ';' after continue");
            resultStmt = calloc(1, sizeof(Stmt));
            resultStmt->type = StmtContinue;
            resultStmt->line = line;
            resultStmt->column = col;
        } else if (matchToken(parser, TokenReturn)) {
            Node *expr = NULL;
            if (peekToken(parser)->type != TokenSemi) {
                expr = parseExpression(parser);
                if (!expr) {
                    leaveRecursion(parser);
                    return NULL;
                }
            }
            expectToken(parser, TokenSemi, "missing ';' after return");
            resultStmt = calloc(1, sizeof(Stmt));
            resultStmt->type = StmtReturn;
            resultStmt->line = line;
            resultStmt->column = col;
            resultStmt->as.returnStmt.value = expr;
        } else if (matchToken(parser, TokenAttempt)) {
            Stmt *tryBlock = parseStatement(parser);
            if (!tryBlock || !expectToken(parser, TokenCatch, "missing 'catch' after attempt")) {
                freeStmt(tryBlock);
                leaveRecursion(parser);
                return NULL;
            }
            Stmt *catchBlock = parseStatement(parser);
            matchToken(parser, TokenSemi);
            resultStmt = calloc(1, sizeof(Stmt));
            resultStmt->type = StmtAttempt;
            resultStmt->line = line;
            resultStmt->column = col;
            resultStmt->as.attempt.tryBlock = tryBlock;
            resultStmt->as.attempt.catchBlock = catchBlock;
        } else if (matchToken(parser, TokenSabotage)) {
            Node *expr = parseExpression(parser);
            if (!expr) {
                leaveRecursion(parser);
                return NULL;
            }
            expectToken(parser, TokenSemi, "missing ';' after sabotage");
            resultStmt = calloc(1, sizeof(Stmt));
            resultStmt->type = StmtSabotage;
            resultStmt->line = line;
            resultStmt->column = col;
            resultStmt->as.sabotage.errorExpr = expr;
        } else if (matchToken(parser, TokenExit)) {
            Node *expr = NULL;
            if (peekToken(parser)->type != TokenSemi) {
                expr = parseExpression(parser);
                if (!expr) {
                    leaveRecursion(parser);
                    return NULL;
                }
            }
            expectToken(parser, TokenSemi, "missing ';' after exit");
            resultStmt = calloc(1, sizeof(Stmt));
            resultStmt->type = StmtExit;
            resultStmt->line = line;
            resultStmt->column = col;
            resultStmt->as.exitStmt.codeExpr = expr;
        } else if (matchToken(parser, TokenLbrace)) {
            Stmt *scope = calloc(1, sizeof(Stmt));
            scope->type = StmtScope;
            scope->line = line;
            scope->column = col;
            while (!matchToken(parser, TokenRbrace)) {
                if (peekToken(parser)->type == TokenEofTok) {
                    setParseError(parser, "missing '}'");
                    freeStmt(scope);
                    leaveRecursion(parser);
                    return NULL;
                }
                if (parser->error) {
                    freeStmt(scope);
                    leaveRecursion(parser);
                    return NULL;
                }
                Stmt *inner = parseStatement(parser);
                if (!inner) {
                    freeStmt(scope);
                    leaveRecursion(parser);
                    return NULL;
                }
                scope->as.scope.body = realloc(scope->as.scope.body, (size_t)(scope->as.scope.count + 1) * sizeof(Stmt*));
                scope->as.scope.body[scope->as.scope.count++] = inner;
            }
            resultStmt = scope;
        } else {
            Node *expr = parseExpression(parser);
            if (!expr) {
                leaveRecursion(parser);
                return NULL;
            }
            if (expr->type == NodeRawC || expr->type == NodeRawAsm) {
                matchToken(parser, TokenSemi);
            } else {
                expectToken(parser, TokenSemi, "missing ';'");
            }
            resultStmt = calloc(1, sizeof(Stmt));
            resultStmt->type = StmtExpression;
            resultStmt->line = line;
            resultStmt->column = col;
            resultStmt->as.expression.expr = expr;
        }
    }

    leaveRecursion(parser);
    return resultStmt;
}

Stmt** parseProgram(TokenList tokens, int *stmtCount, char **error, int *errorLine, int *errorCol) {
    Parser parser = { tokens.tokens, 0, 0, NULL, 1, 1 };
    Stmt **stmts = NULL;
    *stmtCount = 0;

    while (peekToken(&parser)->type != TokenEofTok && !parser.error) {
        Stmt *stmt = parseStatement(&parser);
        if (parser.error) {
            freeStmt(stmt);
            break;
        }
        stmts = realloc(stmts, (size_t)(*stmtCount + 1) * sizeof(Stmt*));
        stmts[(*stmtCount)++] = stmt;
    }
    if (parser.error) {
        freeProgram(stmts, *stmtCount);
        *stmtCount = 0;
        *error = parser.error;
        *errorLine = parser.errorLine;
        *errorCol = parser.errorColumn;
        return NULL;
    }
    return stmts;
}