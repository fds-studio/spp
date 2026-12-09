/*
(C) 2026 github.com/fds-studio @ FDS
This program is licensed under AGPLv3 terms
SPDX-License-Identifier: AGPL-3.0-only
*/

#include "sppc.h"
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <unistd.h>
#endif

static bool isSafeModuleIdent(const char *name) {
    if (!name || name[0] == '\0') return false;
    size_t len = strlen(name);
    if (len >= 128) return false;
    for (size_t i = 0; i < len; i++) {
        unsigned char ch = (unsigned char)name[i];
        if (!isalnum(ch) && ch != '_' && ch != '-') return false;
    }
    return true;
}

static bool isSafeModuleFile(const char *path) {
    if (!path || path[0] == '\0' || path[0] == '/' || path[0] == '\\') return false;
    if (isalpha((unsigned char)path[0]) && path[1] == ':') return false;
    size_t len = strlen(path);
    if (len >= 256) return false;
    for (size_t i = 0; i < len; i++) {
        unsigned char ch = (unsigned char)path[i];
        if (ch == '\\' || ch < 0x20) return false;
        if (path[i] == '.' && path[i + 1] == '.') {
            bool startBoundary = (i == 0 || path[i - 1] == '/');
            bool endBoundary = (path[i + 2] == '\0' || path[i + 2] == '/');
            if (startBoundary && endBoundary) return false;
        }
    }
    return true;
}

static void extractDirectory(const char *filePath, char *dirOut, size_t maxLen) {
    if (maxLen == 0) return;
    const char *slash = strrchr(filePath, '/');
    const char *bslash = strrchr(filePath, '\\');
    if (bslash && (!slash || bslash > slash)) slash = bslash;
    if (!slash) {
        snprintf(dirOut, maxLen, "./");
        return;
    }
    size_t dirLen = (size_t)(slash - filePath + 1);
    if (dirLen >= maxLen) dirLen = maxLen - 1;
    memcpy(dirOut, filePath, dirLen);
    dirOut[dirLen] = '\0';
}

static bool parseSeConfig(const char *tomlText, char *headerOut, size_t headerCap, char *sourceOut, size_t sourceCap) {
    headerOut[0] = '\0';
    sourceOut[0] = '\0';
    char *copy = strdup(tomlText);
    if (!copy) return false;

    bool valid = true;
    char *line = strtok(copy, "\n");
    while (line) {
        while (*line == ' ' || *line == '\t') line++;
        if (strncmp(line, "header", 6) == 0) {
            char *q1 = strchr(line, '"');
            char *q2 = q1 ? strchr(q1 + 1, '"') : NULL;
            if (q1 && q2) {
                size_t len = (size_t)(q2 - q1 - 1);
                if (len >= headerCap) {
                    valid = false;
                    break;
                }
                memcpy(headerOut, q1 + 1, len);
                headerOut[len] = '\0';
            }
        } else if (strncmp(line, "sources", 7) == 0) {
            char *q1 = strchr(line, '"');
            char *q2 = q1 ? strchr(q1 + 1, '"') : NULL;
            if (q1 && q2) {
                size_t len = (size_t)(q2 - q1 - 1);
                if (len >= sourceCap) {
                    valid = false;
                    break;
                }
                memcpy(sourceOut, q1 + 1, len);
                sourceOut[len] = '\0';
            }
        }
        line = strtok(NULL, "\n");
    }
    free(copy);
    return valid;
}

static bool nameInList(const char *name, char **list, int count) {
    for (int i = 0; i < count; i++) {
        if (strcmp(name, list[i]) == 0) return true;
    }
    return false;
}

static const char* typeTokenName(TokenType t) {
    switch (t) {
        case TokenInt: return "int";
        case TokenFloat: return "float";
        case TokenStr: return "str";
        case TokenBool: return "bool";
        case TokenArray: return "array";
        case TokenPath: return "path";
        case TokenNil: return "nil";
        case TokenUndef: return "undef";
        case TokenVar: return "var";
        default: return "unknown";
    }
}

static bool isTypeCompatible(TokenType expected, TokenType actual) {
    if (expected == TokenUndef || expected == TokenVar || actual == TokenUndef || actual == TokenVar) {
        return true;
    }
    if (actual == TokenNil) {
        return expected == TokenStr || expected == TokenPath || expected == TokenArray ||
               expected == TokenUndef || expected == TokenVar;
    }
    if (expected == actual) return true;
    if ((expected == TokenFloat && actual == TokenInt) || (expected == TokenInt && actual == TokenFloat)) return true;
    if ((expected == TokenStr && actual == TokenPath) || (expected == TokenPath && actual == TokenStr)) return true;
    return false;
}

static char* formatMangledName(const char *modName, const char *symbol) {
    size_t total = strlen("sppMod_") + strlen(modName) + 1 + strlen(symbol) + 1;
    char *mangled = malloc(total);
    if (!mangled) return strdup(symbol);
    snprintf(mangled, total, "sppMod_%s_%s", modName, symbol);
    return mangled;
}

static void mangleModuleInNode(Node *node, const char *modName, char **modFuncs, int funcCount, char **modVars, int varCount) {
    if (!node) return;
    switch (node->type) {
        case NodeVariable:
            if (nameInList(node->as.variable.name, modVars, varCount)) {
                char *mangled = formatMangledName(modName, node->as.variable.name);
                free(node->as.variable.name);
                node->as.variable.name = mangled;
            }
            break;
        case NodeCall:
            if (nameInList(node->as.call.callee, modFuncs, funcCount)) {
                char *mangled = formatMangledName(modName, node->as.call.callee);
                free(node->as.call.callee);
                node->as.call.callee = mangled;
            }
            for (int i = 0; i < node->as.call.argCount; i++) {
                mangleModuleInNode(node->as.call.args[i], modName, modFuncs, funcCount, modVars, varCount);
            }
            break;
        case NodeBinary:
            mangleModuleInNode(node->as.binary.left, modName, modFuncs, funcCount, modVars, varCount);
            mangleModuleInNode(node->as.binary.right, modName, modFuncs, funcCount, modVars, varCount);
            break;
        case NodeUnary:
            mangleModuleInNode(node->as.unary.operand, modName, modFuncs, funcCount, modVars, varCount);
            break;
        case NodePostfix:
            mangleModuleInNode(node->as.postfix.operand, modName, modFuncs, funcCount, modVars, varCount);
            break;
        case NodeMethod:
            mangleModuleInNode(node->as.method.object, modName, modFuncs, funcCount, modVars, varCount);
            for (int i = 0; i < node->as.method.argCount; i++) {
                mangleModuleInNode(node->as.method.args[i], modName, modFuncs, funcCount, modVars, varCount);
            }
            break;
        case NodeMemberAccess:
            mangleModuleInNode(node->as.memberAccess.object, modName, modFuncs, funcCount, modVars, varCount);
            break;
        case NodeArray:
            for (int i = 0; i < node->as.array.count; i++) {
                mangleModuleInNode(node->as.array.elements[i], modName, modFuncs, funcCount, modVars, varCount);
            }
            break;
        case NodeRange:
            mangleModuleInNode(node->as.range.start, modName, modFuncs, funcCount, modVars, varCount);
            mangleModuleInNode(node->as.range.end, modName, modFuncs, funcCount, modVars, varCount);
            break;
        case NodeIndex:
            mangleModuleInNode(node->as.index.object, modName, modFuncs, funcCount, modVars, varCount);
            mangleModuleInNode(node->as.index.index, modName, modFuncs, funcCount, modVars, varCount);
            break;
        default: break;
    }
}

