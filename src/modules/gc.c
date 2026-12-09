/*
(C) 2026 github.com/fds-studio @ FDS
This program is licensed under AGPLv3 terms
SPDX-License-Identifier: AGPL-3.0-only
*/

#include "sppc.h"

static void freeNode(Node *node) {
    if (!node) return;
    switch (node->type) {
        case NodeLiteral:
            free(node->as.literal.value);
            break;
        case NodeVariable:
            free(node->as.variable.name);
            break;
        case NodeUnary:
            freeNode(node->as.unary.operand);
            break;
        case NodeBinary:
            freeNode(node->as.binary.left);
            freeNode(node->as.binary.right);
            break;
        case NodePostfix:
            freeNode(node->as.postfix.operand);
            break;
        case NodeCall:
            free(node->as.call.callee);
            for (int i = 0; i < node->as.call.argCount; i++) {
                freeNode(node->as.call.args[i]);
                free(node->as.call.argNames[i]);
            }
            free(node->as.call.args);
            free(node->as.call.argNames);
            break;
        case NodeMethod:
            freeNode(node->as.method.object);
            free(node->as.method.method);
            for (int i = 0; i < node->as.method.argCount; i++) {
                freeNode(node->as.method.args[i]);
            }
            free(node->as.method.args);
            break;
        case NodeArray:
            for (int i = 0; i < node->as.array.count; i++) {
                freeNode(node->as.array.elements[i]);
            }
            free(node->as.array.elements);
            break;
        case NodeRange:
            freeNode(node->as.range.start);
            freeNode(node->as.range.end);
            break;
        case NodeIndex:
            freeNode(node->as.index.object);
            freeNode(node->as.index.index);
            break;
        case NodeMemberAccess:
            freeNode(node->as.memberAccess.object);
            free(node->as.memberAccess.field);
            break;
        case NodeRawC:
            free(node->as.rawC.code);
            break;
        case NodeRawAsm:
            free(node->as.rawAsm.code);
            break;
    }
    free(node);
}

void freeStmt(Stmt *stmt) {
    if (!stmt) return;
    free(stmt->modulePrefix);
    free(stmt->originFile);
    free(stmt->originSource);
    switch (stmt->type) {
        case StmtDeclaration:
            free(stmt->as.declaration.name);
            freeNode(stmt->as.declaration.init);
            break;
        case StmtStructDeclaration:
            free(stmt->as.structDecl.name);
            for (int i = 0; i < stmt->as.structDecl.fieldCount; i++) {
                free(stmt->as.structDecl.fieldNames[i]);
            }
            free(stmt->as.structDecl.fieldNames);
            free(stmt->as.structDecl.fieldTypes);
            break;
        case StmtOverwrite:
            free(stmt->as.overwrite.name);
            freeNode(stmt->as.overwrite.value);
            break;
        case StmtGlobal:
            free(stmt->as.globalDecl.name);
            break;
        case StmtExpression:
            freeNode(stmt->as.expression.expr);
            break;
        case StmtConditional:
            freeNode(stmt->as.conditional.cond);
            freeStmt(stmt->as.conditional.thenBranch);
            freeStmt(stmt->as.conditional.elseBranch);
            break;
        case StmtWhile:
            freeStmt(stmt->as.whileLoop.init);
            freeNode(stmt->as.whileLoop.cond);
            freeStmt(stmt->as.whileLoop.body);
            break;
        case StmtFor:
            freeStmt(stmt->as.forLoop.init);
            freeNode(stmt->as.forLoop.cond);
            freeNode(stmt->as.forLoop.step);
            freeStmt(stmt->as.forLoop.body);
            break;
        case StmtReturn:
            freeNode(stmt->as.returnStmt.value);
            break;
        case StmtScope:
            for (int i = 0; i < stmt->as.scope.count; i++) {
                freeStmt(stmt->as.scope.body[i]);
            }
            free(stmt->as.scope.body);
            break;
        case StmtFunction:
            free(stmt->as.function.name);
            for (int i = 0; i < stmt->as.function.paramCount; i++) {
                free(stmt->as.function.paramNames[i]);
                freeNode(stmt->as.function.paramDefaults[i]);
            }
            free(stmt->as.function.paramNames);
            free(stmt->as.function.paramTypes);
            free(stmt->as.function.paramDefaults);
            freeStmt(stmt->as.function.body);
            break;
        case StmtAttempt:
            freeStmt(stmt->as.attempt.tryBlock);
            freeStmt(stmt->as.attempt.catchBlock);
            break;
        case StmtSabotage:
            freeNode(stmt->as.sabotage.errorExpr);
            break;
        case StmtExit:
            freeNode(stmt->as.exitStmt.codeExpr);
            break;
        case StmtUsing:
            free(stmt->as.usingPackage.packageName);
            break;
        case StmtImport:
            free(stmt->as.importModule.moduleName);
            break;
        case StmtBreak:
        case StmtContinue:
            break;
    }
    free(stmt);
}