static void mangleModuleInStmt(Stmt *stmt, const char *modName, char **modFuncs, int funcCount, char **modVars, int varCount) {
    if (!stmt) return;
    switch (stmt->type) {
        case StmtDeclaration:
            mangleModuleInNode(stmt->as.declaration.init, modName, modFuncs, funcCount, modVars, varCount);
            break;
        case StmtExpression:
            mangleModuleInNode(stmt->as.expression.expr, modName, modFuncs, funcCount, modVars, varCount);
            break;
        case StmtReturn:
            mangleModuleInNode(stmt->as.returnStmt.value, modName, modFuncs, funcCount, modVars, varCount);
            break;
        case StmtConditional:
            mangleModuleInNode(stmt->as.conditional.cond, modName, modFuncs, funcCount, modVars, varCount);
            mangleModuleInStmt(stmt->as.conditional.thenBranch, modName, modFuncs, funcCount, modVars, varCount);
            mangleModuleInStmt(stmt->as.conditional.elseBranch, modName, modFuncs, funcCount, modVars, varCount);
            break;
        case StmtWhile:
            mangleModuleInStmt(stmt->as.whileLoop.init, modName, modFuncs, funcCount, modVars, varCount);
            mangleModuleInNode(stmt->as.whileLoop.cond, modName, modFuncs, funcCount, modVars, varCount);
            mangleModuleInStmt(stmt->as.whileLoop.body, modName, modFuncs, funcCount, modVars, varCount);
            break;
        case StmtFor:
            mangleModuleInStmt(stmt->as.forLoop.init, modName, modFuncs, funcCount, modVars, varCount);
            mangleModuleInNode(stmt->as.forLoop.cond, modName, modFuncs, funcCount, modVars, varCount);
            mangleModuleInNode(stmt->as.forLoop.step, modName, modFuncs, funcCount, modVars, varCount);
            mangleModuleInStmt(stmt->as.forLoop.body, modName, modFuncs, funcCount, modVars, varCount);
            break;
        case StmtScope:
            for (int i = 0; i < stmt->as.scope.count; i++) {
                mangleModuleInStmt(stmt->as.scope.body[i], modName, modFuncs, funcCount, modVars, varCount);
            }
            break;
        case StmtFunction:
            mangleModuleInStmt(stmt->as.function.body, modName, modFuncs, funcCount, modVars, varCount);
            break;
        default: break;
    }
}

static bool rewriteNamespacedNode(Node *node, ImportedModule *mods, int modCount, const char *source, const char *filePath) {
    if (!node) return true;
    switch (node->type) {
        case NodeMethod: {
            for (int i = 0; i < node->as.method.argCount; i++) {
                if (!rewriteNamespacedNode(node->as.method.args[i], mods, modCount, source, filePath)) return false;
            }
            if (node->as.method.object->type == NodeVariable) {
                const char *targetName = node->as.method.object->as.variable.name;
                for (int m = 0; m < modCount; m++) {
                    if (strcmp(mods[m].name, targetName) == 0) {
                        if (!nameInList(node->as.method.method, mods[m].exportedFuncs, mods[m].funcCount)) {
                            char msg[256];
                            snprintf(msg, sizeof(msg), "function '%s' is not exported by module '%s'", node->as.method.method, targetName);
                            printSourceSnippet(source, filePath, node->line, node->column, msg);
                            return false;
                        }
                        char *mangled = formatMangledName(targetName, node->as.method.method);
                        Node **args = node->as.method.args;
                        int argCount = node->as.method.argCount;
                        free(node->as.method.object->as.variable.name);
                        free(node->as.method.object);
                        free(node->as.method.method);

                        node->type = NodeCall;
                        node->as.call.callee = mangled;
                        node->as.call.args = args;
                        node->as.call.argNames = calloc((size_t)argCount, sizeof(char*));
                        node->as.call.argCount = argCount;
                        return true;
                    }
                }
            }
            return rewriteNamespacedNode(node->as.method.object, mods, modCount, source, filePath);
        }
        case NodeMemberAccess: {
            if (node->as.memberAccess.object->type == NodeVariable) {
                const char *targetName = node->as.memberAccess.object->as.variable.name;
                for (int m = 0; m < modCount; m++) {
                    if (strcmp(mods[m].name, targetName) == 0) {
                        if (!nameInList(node->as.memberAccess.field, mods[m].exportedVars, mods[m].varCount)) {
                            char msg[256];
                            snprintf(msg, sizeof(msg), "symbol '%s' is not exported by module '%s'", node->as.memberAccess.field, targetName);
                            printSourceSnippet(source, filePath, node->line, node->column, msg);
                            return false;
                        }
                        char *mangled = formatMangledName(targetName, node->as.memberAccess.field);
                        free(node->as.memberAccess.object->as.variable.name);
                        free(node->as.memberAccess.object);
                        free(node->as.memberAccess.field);
                        node->type = NodeVariable;
                        node->as.variable.name = mangled;
                        return true;
                    }
                }
            }
            return rewriteNamespacedNode(node->as.memberAccess.object, mods, modCount, source, filePath);
        }
        case NodeCall: {
            for (int i = 0; i < node->as.call.argCount; i++) {
                if (!rewriteNamespacedNode(node->as.call.args[i], mods, modCount, source, filePath)) return false;
            }
            int matchMod = -1;
            int matchCount = 0;
            for (int m = 0; m < modCount; m++) {
                if (nameInList(node->as.call.callee, mods[m].exportedFuncs, mods[m].funcCount)) {
                    matchMod = m;
                    matchCount++;
                }
            }
            if (matchCount > 1) {
                char msg[256];
                snprintf(msg, sizeof(msg), "ambiguous call to '%s'; qualify with module name (e.g. %s:%s)",
                         node->as.call.callee, mods[matchMod].name, node->as.call.callee);
                printSourceSnippet(source, filePath, node->line, node->column, msg);
                return false;
            }
            if (matchCount == 1) {
                char *mangled = formatMangledName(mods[matchMod].name, node->as.call.callee);
                free(node->as.call.callee);
                node->as.call.callee = mangled;
            }
            return true;
        }
        case NodeVariable: {
            int matchMod = -1;
            int matchCount = 0;
            for (int m = 0; m < modCount; m++) {
                if (nameInList(node->as.variable.name, mods[m].exportedVars, mods[m].varCount)) {
                    matchMod = m;
                    matchCount++;
                }
            }
            if (matchCount == 1) {
                char *mangled = formatMangledName(mods[matchMod].name, node->as.variable.name);
                free(node->as.variable.name);
                node->as.variable.name = mangled;
            }
            return true;
        }
        case NodeBinary:
            return rewriteNamespacedNode(node->as.binary.left, mods, modCount, source, filePath) &&
                   rewriteNamespacedNode(node->as.binary.right, mods, modCount, source, filePath);
        case NodeUnary:
            return rewriteNamespacedNode(node->as.unary.operand, mods, modCount, source, filePath);
        case NodePostfix:
            return rewriteNamespacedNode(node->as.postfix.operand, mods, modCount, source, filePath);
        case NodeArray:
            for (int i = 0; i < node->as.array.count; i++) {
                if (!rewriteNamespacedNode(node->as.array.elements[i], mods, modCount, source, filePath)) return false;
            }
            return true;
        case NodeRange:
            return rewriteNamespacedNode(node->as.range.start, mods, modCount, source, filePath) &&
                   rewriteNamespacedNode(node->as.range.end, mods, modCount, source, filePath);
        case NodeIndex:
            return rewriteNamespacedNode(node->as.index.object, mods, modCount, source, filePath) &&
                   rewriteNamespacedNode(node->as.index.index, mods, modCount, source, filePath);
        default: return true;
    }
}

static bool rewriteNamespacedStmt(Stmt *stmt, ImportedModule *mods, int modCount, const char *source, const char *filePath) {
    if (!stmt) return true;
    switch (stmt->type) {
        case StmtDeclaration:
            return rewriteNamespacedNode(stmt->as.declaration.init, mods, modCount, source, filePath);
        case StmtOverwrite:
            return rewriteNamespacedNode(stmt->as.overwrite.value, mods, modCount, source, filePath);
        case StmtExpression:
            return rewriteNamespacedNode(stmt->as.expression.expr, mods, modCount, source, filePath);
        case StmtReturn:
            return rewriteNamespacedNode(stmt->as.returnStmt.value, mods, modCount, source, filePath);
        case StmtConditional:
            return rewriteNamespacedNode(stmt->as.conditional.cond, mods, modCount, source, filePath) &&
                   rewriteNamespacedStmt(stmt->as.conditional.thenBranch, mods, modCount, source, filePath) &&
                   rewriteNamespacedStmt(stmt->as.conditional.elseBranch, mods, modCount, source, filePath);
        case StmtWhile:
            return rewriteNamespacedStmt(stmt->as.whileLoop.init, mods, modCount, source, filePath) &&
                   rewriteNamespacedNode(stmt->as.whileLoop.cond, mods, modCount, source, filePath) &&
                   rewriteNamespacedStmt(stmt->as.whileLoop.body, mods, modCount, source, filePath);
        case StmtFor:
            return rewriteNamespacedStmt(stmt->as.forLoop.init, mods, modCount, source, filePath) &&
                   rewriteNamespacedNode(stmt->as.forLoop.cond, mods, modCount, source, filePath) &&
                   rewriteNamespacedNode(stmt->as.forLoop.step, mods, modCount, source, filePath) &&
                   rewriteNamespacedStmt(stmt->as.forLoop.body, mods, modCount, source, filePath);
        case StmtScope:
            for (int i = 0; i < stmt->as.scope.count; i++) {
                if (!rewriteNamespacedStmt(stmt->as.scope.body[i], mods, modCount, source, filePath)) return false;
            }
            return true;
        case StmtFunction:
            return rewriteNamespacedStmt(stmt->as.function.body, mods, modCount, source, filePath);
        case StmtAttempt:
            return rewriteNamespacedStmt(stmt->as.attempt.tryBlock, mods, modCount, source, filePath) &&
                   rewriteNamespacedStmt(stmt->as.attempt.catchBlock, mods, modCount, source, filePath);
        case StmtSabotage:
            return rewriteNamespacedNode(stmt->as.sabotage.errorExpr, mods, modCount, source, filePath);
        case StmtExit:
            return rewriteNamespacedNode(stmt->as.exitStmt.codeExpr, mods, modCount, source, filePath);
        default: return true;
    }
}

static bool probeConfigFile(const char *path) {
    FILE *probe = fopen(path, "rb");
    if (probe) {
        fclose(probe);
        return true;
    }
    return false;
}

static bool findModuleConfig(const char *modName, CompilerOptions *options, char *outPath, size_t maxLen) {
    for (int p = 0; p < options->packageCount; p++) {
        if (strcmp(options->packages[p].name, modName) == 0) {
            snprintf(outPath, maxLen, "%s", options->packages[p].configPath);
            return true;
        }
    }

    snprintf(outPath, maxLen, "lib/%s/se.config.toml", modName);
    if (probeConfigFile(outPath)) return true;

    snprintf(outPath, maxLen, "spp_modules/%s/se.config.toml", modName);
    if (probeConfigFile(outPath)) return true;

    snprintf(outPath, maxLen, "src/package/%s/se.config.toml", modName);
    if (probeConfigFile(outPath)) return true;

    const char *sppHome = getenv("SPP_HOME");
    if (sppHome && sppHome[0]) {
        snprintf(outPath, maxLen, "%s/lib/%s/se.config.toml", sppHome, modName);
        if (probeConfigFile(outPath)) return true;
        snprintf(outPath, maxLen, "%s/%s/se.config.toml", sppHome, modName);
        if (probeConfigFile(outPath)) return true;
    }

#ifdef _WIN32
    char exePath[768];
    DWORD exeLen = GetModuleFileNameA(NULL, exePath, sizeof(exePath) - 1);
    if (exeLen > 0 && exeLen < sizeof(exePath) - 1) {
        exePath[exeLen] = '\0';
        char exeDir[768];
        extractDirectory(exePath, exeDir, sizeof(exeDir));
        snprintf(outPath, maxLen, "%slib/%s/se.config.toml", exeDir, modName);
        if (probeConfigFile(outPath)) return true;
        snprintf(outPath, maxLen, "%s../lib/%s/se.config.toml", exeDir, modName);
        if (probeConfigFile(outPath)) return true;
        snprintf(outPath, maxLen, "%s../lib/sppc/%s/se.config.toml", exeDir, modName);
        if (probeConfigFile(outPath)) return true;
    }

    const char *localAppData = getenv("LOCALAPPDATA");
    if (localAppData && localAppData[0]) {
        snprintf(outPath, maxLen, "%s\\sppc\\lib\\%s\\se.config.toml", localAppData, modName);
        if (probeConfigFile(outPath)) return true;
    }

    const char *progFiles = getenv("ProgramFiles");
    if (progFiles && progFiles[0]) {
        snprintf(outPath, maxLen, "%s\\sppc\\lib\\%s\\se.config.toml", progFiles, modName);
        if (probeConfigFile(outPath)) return true;
    }

    snprintf(outPath, maxLen, "lib/%s/se.config.toml", modName);
    return false;
#else
#ifdef __linux__
    char exePath[768];
    ssize_t exeLen = readlink("/proc/self/exe", exePath, sizeof(exePath) - 1);
    if (exeLen > 0) {
        exePath[exeLen] = '\0';
        char exeDir[768];
        extractDirectory(exePath, exeDir, sizeof(exeDir));
        snprintf(outPath, maxLen, "%slib/%s/se.config.toml", exeDir, modName);
        if (probeConfigFile(outPath)) return true;
        snprintf(outPath, maxLen, "%s../lib/%s/se.config.toml", exeDir, modName);
        if (probeConfigFile(outPath)) return true;
        snprintf(outPath, maxLen, "%s../lib/sppc/%s/se.config.toml", exeDir, modName);
        if (probeConfigFile(outPath)) return true;
    }
#endif

    snprintf(outPath, maxLen, "/usr/lib/sppc/%s/se.config.toml", modName);
    if (probeConfigFile(outPath)) return true;

    snprintf(outPath, maxLen, "/usr/local/lib/sppc/%s/se.config.toml", modName);
    if (probeConfigFile(outPath)) return true;

    snprintf(outPath, maxLen, "/usr/local/lib/spp/lib/%s/se.config.toml", modName);
    if (probeConfigFile(outPath)) return true;

    snprintf(outPath, maxLen, "/usr/lib/spp/lib/%s/se.config.toml", modName);
    if (probeConfigFile(outPath)) return true;

    snprintf(outPath, maxLen, "/usr/lib/sppc/%s/se.config.toml", modName);
    return false;
#endif
}

static void freeImportedModules(ImportedModule *mods, int count) {
    for (int i = 0; i < count; i++) {
        free(mods[i].name);
        for (int f = 0; f < mods[i].funcCount; f++) free(mods[i].exportedFuncs[f]);
        free(mods[i].exportedFuncs);
        for (int v = 0; v < mods[i].varCount; v++) free(mods[i].exportedVars[v]);
        free(mods[i].exportedVars);
    }
    free(mods);
}