void freeTokenList(TokenList *list) {
    if (!list) return;
    for (int i = 0; i < list->count; i++) {
        free(list->tokens[i].text);
    }
    free(list->tokens);
    list->tokens = NULL;
    list->count = 0;
}

void freeProgram(Stmt **stmts, int count) {
    if (!stmts) return;
    for (int i = 0; i < count; i++) {
        freeStmt(stmts[i]);
    }
    free(stmts);
}

static const char *gcRuntimeTemplate =
"typedef enum { GcStrObj, GcArrObj, GcStructObj } GcObjType;\n"
"typedef struct GcObject {\n"
"    GcObjType objType;\n"
"    uint8_t generation;\n"
"    uint8_t age;\n"
"    bool marked;\n"
"    bool remembered;\n"
"    struct GcObject *next;\n"
"} GcObject;\n"
"\n"
"static GcObject *gcNurseryHead = NULL;\n"
"static int gcNurseryCount = 0;\n"
"static int gcNurseryThreshold = 256;\n"
"\n"
"static GcObject *gcOldHead = NULL;\n"
"static int gcOldCount = 0;\n"
"static int gcOldThreshold = 2048;\n"
"\n"
"static SppValue **gcRoots = NULL;\n"
"static int gcRootCount = 0;\n"
"static int gcRootCapacity = 0;\n"
"static SppValue **gcGlobals = NULL;\n"
"static int gcGlobalCount = 0;\n"
"static int gcGlobalCapacity = 0;\n"
"static GcObject **gcRemembered = NULL;\n"
"static int gcRememberedCount = 0;\n"
"static int gcRememberedCapacity = 0;\n"
"\n"
"static void sppGcMarkValue(SppValue v, bool minorOnly);\n"
"static void sppGcCollectMinor(void);\n"
"static void sppGcCollectMajor(void);\n"
"\n"
"static void* sppCheckedAlloc(size_t size) {\n"
"    void *ptr = malloc(size);\n"
"    if (!ptr) { fprintf(stderr, \"fatal: out of memory\\n\"); exit(1); }\n"
"    return ptr;\n"
"}\n"
"\n"
"static void* sppCheckedRealloc(void *ptr, size_t size) {\n"
"    void *grown = realloc(ptr, size);\n"
"    if (!grown) { fprintf(stderr, \"fatal: out of memory\\n\"); exit(1); }\n"
"    return grown;\n"
"}\n"
"\n"
"static int sppGcPushRoot(SppValue *val) {\n"
"    int saved = gcRootCount;\n"
"    if (gcRootCount >= gcRootCapacity) {\n"
"        int nextCap = gcRootCapacity == 0 ? 256 : gcRootCapacity * 2;\n"
"        gcRoots = sppCheckedRealloc(gcRoots, (size_t)nextCap * sizeof(SppValue*));\n"
"        gcRootCapacity = nextCap;\n"
"    }\n"
"    gcRoots[gcRootCount++] = val;\n"
"    return saved;\n"
"}\n"
"\n"
"static void sppGcPopTo(int saved) {\n"
"    if (saved >= 0 && saved <= gcRootCount) gcRootCount = saved;\n"
"}\n"
"\n"
"static void sppGcAddGlobal(SppValue *val) {\n"
"    if (gcGlobalCount >= gcGlobalCapacity) {\n"
"        int nextCap = gcGlobalCapacity == 0 ? 128 : gcGlobalCapacity * 2;\n"
"        gcGlobals = sppCheckedRealloc(gcGlobals, (size_t)nextCap * sizeof(SppValue*));\n"
"        gcGlobalCapacity = nextCap;\n"
"    }\n"
"    gcGlobals[gcGlobalCount++] = val;\n"
"}\n"
"\n"
"static void sppGcRecordRemembered(GcObject *parent) {\n"
"    if (gcRememberedCount >= gcRememberedCapacity) {\n"
"        int nextCap = gcRememberedCapacity == 0 ? 256 : gcRememberedCapacity * 2;\n"
"        gcRemembered = sppCheckedRealloc(gcRemembered, (size_t)nextCap * sizeof(GcObject*));\n"
"        gcRememberedCapacity = nextCap;\n"
"    }\n"
"    parent->remembered = true;\n"
"    gcRemembered[gcRememberedCount++] = parent;\n"
"}\n"
"\n"
"static void sppGcWriteBarrier(void *containerPtr, SppValue child) {\n"
"    if (!containerPtr) return;\n"
"    GcObject *parent = ((GcObject*)containerPtr) - 1;\n"
"    if (parent->generation != 1 || parent->remembered) return;\n"
"    if (child.type == SppStr || child.type == SppPath) {\n"
"        if (child.as.strVal && (((GcObject*)child.as.strVal) - 1)->generation == 0) {\n"
"            sppGcRecordRemembered(parent);\n"
"        }\n"
"    } else if (child.type == SppArrayType && child.as.arrVal) {\n"
"        if ((((GcObject*)child.as.arrVal) - 1)->generation == 0) {\n"
"            sppGcRecordRemembered(parent);\n"
"        }\n"
"    } else if (child.type == SppStructType && child.as.structVal) {\n"
"        if ((((GcObject*)child.as.structVal) - 1)->generation == 0) {\n"
"            sppGcRecordRemembered(parent);\n"
"        }\n"
"    }\n"
"}\n"
"\n"
"static void* sppGcAlloc(size_t byteSize, GcObjType objType) {\n"
"    GcObject *hdr = sppCheckedAlloc(sizeof(GcObject) + byteSize);\n"
"    hdr->objType = objType;\n"
"    hdr->generation = 0;\n"
"    hdr->age = 0;\n"
"    hdr->marked = false;\n"
"    hdr->remembered = false;\n"
"    hdr->next = gcNurseryHead;\n"
"    gcNurseryHead = hdr;\n"
"    gcNurseryCount++;\n"
"    return (void*)(hdr + 1);\n"
"}\n"
"\n"
"static void sppGcSafePoint(void) {\n"
"    if (gcNurseryCount >= gcNurseryThreshold) {\n"
"        sppGcCollectMinor();\n"
"    }\n"
"}\n"
"\n"
"static void sppGcMarkChildren(GcObject *hdr, bool minorOnly) {\n"
"    if (hdr->objType == GcArrObj) {\n"
"        SppArray *arr = (SppArray*)(hdr + 1);\n"
"        for (int i = 0; i < arr->count; i++) sppGcMarkValue(arr->items[i], minorOnly);\n"
"    } else if (hdr->objType == GcStructObj) {\n"
"        SppStruct *st = (SppStruct*)(hdr + 1);\n"
"        for (int i = 0; i < st->count; i++) sppGcMarkValue(st->fields[i].value, minorOnly);\n"
"    }\n"
"}\n"
"\n"
"static void sppGcMarkValue(SppValue v, bool minorOnly) {\n"
"    GcObject *hdr = NULL;\n"
"    if (v.type == SppStr || v.type == SppPath) {\n"
"        if (!v.as.strVal) return;\n"
"        hdr = ((GcObject*)v.as.strVal) - 1;\n"
"    } else if (v.type == SppArrayType) {\n"
"        if (!v.as.arrVal) return;\n"
"        hdr = ((GcObject*)v.as.arrVal) - 1;\n"
"    } else if (v.type == SppStructType) {\n"
"        if (!v.as.structVal) return;\n"
"        hdr = ((GcObject*)v.as.structVal) - 1;\n"
"    }\n"
"    if (!hdr) return;\n"
"    if (minorOnly && hdr->generation == 1) return;\n"
"    if (hdr->marked) return;\n"
"    hdr->marked = true;\n"
"    sppGcMarkChildren(hdr, minorOnly);\n"
"}\n"
"\n"
"static void sppGcFreeObject(GcObject *hdr) {\n"
"    if (hdr->objType == GcArrObj) {\n"
"        SppArray *arr = (SppArray*)(hdr + 1);\n"
"        free(arr->items);\n"
"    } else if (hdr->objType == GcStructObj) {\n"
"        SppStruct *st = (SppStruct*)(hdr + 1);\n"
"        for (int i = 0; i < st->count; i++) free(st->fields[i].name);\n"
"        free(st->fields);\n"
"    }\n"
"    free(hdr);\n"
"}\n"
"\n"
"static void sppGcCollectMinor(void) {\n"
"    for (int i = 0; i < gcGlobalCount; i++) sppGcMarkValue(*gcGlobals[i], true);\n"
"    for (int i = 0; i < gcRootCount; i++) sppGcMarkValue(*gcRoots[i], true);\n"
"    for (int i = 0; i < gcRememberedCount; i++) {\n"
"        gcRemembered[i]->remembered = false;\n"
"        sppGcMarkChildren(gcRemembered[i], true);\n"
"    }\n"
"    gcRememberedCount = 0;\n"
"\n"
"    GcObject **cursor = &gcNurseryHead;\n"
"    while (*cursor) {\n"
"        GcObject *entry = *cursor;\n"
"        if (!entry->marked) {\n"
"            *cursor = entry->next;\n"
"            sppGcFreeObject(entry);\n"
"            gcNurseryCount--;\n"
"        } else {\n"
"            entry->marked = false;\n"
"            entry->age++;\n"
"            if (entry->age >= 2) {\n"
"                *cursor = entry->next;\n"
"                gcNurseryCount--;\n"
"                entry->generation = 1;\n"
"                entry->next = gcOldHead;\n"
"                gcOldHead = entry;\n"
"                gcOldCount++;\n"
"            } else {\n"
"                cursor = &entry->next;\n"
"            }\n"
"        }\n"
"    }\n"
"    if (gcOldCount >= gcOldThreshold) sppGcCollectMajor();\n"
"}\n"
"\n"
"static void sppGcCollectMajor(void) {\n"
"    for (int i = 0; i < gcGlobalCount; i++) sppGcMarkValue(*gcGlobals[i], false);\n"
"    for (int i = 0; i < gcRootCount; i++) sppGcMarkValue(*gcRoots[i], false);\n"
"\n"
"    GcObject **cursor = &gcNurseryHead;\n"
"    while (*cursor) {\n"
"        GcObject *entry = *cursor;\n"
"        if (!entry->marked) { *cursor = entry->next; sppGcFreeObject(entry); gcNurseryCount--; }\n"
"        else { entry->marked = false; cursor = &entry->next; }\n"
"    }\n"
"    cursor = &gcOldHead;\n"
"    int liveOld = 0;\n"
"    while (*cursor) {\n"
"        GcObject *entry = *cursor;\n"
"        if (!entry->marked) { *cursor = entry->next; sppGcFreeObject(entry); gcOldCount--; }\n"
"        else { entry->marked = false; entry->remembered = false; liveOld++; cursor = &entry->next; }\n"
"    }\n"
"    gcRememberedCount = 0;\n"
"    if (liveOld * 2 > gcOldThreshold) gcOldThreshold = liveOld * 2;\n"
"}\n"
"\n"
"static void sppGcFreeAll(void) {\n"
"    while (gcNurseryHead) { GcObject *next = gcNurseryHead->next; sppGcFreeObject(gcNurseryHead); gcNurseryHead = next; }\n"
"    while (gcOldHead) { GcObject *next = gcOldHead->next; sppGcFreeObject(gcOldHead); gcOldHead = next; }\n"
"    free(gcRoots); gcRoots = NULL; gcRootCount = 0; gcRootCapacity = 0;\n"
"    free(gcGlobals); gcGlobals = NULL; gcGlobalCount = 0; gcGlobalCapacity = 0;\n"
"    free(gcRemembered); gcRemembered = NULL; gcRememberedCount = 0; gcRememberedCapacity = 0;\n"
"    gcNurseryCount = 0; gcOldCount = 0;\n"
"}\n\n";

const char* getGcRuntimeCode(void) {
    return gcRuntimeTemplate;
}