bool resolveImports(Stmt ***stmts, int *count, CompilerOptions *options, const char *source, const char *filePath) {
    Stmt **merged = NULL;
    int mergedCount = 0;

    ImportedModule *importedMods = NULL;
    int importedCount = 0;

    for (int i = 0; i < *count; i++) {
        Stmt *stmt = (*stmts)[i];
        if (stmt->type == StmtImport) {
            const char *modName = stmt->as.importModule.moduleName;
            if (!isSafeModuleIdent(modName)) {
                logMessage(LogLevelFatal, "invalid module name '%s'", modName ? modName : "");
                freeImportedModules(importedMods, importedCount);
                freeProgram(merged, mergedCount);
                return false;
            }

            bool alreadyImported = false;
            for (int m = 0; m < importedCount; m++) {
                if (strcmp(importedMods[m].name, modName) == 0) {
                    alreadyImported = true;
                    break;
                }
            }
            if (alreadyImported) continue;

            char configPath[1024];
            findModuleConfig(modName, options, configPath, sizeof(configPath));

            char *tomlText = readRegularFile(configPath, NULL);
            if (!tomlText) {
#ifdef _WIN32
                logMessage(LogLevelFatal, "cannot resolve module '%s' (not found in local lib/ or SPP_HOME)", modName);
#else
                logMessage(LogLevelFatal, "cannot resolve module '%s' (not found in local lib/ or /usr/lib/sppc/%s/)", modName, modName);
#endif
                freeImportedModules(importedMods, importedCount);
                freeProgram(merged, mergedCount);
                return false;
            }

            char modDir[1024];
            extractDirectory(configPath, modDir, sizeof(modDir));
            char headerFile[256], sourceFile[256];
            bool parsedCfg = parseSeConfig(tomlText, headerFile, sizeof(headerFile), sourceFile, sizeof(sourceFile));
            free(tomlText);

            if (!parsedCfg || !isSafeModuleFile(headerFile) || !isSafeModuleFile(sourceFile)) {
                logMessage(LogLevelFatal, "invalid module manifest paths for '%s'", modName);
                freeImportedModules(importedMods, importedCount);
                freeProgram(merged, mergedCount);
                return false;
            }

            char headerPath[1280], sourcePath[1280];
            int hWritten = snprintf(headerPath, sizeof(headerPath), "%s%s", modDir, headerFile);
            int sWritten = snprintf(sourcePath, sizeof(sourcePath), "%s%s", modDir, sourceFile);
            if (hWritten < 0 || (size_t)hWritten >= sizeof(headerPath) ||
                sWritten < 0 || (size_t)sWritten >= sizeof(sourcePath)) {
                logMessage(LogLevelFatal, "module path too long for '%s'", modName);
                freeImportedModules(importedMods, importedCount);
                freeProgram(merged, mergedCount);
                return false;
            }

            char *seText = readRegularFile(headerPath, NULL);
            char *srcText = readRegularFile(sourcePath, NULL);
            if (!seText || !srcText) {
                free(seText);
                free(srcText);
                logMessage(LogLevelFatal, "failed loading module files for '%s'", modName);
                freeImportedModules(importedMods, importedCount);
                freeProgram(merged, mergedCount);
                return false;
            }

            int seCount = 0, srcCount = 0;
            char *err = NULL;
            int eLine = 1, eCol = 1;
            TokenList seTokens = lex(seText);
            Stmt **seStmts = parseProgram(seTokens, &seCount, &err, &eLine, &eCol);
            freeTokenList(&seTokens);
            if (err) {
                printSourceSnippet(seText, headerPath, eLine, eCol, err);
                free(err);
                free(seText);
                free(srcText);
                freeImportedModules(importedMods, importedCount);
                freeProgram(merged, mergedCount);
                return false;
            }

            TokenList srcTokens = lex(srcText);
            Stmt **srcStmts = parseProgram(srcTokens, &srcCount, &err, &eLine, &eCol);
            freeTokenList(&srcTokens);
            if (err) {
                printSourceSnippet(srcText, sourcePath, eLine, eCol, err);
                free(err);
                freeProgram(seStmts, seCount);
                free(seText);
                free(srcText);
                freeImportedModules(importedMods, importedCount);
                freeProgram(merged, mergedCount);
                return false;
            }

            ImportedModule modEntry = { strdup(modName), NULL, 0, NULL, 0 };
            char **allModFuncs = NULL;
            int allFuncCount = 0;
            char **allModVars = NULL;
            int allVarCount = 0;

            for (int h = 0; h < seCount; h++) {
                if (seStmts[h]->type == StmtFunction) {
                    modEntry.exportedFuncs = realloc(modEntry.exportedFuncs, (size_t)(modEntry.funcCount + 1) * sizeof(char*));
                    modEntry.exportedFuncs[modEntry.funcCount++] = strdup(seStmts[h]->as.function.name);
                    freeStmt(seStmts[h]);
                } else if (seStmts[h]->type == StmtDeclaration) {
                    modEntry.exportedVars = realloc(modEntry.exportedVars, (size_t)(modEntry.varCount + 1) * sizeof(char*));
                    modEntry.exportedVars[modEntry.varCount++] = strdup(seStmts[h]->as.declaration.name);
                    freeStmt(seStmts[h]);
                } else if (seStmts[h]->type == StmtStructDeclaration) {
                    seStmts[h]->originFile = strdup(headerPath);
                    seStmts[h]->originSource = strdup(seText);
                    merged = realloc(merged, (size_t)(mergedCount + 1) * sizeof(Stmt*));
                    merged[mergedCount++] = seStmts[h];
                } else {
                    freeStmt(seStmts[h]);
                }
            }
            free(seStmts);

            for (int s = 0; s < srcCount; s++) {
                if (srcStmts[s]->type == StmtFunction) {
                    allModFuncs = realloc(allModFuncs, (size_t)(allFuncCount + 1) * sizeof(char*));
                    allModFuncs[allFuncCount++] = strdup(srcStmts[s]->as.function.name);
                } else if (srcStmts[s]->type == StmtDeclaration) {
                    allModVars = realloc(allModVars, (size_t)(allVarCount + 1) * sizeof(char*));
                    allModVars[allVarCount++] = strdup(srcStmts[s]->as.declaration.name);
                }
            }

            for (int s = 0; s < srcCount; s++) {
                mangleModuleInStmt(srcStmts[s], modName, allModFuncs, allFuncCount, allModVars, allVarCount);
                if (srcStmts[s]->type == StmtFunction) {
                    bool isExported = nameInList(srcStmts[s]->as.function.name, modEntry.exportedFuncs, modEntry.funcCount);
                    if (!isExported) srcStmts[s]->isPrivate = true;
                    char *mangled = formatMangledName(modName, srcStmts[s]->as.function.name);
                    free(srcStmts[s]->as.function.name);
                    srcStmts[s]->as.function.name = mangled;
                    srcStmts[s]->modulePrefix = strdup(modName);
                } else if (srcStmts[s]->type == StmtDeclaration) {
                    bool isExported = nameInList(srcStmts[s]->as.declaration.name, modEntry.exportedVars, modEntry.varCount);
                    if (!isExported) srcStmts[s]->isPrivate = true;
                    char *mangled = formatMangledName(modName, srcStmts[s]->as.declaration.name);
                    free(srcStmts[s]->as.declaration.name);
                    srcStmts[s]->as.declaration.name = mangled;
                    srcStmts[s]->modulePrefix = strdup(modName);
                }
                srcStmts[s]->originFile = strdup(sourcePath);
                srcStmts[s]->originSource = strdup(srcText);
                merged = realloc(merged, (size_t)(mergedCount + 1) * sizeof(Stmt*));
                merged[mergedCount++] = srcStmts[s];
            }
            free(srcStmts);

            for (int f = 0; f < allFuncCount; f++) free(allModFuncs[f]);
            free(allModFuncs);
            for (int v = 0; v < allVarCount; v++) free(allModVars[v]);
            free(allModVars);

            importedMods = realloc(importedMods, (size_t)(importedCount + 1) * sizeof(ImportedModule));
            importedMods[importedCount++] = modEntry;
            free(seText);
            free(srcText);
        }
    }

    for (int i = 0; i < *count; i++) {
        if ((*stmts)[i]->type != StmtImport) {
            if (!rewriteNamespacedStmt((*stmts)[i], importedMods, importedCount, source, filePath)) {
                freeImportedModules(importedMods, importedCount);
                for (int rem = i; rem < *count; rem++) freeStmt((*stmts)[rem]);
                free(*stmts);
                *stmts = merged;
                *count = mergedCount;
                return false;
            }
            (*stmts)[i]->originFile = strdup(filePath);
            (*stmts)[i]->originSource = strdup(source);
            merged = realloc(merged, (size_t)(mergedCount + 1) * sizeof(Stmt*));
            merged[mergedCount++] = (*stmts)[i];
        } else {
            freeStmt((*stmts)[i]);
        }
    }

    freeImportedModules(importedMods, importedCount);
    free(*stmts);
    *stmts = merged;
    *count = mergedCount;
    return true;
}

static bool isForeignRestrictedCall(const char *callee) {
    return strcmp(callee, "openfs") == 0 ||
           strcmp(callee, "sppMod_stdprocess_exec") == 0 ||
           strcmp(callee, "sppMod_stdprocess_execCapture") == 0 ||
           strcmp(callee, "sppMod_stdprocess_spawn") == 0 ||
           strcmp(callee, "sppMod_stdprocess_execWithEnv") == 0;
}

static TokenType inferExpressionType(SemanticContext *context, ScopeTable *scope, Node *node) {
    if (!node) return TokenUndef;
    switch (node->type) {
        case NodeLiteral:
            if (node->as.literal.kind == TokenIntLit) return TokenInt;
            if (node->as.literal.kind == TokenFloatLit) return TokenFloat;
            if (node->as.literal.kind == TokenStrLit || node->as.literal.kind == TokenRawStrLit) return TokenStr;
            if (node->as.literal.kind == TokenBool) return TokenBool;
            if (node->as.literal.kind == TokenNil) return TokenNil;
            return TokenUndef;
        case NodeArray:
            return TokenArray;
        case NodeVariable: {
            uint64_t targetHash = sppHashString(node->as.variable.name);
            for (int i = scope->count - 1; i >= 0; i--) {
                if (scope->variables[i].nameHash == targetHash &&
                    strcmp(scope->variables[i].name, node->as.variable.name) == 0) {
                    return scope->variables[i].varType;
                }
            }
            for (int i = 0; i < context->globalCount; i++) {
                if (strcmp(context->globals[i], node->as.variable.name) == 0) {
                    return context->globalTypes[i];
                }
            }
            return TokenUndef;
        }
        case NodeUnary:
            if (node->as.unary.opCode == TokenNot) return TokenBool;
            if (node->as.unary.opCode == TokenBitNot) return TokenInt;
            return inferExpressionType(context, scope, node->as.unary.operand);
        case NodeBinary: {
            TokenType op = node->as.binary.opCode;
            if (op == TokenEq || op == TokenNeq || op == TokenLt || op == TokenGt ||
                op == TokenLte || op == TokenGte || op == TokenAnd || op == TokenOr) {
                return TokenBool;
            }
            if (op == TokenBitAnd || op == TokenBitOr || op == TokenBitXor || op == TokenShl || op == TokenShr) {
                return TokenInt;
            }
            TokenType lt = inferExpressionType(context, scope, node->as.binary.left);
            TokenType rt = inferExpressionType(context, scope, node->as.binary.right);
            if (op == TokenPlus && (lt == TokenStr || rt == TokenStr)) return TokenStr;
            if (op == TokenSlash && (lt == TokenInt || lt == TokenFloat) && (rt == TokenInt || rt == TokenFloat)) return TokenFloat;
            if (lt == TokenFloat || rt == TokenFloat) return TokenFloat;
            if (lt == TokenInt && rt == TokenInt) return TokenInt;
            return TokenUndef;
        }
        case NodeCall: {
            uint64_t targetHash = sppHashString(node->as.call.callee);
            for (int i = 0; i < context->functionCount; i++) {
                if (context->functions[i].nameHash == targetHash &&
                    strcmp(context->functions[i].name, node->as.call.callee) == 0) {
                    return context->functions[i].returnType;
                }
            }
            return TokenUndef;
        }
        default:
            return TokenUndef;
    }
}

static void validateExpression(SemanticContext *context, ScopeTable *scope, Node *node, bool isWriteTarget) {
    if (!node) return;
    switch (node->type) {
        case NodeRawC:
            if (node->as.rawC.isDeprecatedStdc) {
                fprintf(stderr, "deprecation warning: method stdc:RunC() is deprecated and will be removed in SDK version 2 (%s:%d:%d)\n",
                        context->filePath, node->line, node->column);
            }
            if (!context->allowForeign) {
                logMessage(LogLevelWarn, "skipping '%s' at %s:%d:%d (pass '--allow-foreign' to enable)",
                           node->as.rawC.isDeprecatedStdc ? "stdc:RunC" : "runC",
                           context->filePath, node->line, node->column);
                node->as.rawC.skipped = true;
            }
            break;
        case NodeRawAsm:
            if (!context->allowForeign) {
                logMessage(LogLevelWarn, "skipping 'runAsm' at %s:%d:%d (pass '--allow-foreign' to enable)",
                           context->filePath, node->line, node->column);
                node->as.rawAsm.skipped = true;
            }
            break;
        case NodeVariable: {
            uint64_t targetHash = sppHashString(node->as.variable.name);
            bool found = false;
            for (int i = scope->count - 1; i >= 0; i--) {
                if (scope->variables[i].nameHash == targetHash &&
                    strcmp(scope->variables[i].name, node->as.variable.name) == 0) {
                    if (!isWriteTarget) scope->variables[i].isRead = true;
                    found = true;
                    break;
                }
            }
            if (!found) {
                for (int i = 0; i < context->globalCount; i++) {
                    if (strcmp(context->globals[i], node->as.variable.name) == 0) {
                        found = true;
                        break;
                    }
                }
            }
            if (!found) {
                char message[256];
                snprintf(message, sizeof(message), "variable '%s' is used before declaration in this scope", node->as.variable.name);
                printSourceSnippet(context->source, context->filePath, node->line, node->column, message);
                context->errorCount++;
            }
            break;
        }
        case NodeCall: {
            if (!context->allowForeign && isForeignRestrictedCall(node->as.call.callee)) {
                printSourceSnippet(context->source, context->filePath, node->line, node->column,
                    "system process execution requires '--allow-foreign' compiler flag");
                context->errorCount++;
            }
            uint64_t targetHash = sppHashString(node->as.call.callee);
            for (int i = 0; i < context->functionCount; i++) {
                if (context->functions[i].nameHash == targetHash &&
                    strcmp(context->functions[i].name, node->as.call.callee) == 0) {
                    FunctionSignature *sig = &context->functions[i];
                    if (node->as.call.argCount > sig->arity) {
                        char message[256];
                        snprintf(message, sizeof(message), "function '%s' accepts at most %d arguments, but got %d",
                                 node->as.call.callee, sig->arity, node->as.call.argCount);
                        printSourceSnippet(context->source, context->filePath, node->line, node->column, message);
                        if (sig->defSource && sig->defFile) {
                            char noteMsg[256];
                            snprintf(noteMsg, sizeof(noteMsg), "function '%s' declared here", sig->name);
                            printDiagnosticNote(sig->defSource, sig->defFile, sig->defLine, sig->defColumn, noteMsg);
                        }
                        context->errorCount++;
                    } else {
                        int posIdx = 0;
                        for (int a = 0; a < node->as.call.argCount; a++) {
                            int targetParam = -1;
                            if (node->as.call.argNames[a]) {
                                for (int p = 0; p < sig->arity; p++) {
                                    if (strcmp(sig->paramNames[p], node->as.call.argNames[a]) == 0) {
                                        targetParam = p;
                                        break;
                                    }
                                }
                                if (targetParam < 0) {
                                    char message[256];
                                    snprintf(message, sizeof(message), "unknown parameter '%s' in call to '%s'",
                                             node->as.call.argNames[a], sig->name);
                                    printSourceSnippet(context->source, context->filePath, node->line, node->column, message);
                                    if (sig->defSource && sig->defFile) {
                                        char noteMsg[256];
                                        snprintf(noteMsg, sizeof(noteMsg), "function '%s' declared here", sig->name);
                                        printDiagnosticNote(sig->defSource, sig->defFile, sig->defLine, sig->defColumn, noteMsg);
                                    }
                                    context->errorCount++;
                                }
                            } else {
                                targetParam = posIdx++;
                            }

                            if (targetParam >= 0 && targetParam < sig->arity && sig->paramTypes) {
                                TokenType expectedType = sig->paramTypes[targetParam];
                                TokenType actualType = inferExpressionType(context, scope, node->as.call.args[a]);
                                if (!isTypeCompatible(expectedType, actualType)) {
                                    char message[256];
                                    snprintf(message, sizeof(message), "argument %d type mismatch in call to '%s': expected %s, got %s",
                                             a + 1, sig->name, typeTokenName(expectedType), typeTokenName(actualType));
                                    printSourceSnippet(context->source, context->filePath, node->as.call.args[a]->line,
                                                       node->as.call.args[a]->column, message);
                                    if (sig->defSource && sig->defFile) {
                                        char noteMsg[256];
                                        snprintf(noteMsg, sizeof(noteMsg), "function '%s' declared here", sig->name);
                                        printDiagnosticNote(sig->defSource, sig->defFile, sig->defLine, sig->defColumn, noteMsg);
                                    }
                                    context->errorCount++;
                                }
                            }
                        }
                    }
                    break;
                }
            }
            for (int i = 0; i < node->as.call.argCount; i++) {
                validateExpression(context, scope, node->as.call.args[i], false);
            }
            break;
        }
        case NodeBinary: {
            bool leftIsWrite = (node->as.binary.opCode == TokenAssign);
            validateExpression(context, scope, node->as.binary.left, leftIsWrite);
            validateExpression(context, scope, node->as.binary.right, false);

            TokenType op = node->as.binary.opCode;
            if (op == TokenAssign && node->as.binary.left->type == NodeVariable) {
                TokenType lhsType = inferExpressionType(context, scope, node->as.binary.left);
                TokenType rhsType = inferExpressionType(context, scope, node->as.binary.right);
                if (!isTypeCompatible(lhsType, rhsType)) {
                    char message[256];
                    snprintf(message, sizeof(message), "type mismatch in assignment to '%s': expected %s, got %s",
                             node->as.binary.left->as.variable.name, typeTokenName(lhsType), typeTokenName(rhsType));
                    printSourceSnippet(context->source, context->filePath, node->line, node->column, message);
                    context->errorCount++;
                }
            } else if (op == TokenBitAnd || op == TokenBitOr || op == TokenBitXor || op == TokenShl || op == TokenShr) {
                TokenType lt = inferExpressionType(context, scope, node->as.binary.left);
                TokenType rt = inferExpressionType(context, scope, node->as.binary.right);
                if ((lt != TokenUndef && lt != TokenVar && lt != TokenInt) ||
                    (rt != TokenUndef && rt != TokenVar && rt != TokenInt)) {
                    printSourceSnippet(context->source, context->filePath, node->line, node->column,
                        "bitwise operator requires integer operands");
                    context->errorCount++;
                }
            }
            break;
        }
        case NodeUnary:
            validateExpression(context, scope, node->as.unary.operand, false);
            break;
        case NodePostfix:
            validateExpression(context, scope, node->as.postfix.operand, false);
            break;
        case NodeMethod:
            validateExpression(context, scope, node->as.method.object, false);
            for (int i = 0; i < node->as.method.argCount; i++) {
                validateExpression(context, scope, node->as.method.args[i], false);
            }
            break;
        case NodeMemberAccess:
            validateExpression(context, scope, node->as.memberAccess.object, false);
            break;
        case NodeArray:
            for (int i = 0; i < node->as.array.count; i++) {
                validateExpression(context, scope, node->as.array.elements[i], false);
            }
            break;
        case NodeRange:
            validateExpression(context, scope, node->as.range.start, false);
            validateExpression(context, scope, node->as.range.end, false);
            break;
        case NodeIndex:
            validateExpression(context, scope, node->as.index.object, false);
            validateExpression(context, scope, node->as.index.index, false);
            break;
        case NodeLiteral:
        default:
            break;
    }
}

static void validateStatement(SemanticContext *context, ScopeTable *scope, Stmt *stmt) {
    if (!stmt) return;
    switch (stmt->type) {
        case StmtDeclaration: {
            for (int i = 0; i < context->globalCount; i++) {
                if (strcmp(context->globals[i], stmt->as.declaration.name) == 0) {
                    logMessage(LogLevelWarn, "local variable '%s' at %s:%d:%d shadows global declaration",
                               stmt->as.declaration.name, context->filePath, stmt->line, stmt->column);
                    break;
                }
            }
            scope->variables = realloc(scope->variables, (size_t)(scope->count + 1) * sizeof(ScopeVar));
            scope->variables[scope->count].name = strdup(stmt->as.declaration.name);
            scope->variables[scope->count].nameHash = sppHashString(stmt->as.declaration.name);
            scope->variables[scope->count].varType = stmt->as.declaration.varType;
            scope->variables[scope->count].isRead = false;
            scope->variables[scope->count].isParam = false;
            scope->variables[scope->count].line = stmt->line;
            scope->variables[scope->count].column = stmt->column;
            scope->count++;

            if (stmt->as.declaration.init) {
                validateExpression(context, scope, stmt->as.declaration.init, false);
                TokenType expected = stmt->as.declaration.varType;
                TokenType actual = inferExpressionType(context, scope, stmt->as.declaration.init);
                if (!isTypeCompatible(expected, actual)) {
                    char message[256];
                    snprintf(message, sizeof(message), "type mismatch in declaration of '%s': expected %s, got %s",
                             stmt->as.declaration.name, typeTokenName(expected), typeTokenName(actual));
                    printSourceSnippet(context->source, context->filePath, stmt->line, stmt->column, message);
                    context->errorCount++;
                }
            }
            break;
        }
        case StmtGlobal:
            scope->variables = realloc(scope->variables, (size_t)(scope->count + 1) * sizeof(ScopeVar));
            scope->variables[scope->count].name = strdup(stmt->as.globalDecl.name);
            scope->variables[scope->count].nameHash = sppHashString(stmt->as.globalDecl.name);
            scope->variables[scope->count].varType = TokenUndef;
            scope->variables[scope->count].isRead = true;
            scope->variables[scope->count].isParam = false;
            scope->variables[scope->count].line = stmt->line;
            scope->variables[scope->count].column = stmt->column;
            scope->count++;
            break;
        case StmtOverwrite: {
            validateExpression(context, scope, stmt->as.overwrite.value, false);
            TokenType actualType = inferExpressionType(context, scope, stmt->as.overwrite.value);
            uint64_t targetHash = sppHashString(stmt->as.overwrite.name);
            if (stmt->as.overwrite.forcedType != TokenUndef) {
                for (int i = scope->count - 1; i >= 0; i--) {
                    if (scope->variables[i].nameHash == targetHash &&
                        strcmp(scope->variables[i].name, stmt->as.overwrite.name) == 0) {
                        scope->variables[i].varType = stmt->as.overwrite.forcedType;
                        break;
                    }
                }
                for (int i = 0; i < context->globalCount; i++) {
                    if (strcmp(context->globals[i], stmt->as.overwrite.name) == 0) {
                        context->globalTypes[i] = stmt->as.overwrite.forcedType;
                        break;
                    }
                }
            } else {
                for (int i = scope->count - 1; i >= 0; i--) {
                    if (scope->variables[i].nameHash == targetHash &&
                        strcmp(scope->variables[i].name, stmt->as.overwrite.name) == 0) {
                        if (!isTypeCompatible(scope->variables[i].varType, actualType)) {
                            char message[256];
                            snprintf(message, sizeof(message), "type mismatch in overwrite of '%s': expected %s, got %s (use '&& type : ...' to convert)",
                                     stmt->as.overwrite.name, typeTokenName(scope->variables[i].varType), typeTokenName(actualType));
                            printSourceSnippet(context->source, context->filePath, stmt->line, stmt->column, message);
                            context->errorCount++;
                        }
                        break;
                    }
                }
            }
            break;
        }
        case StmtExpression:
            validateExpression(context, scope, stmt->as.expression.expr, false);
            break;
        case StmtConditional:
            validateExpression(context, scope, stmt->as.conditional.cond, false);
            validateStatement(context, scope, stmt->as.conditional.thenBranch);
            if (stmt->as.conditional.elseBranch) {
                validateStatement(context, scope, stmt->as.conditional.elseBranch);
            }
            break;
        case StmtWhile:
            if (stmt->as.whileLoop.init) validateStatement(context, scope, stmt->as.whileLoop.init);
            validateExpression(context, scope, stmt->as.whileLoop.cond, false);
            validateStatement(context, scope, stmt->as.whileLoop.body);
            break;
        case StmtFor:
            if (stmt->as.forLoop.init) validateStatement(context, scope, stmt->as.forLoop.init);
            if (stmt->as.forLoop.cond) validateExpression(context, scope, stmt->as.forLoop.cond, false);
            if (stmt->as.forLoop.step) validateExpression(context, scope, stmt->as.forLoop.step, false);
            validateStatement(context, scope, stmt->as.forLoop.body);
            break;
        case StmtReturn:
            if (stmt->as.returnStmt.value) {
                validateExpression(context, scope, stmt->as.returnStmt.value, false);
                if (context->currentReturnType != TokenUndef && context->currentReturnType != TokenVar) {
                    TokenType actual = inferExpressionType(context, scope, stmt->as.returnStmt.value);
                    if (!isTypeCompatible(context->currentReturnType, actual)) {
                        char message[256];
                        snprintf(message, sizeof(message), "return type mismatch: expected %s, got %s",
                                 typeTokenName(context->currentReturnType), typeTokenName(actual));
                        printSourceSnippet(context->source, context->filePath, stmt->line, stmt->column, message);
                        context->errorCount++;
                    }
                }
            }
            break;
        case StmtScope: {
            bool terminated = false;
            int validCount = 0;
            for (int i = 0; i < stmt->as.scope.count; i++) {
                Stmt *inner = stmt->as.scope.body[i];
                if (terminated) {
                    logMessage(LogLevelWarn, "pruning unreachable statement at %s:%d:%d",
                               context->filePath, inner->line, inner->column);
                    freeStmt(inner);
                    continue;
                }
                validateStatement(context, scope, inner);
                stmt->as.scope.body[validCount++] = inner;
                if (inner->type == StmtReturn || inner->type == StmtExit ||
                    inner->type == StmtSabotage || inner->type == StmtBreak || inner->type == StmtContinue) {
                    terminated = true;
                }
            }
            stmt->as.scope.count = validCount;
            break;
        }
        case StmtAttempt:
            validateStatement(context, scope, stmt->as.attempt.tryBlock);
            validateStatement(context, scope, stmt->as.attempt.catchBlock);
            break;
        case StmtSabotage:
            validateExpression(context, scope, stmt->as.sabotage.errorExpr, false);
            break;
        case StmtExit:
            if (stmt->as.exitStmt.codeExpr) validateExpression(context, scope, stmt->as.exitStmt.codeExpr, false);
            break;
        default: break;
    }
}

bool validateProgram(Stmt **stmts, int count, const char *source, const char *filePath, bool allowForeign) {
    SemanticContext context = { NULL, 0, NULL, NULL, 0, TokenUndef, source, filePath, allowForeign, 0 };

    bool hasMain = false;
    for (int i = 0; i < count; i++) {
        if (stmts[i]->type == StmtDeclaration) {
            context.globals = realloc(context.globals, (size_t)(context.globalCount + 1) * sizeof(char*));
            context.globalTypes = realloc(context.globalTypes, (size_t)(context.globalCount + 1) * sizeof(TokenType));
            context.globals[context.globalCount] = strdup(stmts[i]->as.declaration.name);
            context.globalTypes[context.globalCount] = stmts[i]->as.declaration.varType;
            context.globalCount++;
        } else if (stmts[i]->type == StmtFunction && stmts[i]->as.function.body != NULL) {
            if (strcmp(stmts[i]->as.function.name, "Main") == 0) {
                hasMain = true;
                if (stmts[i]->as.function.paramCount != 0) {
                    printSourceSnippet(source, filePath, stmts[i]->line, stmts[i]->column, "'Main' entry point cannot accept parameters");
                    context.errorCount++;
                }
            }
            context.functions = realloc(context.functions, (size_t)(context.functionCount + 1) * sizeof(FunctionSignature));
            context.functions[context.functionCount].name = strdup(stmts[i]->as.function.name);
            context.functions[context.functionCount].nameHash = sppHashString(stmts[i]->as.function.name);
            context.functions[context.functionCount].paramNames = stmts[i]->as.function.paramNames;
            context.functions[context.functionCount].paramTypes = stmts[i]->as.function.paramTypes;
            context.functions[context.functionCount].paramDefaults = stmts[i]->as.function.paramDefaults;
            context.functions[context.functionCount].returnType = stmts[i]->as.function.returnType;
            context.functions[context.functionCount].arity = stmts[i]->as.function.paramCount;
            context.functions[context.functionCount].defLine = stmts[i]->line;
            context.functions[context.functionCount].defColumn = stmts[i]->column;
            context.functions[context.functionCount].defFile = stmts[i]->originFile;
            context.functions[context.functionCount].defSource = stmts[i]->originSource;
            context.functionCount++;
        }
    }

    if (!hasMain) {
        logMessage(LogLevelFatal, "entry point missing: program requires 'declare function Main()'");
        return false;
    }

    for (int i = 0; i < count; i++) {
        if (stmts[i]->type == StmtFunction && !stmts[i]->modulePrefix && stmts[i]->as.function.body != NULL) {
            context.currentReturnType = stmts[i]->as.function.returnType;
            ScopeTable scope = { NULL, 0 };
            for (int p = 0; p < stmts[i]->as.function.paramCount; p++) {
                scope.variables = realloc(scope.variables, (size_t)(scope.count + 1) * sizeof(ScopeVar));
                scope.variables[scope.count].name = strdup(stmts[i]->as.function.paramNames[p]);
                scope.variables[scope.count].nameHash = sppHashString(stmts[i]->as.function.paramNames[p]);
                scope.variables[scope.count].varType = stmts[i]->as.function.paramTypes[p];
                scope.variables[scope.count].isRead = true;
                scope.variables[scope.count].isParam = true;
                scope.variables[scope.count].line = stmts[i]->line;
                scope.variables[scope.count].column = stmts[i]->column;
                scope.count++;
            }
            validateStatement(&context, &scope, stmts[i]->as.function.body);
            for (int v = 0; v < scope.count; v++) {
                if (!scope.variables[v].isParam && !scope.variables[v].isRead) {
                    logMessage(LogLevelWarn, "unused local variable '%s' at %s:%d:%d",
                               scope.variables[v].name, filePath, scope.variables[v].line, scope.variables[v].column);
                }
                free(scope.variables[v].name);
            }
            free(scope.variables);
        }
    }

    for (int i = 0; i < context.functionCount; i++) free(context.functions[i].name);
    free(context.functions);
    for (int i = 0; i < context.globalCount; i++) free(context.globals[i]);
    free(context.globals);
    free(context.globalTypes);

    return context.errorCount == 0;
}

static void markReachableInNode(Node *node, Stmt **stmts, int count, bool *changed) {
    if (!node) return;
    switch (node->type) {
        case NodeCall:
            for (int i = 0; i < count; i++) {
                if ((stmts[i]->type == StmtFunction && strcmp(stmts[i]->as.function.name, node->as.call.callee) == 0) ||
                    (stmts[i]->type == StmtStructDeclaration && strcmp(stmts[i]->as.structDecl.name, node->as.call.callee) == 0)) {
                    if (!stmts[i]->isReachable) {
                        stmts[i]->isReachable = true;
                        *changed = true;
                    }
                }
            }
            for (int i = 0; i < node->as.call.argCount; i++) {
                markReachableInNode(node->as.call.args[i], stmts, count, changed);
            }
            break;
        case NodeVariable:
            for (int i = 0; i < count; i++) {
                if (stmts[i]->type == StmtDeclaration && strcmp(stmts[i]->as.declaration.name, node->as.variable.name) == 0) {
                    if (!stmts[i]->isReachable) {
                        stmts[i]->isReachable = true;
                        *changed = true;
                    }
                }
            }
            break;
        case NodeBinary:
            markReachableInNode(node->as.binary.left, stmts, count, changed);
            markReachableInNode(node->as.binary.right, stmts, count, changed);
            break;
        case NodeUnary:
            markReachableInNode(node->as.unary.operand, stmts, count, changed);
            break;
        case NodePostfix:
            markReachableInNode(node->as.postfix.operand, stmts, count, changed);
            break;
        case NodeMethod:
            markReachableInNode(node->as.method.object, stmts, count, changed);
            for (int i = 0; i < node->as.method.argCount; i++) {
                markReachableInNode(node->as.method.args[i], stmts, count, changed);
            }
            break;
        case NodeMemberAccess:
            markReachableInNode(node->as.memberAccess.object, stmts, count, changed);
            break;
        case NodeArray:
            for (int i = 0; i < node->as.array.count; i++) {
                markReachableInNode(node->as.array.elements[i], stmts, count, changed);
            }
            break;
        case NodeRange:
            markReachableInNode(node->as.range.start, stmts, count, changed);
            markReachableInNode(node->as.range.end, stmts, count, changed);
            break;
        case NodeIndex:
            markReachableInNode(node->as.index.object, stmts, count, changed);
            markReachableInNode(node->as.index.index, stmts, count, changed);
            break;
        default: break;
    }
}

static void markReachableInStmt(Stmt *stmt, Stmt **stmts, int count, bool *changed) {
    if (!stmt) return;
    switch (stmt->type) {
        case StmtDeclaration:
            markReachableInNode(stmt->as.declaration.init, stmts, count, changed);
            break;
        case StmtOverwrite:
            markReachableInNode(stmt->as.overwrite.value, stmts, count, changed);
            break;
        case StmtExpression:
            markReachableInNode(stmt->as.expression.expr, stmts, count, changed);
            break;
        case StmtReturn:
            markReachableInNode(stmt->as.returnStmt.value, stmts, count, changed);
            break;
        case StmtConditional:
            markReachableInNode(stmt->as.conditional.cond, stmts, count, changed);
            markReachableInStmt(stmt->as.conditional.thenBranch, stmts, count, changed);
            markReachableInStmt(stmt->as.conditional.elseBranch, stmts, count, changed);
            break;
        case StmtWhile:
            markReachableInStmt(stmt->as.whileLoop.init, stmts, count, changed);
            markReachableInNode(stmt->as.whileLoop.cond, stmts, count, changed);
            markReachableInStmt(stmt->as.whileLoop.body, stmts, count, changed);
            break;
        case StmtFor:
            markReachableInStmt(stmt->as.forLoop.init, stmts, count, changed);
            markReachableInNode(stmt->as.forLoop.cond, stmts, count, changed);
            markReachableInNode(stmt->as.forLoop.step, stmts, count, changed);
            markReachableInStmt(stmt->as.forLoop.body, stmts, count, changed);
            break;
        case StmtScope:
            for (int i = 0; i < stmt->as.scope.count; i++) {
                markReachableInStmt(stmt->as.scope.body[i], stmts, count, changed);
            }
            break;
        case StmtFunction:
            for (int p = 0; p < stmt->as.function.paramCount; p++) {
                markReachableInNode(stmt->as.function.paramDefaults[p], stmts, count, changed);
            }
            markReachableInStmt(stmt->as.function.body, stmts, count, changed);
            break;
        case StmtAttempt:
            markReachableInStmt(stmt->as.attempt.tryBlock, stmts, count, changed);
            markReachableInStmt(stmt->as.attempt.catchBlock, stmts, count, changed);
            break;
        case StmtSabotage:
            markReachableInNode(stmt->as.sabotage.errorExpr, stmts, count, changed);
            break;
        case StmtExit:
            markReachableInNode(stmt->as.exitStmt.codeExpr, stmts, count, changed);
            break;
        default: break;
    }
}

void eliminateDeadCode(Stmt ***stmts, int *count) {
    for (int i = 0; i < *count; i++) {
        (*stmts)[i]->isReachable = false;
        if ((*stmts)[i]->type == StmtFunction && strcmp((*stmts)[i]->as.function.name, "Main") == 0) {
            (*stmts)[i]->isReachable = true;
        }
    }

    bool changed = true;
    while (changed) {
        changed = false;
        for (int i = 0; i < *count; i++) {
            if ((*stmts)[i]->isReachable) {
                markReachableInStmt((*stmts)[i], *stmts, *count, &changed);
            }
        }
    }

    Stmt **kept = NULL;
    int keptCount = 0;
    int removedCount = 0;

    for (int i = 0; i < *count; i++) {
        Stmt *stmt = (*stmts)[i];
        if (stmt->isReachable || stmt->type == StmtUsing) {
            kept = realloc(kept, (size_t)(keptCount + 1) * sizeof(Stmt*));
            kept[keptCount++] = stmt;
        } else {
            freeStmt(stmt);
            removedCount++;
        }
    }

    if (removedCount > 0) {
        logMessage(LogLevelDebug, "dead code elimination removed %d unused top-level symbols", removedCount);
    }

    free(*stmts);
    *stmts = kept;
    *count = keptCount;
}