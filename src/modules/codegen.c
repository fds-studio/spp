/*
(C) 2026 github.com/fds-studio @ FDS
This program is licensed under AGPLv3 terms
SPDX-License-Identifier: AGPL-3.0-only
*/

#include "sppc.h"

static const char *sppRuntimeTypes =
"#ifdef _WIN32\n"
"#ifndef _CRT_SECURE_NO_WARNINGS\n"
"#define _CRT_SECURE_NO_WARNINGS\n"
"#endif\n"
"#ifndef _CRT_NONSTDC_NO_DEPRECATE\n"
"#define _CRT_NONSTDC_NO_DEPRECATE\n"
"#endif\n"
"#ifndef __USE_MINGW_ANSI_STDIO\n"
"#define __USE_MINGW_ANSI_STDIO 1\n"
"#endif\n"
"#else\n"
"#define _XOPEN_SOURCE 700\n"
"#define _DEFAULT_SOURCE\n"
"#endif\n"
"#include <stdio.h>\n"
"#include <stdlib.h>\n"
"#include <stdint.h>\n"
"#include <stdbool.h>\n"
"#include <string.h>\n"
"#include <math.h>\n"
"#include <setjmp.h>\n"
"#include <stdarg.h>\n"
"#include <time.h>\n"
"#include <sys/stat.h>\n"
"#include <sys/types.h>\n"
"#include <errno.h>\n"
"#include <signal.h>\n"
"#include <ctype.h>\n"
"#include <limits.h>\n"
"#ifdef _WIN32\n"
"#ifndef WIN32_LEAN_AND_MEAN\n"
"#define WIN32_LEAN_AND_MEAN\n"
"#endif\n"
"#include <windows.h>\n"
"#include <direct.h>\n"
"#include <io.h>\n"
"#include <process.h>\n"
"#ifndef PATH_MAX\n"
"#define PATH_MAX MAX_PATH\n"
"#endif\n"
"#ifndef S_ISREG\n"
"#define S_ISREG(m) (((m) & _S_IFMT) == _S_IFREG)\n"
"#endif\n"
"#ifndef S_ISDIR\n"
"#define S_ISDIR(m) (((m) & _S_IFMT) == _S_IFDIR)\n"
"#endif\n"
"#else\n"
"#include <unistd.h>\n"
"#include <dirent.h>\n"
"#include <sys/wait.h>\n"
"#endif\n"
"\n"
"typedef enum { SppNil, SppInt, SppFloat, SppStr, SppBool, SppPath, SppArrayType, SppRangeType, SppStructType } SppType;\n"
"typedef struct SppValue SppValue;\n"
"typedef struct SppArray SppArray;\n"
"typedef struct SppStruct SppStruct;\n"
"typedef struct SppField SppField;\n"
"\n"
"struct SppArray {\n"
"    SppValue *items;\n"
"    int count;\n"
"    int capacity;\n"
"};\n"
"\n"
"struct SppValue {\n"
"    SppType type;\n"
"    union {\n"
"        long long intVal;\n"
"        double floatVal;\n"
"        bool boolVal;\n"
"        char *strVal;\n"
"        SppArray *arrVal;\n"
"        SppStruct *structVal;\n"
"        struct { long long start; long long end; } rangeVal;\n"
"    } as;\n"
"};\n"
"\n"
"struct SppField {\n"
"    char *name;\n"
"    SppValue value;\n"
"};\n"
"\n"
"struct SppStruct {\n"
"    SppField *fields;\n"
"    int count;\n"
"    int capacity;\n"
"};\n\n";

static const char *sppRuntimeFunctions =
"static jmp_buf *sppActiveJumpBuffer = NULL;\n"
"\n"
"static char* sppStrdup(const char *source) {\n"
"    if (!source) source = \"\";\n"
"    size_t length = strlen(source);\n"
"    char *copy = sppGcAlloc(length + 1, GcStrObj);\n"
"    memcpy(copy, source, length + 1);\n"
"    return copy;\n"
"}\n"
"\n"
"static SppValue sppNil(void) { SppValue v; v.type = SppNil; v.as.intVal = 0; return v; }\n"
"static SppValue sppInt(long long val) { SppValue v; v.type = SppInt; v.as.intVal = val; return v; }\n"
"static SppValue sppFloat(double val) { SppValue v; v.type = SppFloat; v.as.floatVal = val; return v; }\n"
"static SppValue sppBool(bool val) { SppValue v; v.type = SppBool; v.as.boolVal = val; return v; }\n"
"static SppValue sppStr(const char *s) { SppValue v; v.type = SppStr; v.as.strVal = sppStrdup(s ? s : \"\"); return v; }\n"
"static SppValue sppPath(const char *s) { SppValue v; v.type = SppPath; v.as.strVal = sppStrdup(s ? s : \"\"); return v; }\n"
"static SppValue sppRange(long long start, long long end) { SppValue v; v.type = SppRangeType; v.as.rangeVal.start = start; v.as.rangeVal.end = end; return v; }\n"
"\n"
"static bool sppIsText(SppValue v) {\n"
"    return (v.type == SppStr || v.type == SppPath) && v.as.strVal != NULL;\n"
"}\n"
"\n"
"static const char* sppTextPtr(SppValue v) {\n"
"    return sppIsText(v) ? v.as.strVal : \"\";\n"
"}\n"
"\n"
"static long long sppToInt(SppValue v) {\n"
"    if (v.type == SppInt) return v.as.intVal;\n"
"    if (v.type == SppFloat) return (long long)v.as.floatVal;\n"
"    if (v.type == SppBool) return v.as.boolVal ? 1LL : 0LL;\n"
"    return 0LL;\n"
"}\n"
"\n"
"static double sppToDouble(SppValue v) {\n"
"    if (v.type == SppFloat) return v.as.floatVal;\n"
"    if (v.type == SppInt) return (double)v.as.intVal;\n"
"    if (v.type == SppBool) return v.as.boolVal ? 1.0 : 0.0;\n"
"    return 0.0;\n"
"}\n"
"\n"
"static void sppSabotage(SppValue err);\n"
"\n"
"static SppValue sppSqrt(SppValue v) {\n"
"    return sppFloat(sqrt(sppToDouble(v)));\n"
"}\n"
"\n"
"static SppValue sppLength(SppValue v) {\n"
"    if (v.type == SppArrayType && v.as.arrVal) return sppInt(v.as.arrVal->count);\n"
"    if (sppIsText(v)) return sppInt((long long)strlen(v.as.strVal));\n"
"    return sppInt(0);\n"
"}\n"
"\n"
"static SppArray* sppArrayAlloc(void) {\n"
"    SppArray *arr = sppGcAlloc(sizeof(SppArray), GcArrObj);\n"
"    arr->count = 0;\n"
"    arr->capacity = 8;\n"
"    arr->items = sppCheckedAlloc((size_t)arr->capacity * sizeof(SppValue));\n"
"    return arr;\n"
"}\n"
"\n"
"static SppValue sppArrayCreate(void) {\n"
"    SppValue v; v.type = SppArrayType; v.as.arrVal = sppArrayAlloc(); return v;\n"
"}\n"
"\n"
"static void sppArrayAmend(SppValue *arr, SppValue item) {\n"
"    if (arr->type != SppArrayType || !arr->as.arrVal) return;\n"
"    SppArray *a = arr->as.arrVal;\n"
"    if (a->count >= a->capacity) {\n"
"        a->capacity *= 2;\n"
"        a->items = sppCheckedRealloc(a->items, (size_t)a->capacity * sizeof(SppValue));\n"
"    }\n"
"    a->items[a->count++] = item;\n"
"    sppGcWriteBarrier(a, item);\n"
"}\n"
"\n"
"static SppValue sppArrayVarargs(int count, ...) {\n"
"    SppValue arr = sppArrayCreate();\n"
"    va_list ap;\n"
"    va_start(ap, count);\n"
"    for (int i = 0; i < count; i++) {\n"
"        SppValue item = va_arg(ap, SppValue);\n"
"        sppArrayAmend(&arr, item);\n"
"    }\n"
"    va_end(ap);\n"
"    return arr;\n"
"}\n"
"\n"
"static SppValue sppStructCreate(void) {\n"
"    SppValue v; v.type = SppStructType;\n"
"    v.as.structVal = sppGcAlloc(sizeof(SppStruct), GcStructObj);\n"
"    v.as.structVal->count = 0;\n"
"    v.as.structVal->capacity = 8;\n"
"    v.as.structVal->fields = sppCheckedAlloc((size_t)v.as.structVal->capacity * sizeof(SppField));\n"
"    return v;\n"
"}\n"
"\n"
"static void sppStructSet(SppValue *obj, const char *field, SppValue val) {\n"
"    if (obj->type != SppStructType || !obj->as.structVal || !field) return;\n"
"    SppStruct *s = obj->as.structVal;\n"
"    for (int i = 0; i < s->count; i++) {\n"
"        if (strcmp(s->fields[i].name, field) == 0) {\n"
"            s->fields[i].value = val;\n"
"            sppGcWriteBarrier(s, val);\n"
"            return;\n"
"        }\n"
"    }\n"
"    if (s->count >= s->capacity) {\n"
"        s->capacity *= 2;\n"
"        s->fields = sppCheckedRealloc(s->fields, (size_t)s->capacity * sizeof(SppField));\n"
"    }\n"
"    size_t flen = strlen(field);\n"
"    s->fields[s->count].name = sppCheckedAlloc(flen + 1);\n"
"    memcpy(s->fields[s->count].name, field, flen + 1);\n"
"    s->fields[s->count].value = val;\n"
"    s->count++;\n"
"    sppGcWriteBarrier(s, val);\n"
"}\n"
"\n"
"static SppValue sppStructGet(SppValue obj, const char *field) {\n"
"    if (obj.type != SppStructType || !obj.as.structVal || !field) return sppNil();\n"
"    SppStruct *s = obj.as.structVal;\n"
"    for (int i = 0; i < s->count; i++) {\n"
"        if (strcmp(s->fields[i].name, field) == 0) return s->fields[i].value;\n"
"    }\n"
"    return sppNil();\n"
"}\n"
"\n"
"static SppValue sppClone(SppValue v) {\n"
"    if (v.type == SppStr) return sppStr(sppTextPtr(v));\n"
"    if (v.type == SppPath) return sppPath(sppTextPtr(v));\n"
"    if (v.type == SppArrayType && v.as.arrVal) {\n"
"        SppValue copy = sppArrayCreate();\n"
"        for (int i = 0; i < v.as.arrVal->count; i++) {\n"
"            sppArrayAmend(&copy, sppClone(v.as.arrVal->items[i]));\n"
"        }\n"
"        return copy;\n"
"    }\n"
"    if (v.type == SppStructType && v.as.structVal) {\n"
"        SppValue copy = sppStructCreate();\n"
"        for (int i = 0; i < v.as.structVal->count; i++) {\n"
"            sppStructSet(&copy, v.as.structVal->fields[i].name, sppClone(v.as.structVal->fields[i].value));\n"
"        }\n"
"        return copy;\n"
"    }\n"
"    return v;\n"
"}\n"
"\n"
"static char* sppToCstr(SppValue v) {\n"
"    char buf[128];\n"
"    if (v.type == SppInt) { snprintf(buf, sizeof(buf), \"%lld\", v.as.intVal); return sppStrdup(buf); }\n"
"    if (v.type == SppFloat) { snprintf(buf, sizeof(buf), \"%g\", v.as.floatVal); return sppStrdup(buf); }\n"
"    if (v.type == SppBool) return sppStrdup(v.as.boolVal ? \"true\" : \"false\");\n"
"    if (v.type == SppStr || v.type == SppPath) return sppStrdup(v.as.strVal ? v.as.strVal : \"\");\n"
"    if (v.type == SppNil) return sppStrdup(\"nil\");\n"
"    if (v.type == SppArrayType) return sppStrdup(\"[array]\");\n"
"    if (v.type == SppStructType) return sppStrdup(\"[struct]\");\n"
"    if (v.type == SppRangeType) {\n"
"        snprintf(buf, sizeof(buf), \"%lld:%lld\", v.as.rangeVal.start, v.as.rangeVal.end);\n"
"        return sppStrdup(buf);\n"
"    }\n"
"    return sppStrdup(\"\");\n"
"}\n"
"\n"
"static bool sppIsTruthy(SppValue v) {\n"
"    if (v.type == SppBool) return v.as.boolVal;\n"
"    if (v.type == SppInt) return v.as.intVal != 0;\n"
"    if (v.type == SppFloat) return v.as.floatVal != 0.0;\n"
"    if (v.type == SppStr || v.type == SppPath) return v.as.strVal && v.as.strVal[0] != '\\0';\n"
"    if (v.type == SppArrayType) return v.as.arrVal && v.as.arrVal->count > 0;\n"
"    return false;\n"
"}\n"
"\n"
"static SppValue sppAdd(SppValue a, SppValue b) {\n"
"    if (a.type == SppInt && b.type == SppInt) return sppInt(a.as.intVal + b.as.intVal);\n"
"    if ((a.type == SppFloat || a.type == SppInt) && (b.type == SppFloat || b.type == SppInt)) {\n"
"        return sppFloat(sppToDouble(a) + sppToDouble(b));\n"
"    }\n"
"    char *sa = sppToCstr(a); char *sb = sppToCstr(b);\n"
"    size_t la = strlen(sa), lb = strlen(sb);\n"
"    char *res = sppGcAlloc(la + lb + 1, GcStrObj);\n"
"    memcpy(res, sa, la); memcpy(res + la, sb, lb + 1);\n"
"    SppValue v; v.type = SppStr; v.as.strVal = res; return v;\n"
"}\n"
"\n"
"static SppValue sppSub(SppValue a, SppValue b) {\n"
"    if (a.type == SppInt && b.type == SppInt) return sppInt(a.as.intVal - b.as.intVal);\n"
"    return sppFloat(sppToDouble(a) - sppToDouble(b));\n"
"}\n"
"\n"
"static SppValue sppMul(SppValue a, SppValue b) {\n"
"    if (a.type == SppInt && b.type == SppInt) return sppInt(a.as.intVal * b.as.intVal);\n"
"    if ((a.type == SppStr || a.type == SppPath) && b.type == SppInt) {\n"
"        if (b.as.intVal <= 0 || !a.as.strVal || a.as.strVal[0] == '\\0') return sppStr(\"\");\n"
"        size_t len = strlen(a.as.strVal);\n"
"        unsigned long long repeatU = (unsigned long long)b.as.intVal;\n"
"        if (repeatU > (SIZE_MAX - 1) / len || repeatU > (1ULL << 28)) {\n"
"            sppSabotage(sppStr(\"string repetition size overflow\"));\n"
"        }\n"
"        size_t repeat = (size_t)repeatU;\n"
"        size_t totalLen = len * repeat;\n"
"        char *res = sppGcAlloc(totalLen + 1, GcStrObj);\n"
"        for (size_t i = 0; i < repeat; i++) memcpy(res + i * len, a.as.strVal, len);\n"
"        res[totalLen] = '\\0';\n"
"        SppValue v; v.type = SppStr; v.as.strVal = res; return v;\n"
"    }\n"
"    return sppFloat(sppToDouble(a) * sppToDouble(b));\n"
"}\n"
"\n"
"static SppValue sppDiv(SppValue a, SppValue b) {\n"
"    double valB = sppToDouble(b);\n"
"    if (valB == 0.0) return sppFloat(0.0);\n"
"    return sppFloat(sppToDouble(a) / valB);\n"
"}\n"
"\n"
"static SppValue sppMod(SppValue a, SppValue b) {\n"
"    if (a.type == SppInt && b.type == SppInt) {\n"
"        if (b.as.intVal == 0) return sppInt(0);\n"
"        return sppInt(a.as.intVal % b.as.intVal);\n"
"    }\n"
"    double valB = sppToDouble(b);\n"
"    if (valB == 0.0) return sppFloat(0.0);\n"
"    return sppFloat(fmod(sppToDouble(a), valB));\n"
"}\n"
"\n"
"static SppValue sppBitAnd(SppValue a, SppValue b) { return sppInt(sppToInt(a) & sppToInt(b)); }\n"
"static SppValue sppBitOr(SppValue a, SppValue b) { return sppInt(sppToInt(a) | sppToInt(b)); }\n"
"static SppValue sppBitXor(SppValue a, SppValue b) { return sppInt(sppToInt(a) ^ sppToInt(b)); }\n"
"static SppValue sppBitNot(SppValue a) { return sppInt(~sppToInt(a)); }\n"
"static SppValue sppShl(SppValue a, SppValue b) { return sppInt((long long)((unsigned long long)sppToInt(a) << (sppToInt(b) & 63))); }\n"
"static SppValue sppShr(SppValue a, SppValue b) { return sppInt(sppToInt(a) >> (sppToInt(b) & 63)); }\n"
"\n"
"static SppValue sppEq(SppValue a, SppValue b) {\n"
"    if ((a.type == SppInt || a.type == SppFloat) && (b.type == SppInt || b.type == SppFloat)) {\n"
"        return sppBool(sppToDouble(a) == sppToDouble(b));\n"
"    }\n"
"    if (a.type != b.type) return sppBool(false);\n"
"    if (a.type == SppBool) return sppBool(a.as.boolVal == b.as.boolVal);\n"
"    if (a.type == SppStr || a.type == SppPath) return sppBool(strcmp(sppTextPtr(a), sppTextPtr(b)) == 0);\n"
"    if (a.type == SppNil) return sppBool(true);\n"
"    return sppBool(false);\n"
"}\n"
"\n"
"static SppValue sppNeq(SppValue a, SppValue b) { return sppBool(!sppEq(a, b).as.boolVal); }\n"
"static SppValue sppLt(SppValue a, SppValue b) { return sppBool(sppToDouble(a) < sppToDouble(b)); }\n"
"static SppValue sppLte(SppValue a, SppValue b) { return sppBool(sppToDouble(a) <= sppToDouble(b)); }\n"
"static SppValue sppGt(SppValue a, SppValue b) { return sppBool(!sppLte(a, b).as.boolVal); }\n"
"static SppValue sppGte(SppValue a, SppValue b) { return sppBool(!sppLt(a, b).as.boolVal); }\n"
"\n"
"static SppValue sppCast(SppValue v, SppType target) {\n"
"    if (target == SppFloat) {\n"
"        if (v.type == SppFloat) return v;\n"
"        if (v.type == SppInt) return sppFloat((double)v.as.intVal);\n"
"        if (sppIsText(v)) return sppFloat(atof(v.as.strVal));\n"
"    } else if (target == SppInt) {\n"
"        if (v.type == SppInt) return v;\n"
"        if (v.type == SppFloat) return sppInt((long long)v.as.floatVal);\n"
"        if (sppIsText(v)) return sppInt(atoll(v.as.strVal));\n"
"    } else if (target == SppStr) {\n"
"        return sppStr(sppToCstr(v));\n"
"    } else if (target == SppBool) {\n"
"        return sppBool(sppIsTruthy(v));\n"
"    }\n"
"    return v;\n"
"}\n"
"\n"
"static void sppArrayAmendToIndex(SppValue *arr, SppValue item, SppValue indexVal) {\n"
"    if (arr->type != SppArrayType || !arr->as.arrVal) return;\n"
"    SppArray *a = arr->as.arrVal;\n"
"    int idx = (int)sppToInt(indexVal);\n"
"    if (idx < 0) idx = 0;\n"
"    if (idx > a->count) idx = a->count;\n"
"    sppArrayAmend(arr, sppNil());\n"
"    for (int i = a->count - 1; i > idx; i--) a->items[i] = a->items[i - 1];\n"
"    a->items[idx] = item;\n"
"    sppGcWriteBarrier(a, item);\n"
"}\n"
"\n"
"static void sppArraySetIndex(SppValue *arr, SppValue indexVal, SppValue item) {\n"
"    if (arr->type != SppArrayType || !arr->as.arrVal) return;\n"
"    SppArray *a = arr->as.arrVal;\n"
"    int idx = (int)sppToInt(indexVal);\n"
"    if (idx < 0) idx = a->count + idx;\n"
"    if (idx < 0 || idx >= a->count) return;\n"
"    a->items[idx] = item;\n"
"    sppGcWriteBarrier(a, item);\n"
"}\n"
"\n"
"static void sppArrayRemoveLast(SppValue *arr) {\n"
"    if (arr->type == SppArrayType && arr->as.arrVal && arr->as.arrVal->count > 0) arr->as.arrVal->count--;\n"
"}\n"
"\n"
"static void sppArrayRemoveByIndex(SppValue *arr, SppValue indexVal) {\n"
"    if (arr->type != SppArrayType || !arr->as.arrVal) return;\n"
"    SppArray *a = arr->as.arrVal;\n"
"    int idx = (int)sppToInt(indexVal);\n"
"    if (idx < 0 || idx >= a->count) return;\n"
"    for (int i = idx; i < a->count - 1; i++) a->items[i] = a->items[i + 1];\n"
"    a->count--;\n"
"}\n"
"\n"
"static void sppArrayPurge(SppValue *arr, SppValue range) {\n"
"    if (arr->type != SppArrayType || !arr->as.arrVal || range.type != SppRangeType) return;\n"
"    SppArray *a = arr->as.arrVal;\n"
"    int start = (int)range.as.rangeVal.start;\n"
"    int end = (int)range.as.rangeVal.end;\n"
"    if (start < 0) start = 0;\n"
"    if (end >= a->count) end = a->count - 1;\n"
"    if (start > end) return;\n"
"    int removeCount = end - start + 1;\n"
"    for (int i = start; i + removeCount < a->count; i++) a->items[i] = a->items[i + removeCount];\n"
"    a->count -= removeCount;\n"
"}\n"
"\n"
"static SppValue sppGetFromIndex(SppValue target, SppValue idxVal) {\n"
"    if (sppIsText(target)) {\n"
"        int len = (int)strlen(target.as.strVal);\n"
"        if (idxVal.type == SppRangeType) {\n"
"            int start = (int)idxVal.as.rangeVal.start;\n"
"            int end = (int)idxVal.as.rangeVal.end;\n"
"            if (start < 0) start = 0;\n"
"            if (end >= len || end < 0) end = len - 1;\n"
"            if (start > end) return sppStr(\"\");\n"
"            int subLen = end - start + 1;\n"
"            char *sub = sppGcAlloc((size_t)subLen + 1, GcStrObj);\n"
"            memcpy(sub, target.as.strVal + start, (size_t)subLen);\n"
"            sub[subLen] = '\\0';\n"
"            SppValue v; v.type = SppStr; v.as.strVal = sub; return v;\n"
"        }\n"
"        int idx = (int)sppToInt(idxVal);\n"
"        if (idx < 0) idx = len + idx;\n"
"        if (idx < 0 || idx >= len) return sppNil();\n"
"        char ch[2] = { target.as.strVal[idx], '\\0' };\n"
"        return sppStr(ch);\n"
"    }\n"
"    if (target.type != SppArrayType || !target.as.arrVal) return sppNil();\n"
"    SppArray *a = target.as.arrVal;\n"
"    if (idxVal.type == SppRangeType) {\n"
"        int start = (int)idxVal.as.rangeVal.start;\n"
"        int end = (int)idxVal.as.rangeVal.end;\n"
"        if (start < 0) start = 0;\n"
"        if (end >= a->count || end < 0) end = a->count - 1;\n"
"        SppValue res = sppArrayCreate();\n"
"        for (int i = start; i <= end; i++) sppArrayAmend(&res, a->items[i]);\n"
"        return res;\n"
"    }\n"
"    int idx = (int)sppToInt(idxVal);\n"
"    if (idx < 0) idx = a->count + idx;\n"
"    if (idx < 0 || idx >= a->count) return sppNil();\n"
"    return a->items[idx];\n"
"}\n"
"\n"
"static SppValue sppFindIndex(SppValue target, SppValue item) {\n"
"    if (sppIsText(target)) {\n"
"        if (!sppIsText(item)) return sppInt(-1);\n"
"        char *pos = strstr(target.as.strVal, item.as.strVal);\n"
"        if (!pos) return sppInt(-1);\n"
"        return sppInt((long long)(pos - target.as.strVal));\n"
"    }\n"
"    if (target.type != SppArrayType || !target.as.arrVal) return sppInt(-1);\n"
"    SppArray *a = target.as.arrVal;\n"
"    for (int i = 0; i < a->count; i++) {\n"
"        if (sppEq(a->items[i], item).as.boolVal) return sppInt(i);\n"
"    }\n"
"    return sppInt(-1);\n"
"}\n"
"\n"
"static SppValue sppMerge(SppValue a, SppValue b) {\n"
"    if (sppIsText(a)) return sppAdd(a, b);\n"
"    SppValue res = sppArrayCreate();\n"
"    if (a.type == SppArrayType && a.as.arrVal) for (int i = 0; i < a.as.arrVal->count; i++) sppArrayAmend(&res, a.as.arrVal->items[i]);\n"
"    if (b.type == SppArrayType && b.as.arrVal) for (int i = 0; i < b.as.arrVal->count; i++) sppArrayAmend(&res, b.as.arrVal->items[i]);\n"
"    return res;\n"
"}\n"
"\n"
"static SppValue sppIntersect(SppValue a, SppValue b) {\n"
"    if (sppIsText(a) && sppIsText(b)) {\n"
"        SppValue res = sppArrayCreate();\n"
"        for (int i = 0; a.as.strVal[i]; i++) {\n"
"            char ch[2] = { a.as.strVal[i], '\\0' };\n"
"            if (strchr(b.as.strVal, ch[0])) sppArrayAmend(&res, sppStr(ch));\n"
"        }\n"
"        return res;\n"
"    }\n"
"    SppValue res = sppArrayCreate();\n"
"    if (a.type != SppArrayType || !a.as.arrVal || b.type != SppArrayType || !b.as.arrVal) return res;\n"
"    for (int i = 0; i < a.as.arrVal->count; i++) {\n"
"        if (sppFindIndex(b, a.as.arrVal->items[i]).as.intVal >= 0) {\n"
"            sppArrayAmend(&res, a.as.arrVal->items[i]);\n"
"        }\n"
"    }\n"
"    return res;\n"
"}\n"
"\n"
"static SppValue sppStrSplit(SppValue str, SppValue delim) {\n"
"    SppValue res = sppArrayCreate();\n"
"    if (!sppIsText(str)) return res;\n"
"    char *copy = sppStrdup(str.as.strVal);\n"
"    const char *delimiter = sppIsText(delim) && delim.as.strVal[0] ? delim.as.strVal : \" \";\n"
"    char *tok = strtok(copy, delimiter);\n"
"    while (tok) {\n"
"        sppArrayAmend(&res, sppStr(tok));\n"
"        tok = strtok(NULL, delimiter);\n"
"    }\n"
"    return res;\n"
"}\n"
"\n"
"static void sppConcat(SppValue *target, SppValue extra) {\n"
"    *target = sppAdd(*target, extra);\n"
"}\n"
"\n"
"static SppValue sppGetUserInput(SppValue prompt) {\n"
"    if (sppIsText(prompt)) { printf(\"%s\", prompt.as.strVal); fflush(stdout); }\n"
"    char buf[1024];\n"
"    if (!fgets(buf, sizeof(buf), stdin)) return sppStr(\"\");\n"
"    size_t len = strlen(buf);\n"
"    while (len > 0 && (buf[len - 1] == '\\n' || buf[len - 1] == '\\r')) buf[--len] = '\\0';\n"
"    return sppStr(buf);\n"
"}\n"
"\n"
"static SppValue sppReadfs(SppValue fileVal, SppValue rangeVal) {\n"
"    (void)rangeVal;\n"
"    if (!sppIsText(fileVal)) return sppStr(\"\");\n"
"    FILE *f = fopen(fileVal.as.strVal, \"rb\");\n"
"    if (!f) return sppStr(\"\");\n"
"#ifdef _MSC_VER\n"
"    struct _stat64 st;\n"
"    if (_fstat64(_fileno(f), &st) != 0 || !S_ISREG(st.st_mode) || st.st_size < 0 || (unsigned long long)st.st_size > (256ULL * 1024ULL * 1024ULL)) {\n"
"#else\n"
"    struct stat st;\n"
"    if (fstat(fileno(f), &st) != 0 || !S_ISREG(st.st_mode) || st.st_size < 0 || (unsigned long long)st.st_size > (256ULL * 1024ULL * 1024ULL)) {\n"
"#endif\n"
"        fclose(f);\n"
"        return sppStr(\"\");\n"
"    }\n"
"    size_t len = (size_t)st.st_size;\n"
"    char *data = sppGcAlloc(len + 1, GcStrObj);\n"
"    size_t readLen = fread(data, 1, len, f);\n"
"    data[readLen] = '\\0';\n"
"    fclose(f);\n"
"    SppValue res; res.type = SppStr; res.as.strVal = data; return res;\n"
"}\n"
"\n"
"static SppValue sppWritefs(SppValue fileVal, SppValue tagVal, SppValue contentVal) {\n"
"    if (!sppIsText(fileVal)) return sppBool(false);\n"
"    const char *mode = (sppIsText(tagVal) && strcmp(tagVal.as.strVal, \"a\") == 0) ? \"a\" : \"w\";\n"
"    FILE *f = fopen(fileVal.as.strVal, mode);\n"
"    if (!f) return sppBool(false);\n"
"    char *s = sppToCstr(contentVal);\n"
"    fprintf(f, \"%s\\n\", s);\n"
"    fclose(f);\n"
"    return sppBool(true);\n"
"}\n"
"\n"
"#ifdef _WIN32\n"
"static void sppWinAppendQuoted(char **buf, size_t *len, size_t *cap, const char *arg) {\n"
"    bool needQuotes = (*arg == '\\0');\n"
"    for (const char *p = arg; *p; p++) {\n"
"        if (*p == ' ' || *p == '\\t' || *p == '\"') { needQuotes = true; break; }\n"
"    }\n"
"    #define SPP_WIN_PUSH(ch) do { \\\n"
"        if (*len + 2 >= *cap) { *cap *= 2; *buf = sppCheckedRealloc(*buf, *cap); } \\\n"
"        (*buf)[(*len)++] = (ch); \\\n"
"    } while (0)\n"
"    if (!needQuotes) {\n"
"        for (const char *p = arg; *p; p++) SPP_WIN_PUSH(*p);\n"
"        (*buf)[*len] = '\\0';\n"
"        return;\n"
"    }\n"
"    SPP_WIN_PUSH('\"');\n"
"    const char *p = arg;\n"
"    while (*p) {\n"
"        size_t bsCount = 0;\n"
"        while (*p == '\\\\') { bsCount++; p++; }\n"
"        if (*p == '\\0') {\n"
"            for (size_t i = 0; i < bsCount * 2; i++) SPP_WIN_PUSH('\\\\');\n"
"            break;\n"
"        } else if (*p == '\"') {\n"
"            for (size_t i = 0; i < bsCount * 2 + 1; i++) SPP_WIN_PUSH('\\\\');\n"
"            SPP_WIN_PUSH('\"');\n"
"            p++;\n"
"        } else {\n"
"            for (size_t i = 0; i < bsCount; i++) SPP_WIN_PUSH('\\\\');\n"
"            SPP_WIN_PUSH(*p);\n"
"            p++;\n"
"        }\n"
"    }\n"
"    SPP_WIN_PUSH('\"');\n"
"    (*buf)[*len] = '\\0';\n"
"    #undef SPP_WIN_PUSH\n"
"}\n"
"\n"
"static char* sppBuildWinCmdLine(int argc, char **argv) {\n"
"    size_t len = 0, cap = 128;\n"
"    char *buf = sppCheckedAlloc(cap);\n"
"    buf[0] = '\\0';\n"
"    for (int i = 0; i < argc && argv[i]; i++) {\n"
"        if (i > 0) {\n"
"            if (len + 2 >= cap) { cap *= 2; buf = sppCheckedRealloc(buf, cap); }\n"
"            buf[len++] = ' ';\n"
"            buf[len] = '\\0';\n"
"        }\n"
"        sppWinAppendQuoted(&buf, &len, &cap, argv[i]);\n"
"    }\n"
"    return buf;\n"
"}\n"
"#endif\n"
"\n"
"static SppValue sppOpenfs(SppValue fileVal, SppValue progVal) {\n"
"    if (!sppIsText(fileVal) || !fileVal.as.strVal[0]) return sppInt(-1);\n"
"#ifdef _WIN32\n"
"    char *cmdLine = NULL;\n"
"    if (sppIsText(progVal) && progVal.as.strVal[0]) {\n"
"        char *argv[] = { progVal.as.strVal, fileVal.as.strVal, NULL };\n"
"        cmdLine = sppBuildWinCmdLine(2, argv);\n"
"    } else {\n"
"        char *argv[] = { fileVal.as.strVal, NULL };\n"
"        cmdLine = sppBuildWinCmdLine(1, argv);\n"
"    }\n"
"    STARTUPINFOA si; PROCESS_INFORMATION pi;\n"
"    ZeroMemory(&si, sizeof(si)); si.cb = sizeof(si);\n"
"    ZeroMemory(&pi, sizeof(pi));\n"
"    BOOL ok = CreateProcessA(NULL, cmdLine, NULL, NULL, TRUE, 0, NULL, NULL, &si, &pi);\n"
"    free(cmdLine);\n"
"    if (!ok) return sppInt(-1);\n"
"    WaitForSingleObject(pi.hProcess, INFINITE);\n"
"    DWORD code = 0;\n"
"    BOOL got = GetExitCodeProcess(pi.hProcess, &code);\n"
"    CloseHandle(pi.hProcess); CloseHandle(pi.hThread);\n"
"    return sppInt(got ? (long long)code : -1);\n"
"#else\n"
"    pid_t pid = fork();\n"
"    if (pid < 0) return sppInt(-1);\n"
"    if (pid == 0) {\n"
"        if (sppIsText(progVal) && progVal.as.strVal[0]) {\n"
"            char *argv[] = { progVal.as.strVal, fileVal.as.strVal, NULL };\n"
"            execvp(progVal.as.strVal, argv);\n"
"        } else {\n"
"            char *argv[] = { fileVal.as.strVal, NULL };\n"
"            execvp(fileVal.as.strVal, argv);\n"
"        }\n"
"        _exit(127);\n"
"    }\n"
"    int status = 0;\n"
"    if (waitpid(pid, &status, 0) < 0) return sppInt(-1);\n"
"    return sppInt(WIFEXITED(status) ? WEXITSTATUS(status) : -1);\n"
"#endif\n"
"}\n"
"\n"
"static void sppSabotage(SppValue err) {\n"
"    if (sppActiveJumpBuffer) {\n"
"        longjmp(*sppActiveJumpBuffer, 1);\n"
"    }\n"
"    char *s = sppToCstr(err);\n"
"    fprintf(stderr, \"sabotage: %s\\n\", s);\n"
"    exit(1);\n"
"}\n"
"\n";

typedef struct {
    FILE *out;
    int indent;
    int loopDepth;
    Stmt **allStmts;
    int stmtCount;
} Emitter;

static void emitIndent(Emitter *emitter) {
    for (int i = 0; i < emitter->indent; i++) fprintf(emitter->out, "    ");
}

static void emitEscapedString(FILE *out, const char *rawText) {
    fputc('"', out);
    for (int i = 0; rawText[i]; i++) {
        if (rawText[i] == '\\') fputs("\\\\", out);
        else if (rawText[i] == '"') fputs("\\\"", out);
        else if (rawText[i] == '\n') fputs("\\n", out);
        else if (rawText[i] == '\r') fputs("\\r", out);
        else if (rawText[i] == '\t') fputs("\\t", out);
        else fputc(rawText[i], out);
    }
    fputc('"', out);
}

static bool isValidIdentSpan(const char *start, int len) {
    if (len <= 0) return false;
    if (!isalpha((unsigned char)start[0]) && start[0] != '_') return false;
    for (int i = 1; i < len; i++) {
        if (!isalnum((unsigned char)start[i]) && start[i] != '_') return false;
    }
    return true;
}

static bool isValidInterpExpr(const char *start, int len) {
    const char *dot = memchr(start, '.', (size_t)len);
    if (!dot) return isValidIdentSpan(start, len);
    int leftLen = (int)(dot - start);
    int rightLen = len - leftLen - 1;
    return isValidIdentSpan(start, leftLen) && isValidIdentSpan(dot + 1, rightLen);
}

static Stmt* findFunctionStmt(Emitter *emitter, const char *name) {
    for (int i = 0; i < emitter->stmtCount; i++) {
        if (emitter->allStmts[i]->type == StmtFunction &&
            emitter->allStmts[i]->as.function.body != NULL &&
            strcmp(emitter->allStmts[i]->as.function.name, name) == 0) {
            return emitter->allStmts[i];
        }
    }
    return NULL;
}

static void emitExpr(Emitter *emitter, Node *node);

static void emitInterpolatedPrintf(Emitter *emitter, Node *node) {
    char *raw = node->as.call.args[0]->as.literal.value;
    CharBuffer fmt;
    charBufferInit(&fmt);

    char **vars = NULL;
    int varCount = 0;

    for (int i = 0; raw[i]; i++) {
        if (raw[i] == '<') {
            int j = i + 1;
            while (raw[j] != '>' && raw[j] != '\0') j++;
            if (raw[j] == '>' && isValidInterpExpr(raw + i + 1, j - i - 1)) {
                int len = j - i - 1;
                char *vname = malloc((size_t)len + 1);
                memcpy(vname, raw + i + 1, (size_t)len);
                vname[len] = '\0';
                vars = realloc(vars, (size_t)(varCount + 1) * sizeof(char*));
                vars[varCount++] = vname;

                charBufferPush(&fmt, '%');
                charBufferPush(&fmt, 's');
                i = j;
                continue;
            }
        }
        if (raw[i] == '%') {
            charBufferPush(&fmt, '%');
            charBufferPush(&fmt, '%');
        } else if (raw[i] == '\n') {
            charBufferPush(&fmt, '\\');
            charBufferPush(&fmt, 'n');
        } else if (raw[i] == '\r') {
            charBufferPush(&fmt, '\\');
            charBufferPush(&fmt, 'r');
        } else if (raw[i] == '\t') {
            charBufferPush(&fmt, '\\');
            charBufferPush(&fmt, 't');
        } else if (raw[i] == '"') {
            charBufferPush(&fmt, '\\');
            charBufferPush(&fmt, '"');
        } else if (raw[i] == '\\') {
            charBufferPush(&fmt, '\\');
            charBufferPush(&fmt, '\\');
        } else {
            charBufferPush(&fmt, raw[i]);
        }
    }
    charBufferPush(&fmt, '\\');
    charBufferPush(&fmt, 'n');

    if (node->as.call.argCount > 1) {
        fprintf(emitter->out, "(");
        for (int i = 1; i < node->as.call.argCount; i++) {
            fprintf(emitter->out, "(void)");
            emitExpr(emitter, node->as.call.args[i]);
            fprintf(emitter->out, ", ");
        }
    }

    fprintf(emitter->out, "printf(\"%s\"", fmt.data);
    for (int i = 0; i < varCount; i++) {
        char *dot = strchr(vars[i], '.');
        if (dot) {
            *dot = '\0';
            fprintf(emitter->out, ", sppToCstr(sppStructGet(%s, \"%s\"))", vars[i], dot + 1);
        } else {
            fprintf(emitter->out, ", sppToCstr(%s)", vars[i]);
        }
        free(vars[i]);
    }
    free(vars);
    free(fmt.data);
    fprintf(emitter->out, ")");

    if (node->as.call.argCount > 1) {
        fprintf(emitter->out, ")");
    }
}

static void emitExpr(Emitter *emitter, Node *node) {
    if (!node) return;
    switch (node->type) {
        case NodeLiteral:
            if (node->as.literal.kind == TokenIntLit) fprintf(emitter->out, "sppInt(%sLL)", node->as.literal.value);
            else if (node->as.literal.kind == TokenFloatLit) fprintf(emitter->out, "sppFloat(%s)", node->as.literal.value);
            else if (node->as.literal.kind == TokenBool) fprintf(emitter->out, "sppBool(%s)", strcmp(node->as.literal.value, "1") == 0 ? "true" : "false");
            else if (node->as.literal.kind == TokenNil) fprintf(emitter->out, "sppNil()");
            else if (node->as.literal.kind == TokenRawStrLit || node->as.literal.kind == TokenStrLit) {
                fprintf(emitter->out, "sppStr(");
                emitEscapedString(emitter->out, node->as.literal.value);
                fprintf(emitter->out, ")");
            }
            break;
        case NodeVariable:
            fprintf(emitter->out, "%s", node->as.variable.name);
            break;
        case NodeUnary:
            if (node->as.unary.opCode == TokenRun || node->as.unary.opCode == TokenInquire || node->as.unary.opCode == TokenPlus) {
                emitExpr(emitter, node->as.unary.operand);
            } else if (node->as.unary.opCode == TokenNot) {
                fprintf(emitter->out, "sppBool(!sppIsTruthy(");
                emitExpr(emitter, node->as.unary.operand);
                fprintf(emitter->out, "))");
            } else if (node->as.unary.opCode == TokenBitNot) {
                fprintf(emitter->out, "sppBitNot(");
                emitExpr(emitter, node->as.unary.operand);
                fprintf(emitter->out, ")");
            } else if (node->as.unary.opCode == TokenMinus) {
                fprintf(emitter->out, "sppSub(sppInt(0), ");
                emitExpr(emitter, node->as.unary.operand);
                fprintf(emitter->out, ")");
            } else if (node->as.unary.opCode == TokenInc) {
                fprintf(emitter->out, "(");
                emitExpr(emitter, node->as.unary.operand);
                fprintf(emitter->out, " = sppAdd(");
                emitExpr(emitter, node->as.unary.operand);
                fprintf(emitter->out, ", sppInt(1)))");
            } else if (node->as.unary.opCode == TokenDec) {
                fprintf(emitter->out, "(");
                emitExpr(emitter, node->as.unary.operand);
                fprintf(emitter->out, " = sppSub(");
                emitExpr(emitter, node->as.unary.operand);
                fprintf(emitter->out, ", sppInt(1)))");
            }
            break;
        case NodePostfix:
            if (node->as.postfix.opCode == TokenInc) {
                fprintf(emitter->out, "(");
                emitExpr(emitter, node->as.postfix.operand);
                fprintf(emitter->out, " = sppAdd(");
                emitExpr(emitter, node->as.postfix.operand);
                fprintf(emitter->out, ", sppInt(1)))");
            } else if (node->as.postfix.opCode == TokenDec) {
                fprintf(emitter->out, "(");
                emitExpr(emitter, node->as.postfix.operand);
                fprintf(emitter->out, " = sppSub(");
                emitExpr(emitter, node->as.postfix.operand);
                fprintf(emitter->out, ", sppInt(1)))");
            }
            break;
        case NodeBinary:
            if (node->as.binary.opCode == TokenAssign) {
                if (node->as.binary.left->type == NodeIndex) {
                    fprintf(emitter->out, "sppArraySetIndex(&");
                    emitExpr(emitter, node->as.binary.left->as.index.object);
                    fprintf(emitter->out, ", ");
                    emitExpr(emitter, node->as.binary.left->as.index.index);
                    fprintf(emitter->out, ", ");
                    emitExpr(emitter, node->as.binary.right);
                    fprintf(emitter->out, ")");
                } else if (node->as.binary.left->type == NodeMemberAccess) {
                    fprintf(emitter->out, "sppStructSet(&");
                    emitExpr(emitter, node->as.binary.left->as.memberAccess.object);
                    fprintf(emitter->out, ", \"%s\", ", node->as.binary.left->as.memberAccess.field);
                    emitExpr(emitter, node->as.binary.right);
                    fprintf(emitter->out, ")");
                } else {
                    emitExpr(emitter, node->as.binary.left);
                    fprintf(emitter->out, " = ");
                    if (node->as.binary.right->type == NodeVariable || node->as.binary.right->type == NodeMemberAccess) {
                        fprintf(emitter->out, "sppClone(");
                        emitExpr(emitter, node->as.binary.right);
                        fprintf(emitter->out, ")");
                    } else {
                        emitExpr(emitter, node->as.binary.right);
                    }
                }
            } else if (node->as.binary.opCode == TokenPlusAssign || node->as.binary.opCode == TokenMinusAssign ||
                       node->as.binary.opCode == TokenStarAssign || node->as.binary.opCode == TokenSlashAssign ||
                       node->as.binary.opCode == TokenPercentAssign || node->as.binary.opCode == TokenBitAndAssign ||
                       node->as.binary.opCode == TokenBitOrAssign || node->as.binary.opCode == TokenBitXorAssign ||
                       node->as.binary.opCode == TokenShlAssign || node->as.binary.opCode == TokenShrAssign) {
                const char *fn = "sppAdd";
                switch (node->as.binary.opCode) {
                    case TokenPlusAssign: fn = "sppAdd"; break;
                    case TokenMinusAssign: fn = "sppSub"; break;
                    case TokenStarAssign: fn = "sppMul"; break;
                    case TokenSlashAssign: fn = "sppDiv"; break;
                    case TokenPercentAssign: fn = "sppMod"; break;
                    case TokenBitAndAssign: fn = "sppBitAnd"; break;
                    case TokenBitOrAssign: fn = "sppBitOr"; break;
                    case TokenBitXorAssign: fn = "sppBitXor"; break;
                    case TokenShlAssign: fn = "sppShl"; break;
                    case TokenShrAssign: fn = "sppShr"; break;
                    default: break;
                }
                emitExpr(emitter, node->as.binary.left);
                fprintf(emitter->out, " = %s(", fn);
                emitExpr(emitter, node->as.binary.left);
                fprintf(emitter->out, ", ");
                emitExpr(emitter, node->as.binary.right);
                fprintf(emitter->out, ")");
            } else {
                const char *fn = "sppAdd";
                switch (node->as.binary.opCode) {
                    case TokenPlus: fn = "sppAdd"; break;
                    case TokenMinus: fn = "sppSub"; break;
                    case TokenStar: fn = "sppMul"; break;
                    case TokenSlash: fn = "sppDiv"; break;
                    case TokenPercent: fn = "sppMod"; break;
                    case TokenBitAnd: fn = "sppBitAnd"; break;
                    case TokenBitOr: fn = "sppBitOr"; break;
                    case TokenBitXor: fn = "sppBitXor"; break;
                    case TokenShl: fn = "sppShl"; break;
                    case TokenShr: fn = "sppShr"; break;
                    case TokenEq: fn = "sppEq"; break;
                    case TokenNeq: fn = "sppNeq"; break;
                    case TokenLt: fn = "sppLt"; break;
                    case TokenLte: fn = "sppLte"; break;
                    case TokenGt: fn = "sppGt"; break;
                    case TokenGte: fn = "sppGte"; break;
                    case TokenAnd:
                        fprintf(emitter->out, "sppBool(sppIsTruthy(");
                        emitExpr(emitter, node->as.binary.left);
                        fprintf(emitter->out, ") && sppIsTruthy(");
                        emitExpr(emitter, node->as.binary.right);
                        fprintf(emitter->out, "))");
                        return;
                    case TokenOr:
                        fprintf(emitter->out, "sppBool(sppIsTruthy(");
                        emitExpr(emitter, node->as.binary.left);
                        fprintf(emitter->out, ") || sppIsTruthy(");
                        emitExpr(emitter, node->as.binary.right);
                        fprintf(emitter->out, "))");
                        return;
                    default: break;
                }
                fprintf(emitter->out, "%s(", fn);
                emitExpr(emitter, node->as.binary.left);
                fprintf(emitter->out, ", ");
                emitExpr(emitter, node->as.binary.right);
                fprintf(emitter->out, ")");
            }
            break;
        case NodeMemberAccess:
            fprintf(emitter->out, "sppStructGet(");
            emitExpr(emitter, node->as.memberAccess.object);
            fprintf(emitter->out, ", \"%s\")", node->as.memberAccess.field);
            break;
        case NodeCall:
            if (strcmp(node->as.call.callee, "printf") == 0 && node->as.call.argCount > 0 &&
                node->as.call.args[0]->type == NodeLiteral &&
                (node->as.call.args[0]->as.literal.kind == TokenStrLit || node->as.call.args[0]->as.literal.kind == TokenRawStrLit)) {
                emitInterpolatedPrintf(emitter, node);
            } else if (strcmp(node->as.call.callee, "getUserInput") == 0) {
                fprintf(emitter->out, "sppGetUserInput(");
                if (node->as.call.argCount > 0) emitExpr(emitter, node->as.call.args[0]);
                else fprintf(emitter->out, "sppStr(\"\")");
                fprintf(emitter->out, ")");
            } else if (strcmp(node->as.call.callee, "sqrt") == 0 && node->as.call.argCount >= 1) {
                fprintf(emitter->out, "sppSqrt(");
                emitExpr(emitter, node->as.call.args[0]);
                fprintf(emitter->out, ")");
            } else if (strcmp(node->as.call.callee, "sppStructSet") == 0 && node->as.call.argCount >= 3) {
                fprintf(emitter->out, "sppStructSet(&");
                emitExpr(emitter, node->as.call.args[0]);
                fprintf(emitter->out, ", sppToCstr(");
                emitExpr(emitter, node->as.call.args[1]);
                fprintf(emitter->out, "), ");
                emitExpr(emitter, node->as.call.args[2]);
                fprintf(emitter->out, ")");
            } else if (strcmp(node->as.call.callee, "sppStructGet") == 0 && node->as.call.argCount >= 2) {
                fprintf(emitter->out, "sppStructGet(");
                emitExpr(emitter, node->as.call.args[0]);
                fprintf(emitter->out, ", sppToCstr(");
                emitExpr(emitter, node->as.call.args[1]);
                fprintf(emitter->out, "))");
            } else if (strcmp(node->as.call.callee, "concat") == 0 && node->as.call.argCount >= 2) {
                fprintf(emitter->out, "sppConcat(&");
                emitExpr(emitter, node->as.call.args[0]);
                fprintf(emitter->out, ", ");
                emitExpr(emitter, node->as.call.args[1]);
                fprintf(emitter->out, ")");
            } else if (strcmp(node->as.call.callee, "readfs") == 0) {
                fprintf(emitter->out, "sppReadfs(");
                emitExpr(emitter, node->as.call.args[0]);
                fprintf(emitter->out, ", ");
                if (node->as.call.argCount > 1) emitExpr(emitter, node->as.call.args[1]);
                else fprintf(emitter->out, "sppRange(0, -1)");
                fprintf(emitter->out, ")");
            } else if (strcmp(node->as.call.callee, "writefs") == 0) {
                fprintf(emitter->out, "sppWritefs(");
                emitExpr(emitter, node->as.call.args[0]);
                fprintf(emitter->out, ", ");
                emitExpr(emitter, node->as.call.args[1]);
                fprintf(emitter->out, ", ");
                emitExpr(emitter, node->as.call.args[2]);
                fprintf(emitter->out, ")");
            } else if (strcmp(node->as.call.callee, "openfs") == 0) {
                fprintf(emitter->out, "sppOpenfs(");
                emitExpr(emitter, node->as.call.args[0]);
                fprintf(emitter->out, ", ");
                if (node->as.call.argCount > 1) emitExpr(emitter, node->as.call.args[1]);
                else fprintf(emitter->out, "sppStr(\"\")");
                fprintf(emitter->out, ")");
            } else {
                Stmt *targetFn = findFunctionStmt(emitter, node->as.call.callee);
                if (targetFn) {
                    int paramCount = targetFn->as.function.paramCount;
                    Node **resolved = calloc((size_t)paramCount, sizeof(Node*));
                    int posIdx = 0;
                    for (int a = 0; a < node->as.call.argCount; a++) {
                        if (node->as.call.argNames[a]) {
                            for (int p = 0; p < paramCount; p++) {
                                if (strcmp(targetFn->as.function.paramNames[p], node->as.call.argNames[a]) == 0) {
                                    resolved[p] = node->as.call.args[a];
                                    break;
                                }
                            }
                        } else {
                            while (posIdx < paramCount && resolved[posIdx] != NULL) posIdx++;
                            if (posIdx < paramCount) resolved[posIdx++] = node->as.call.args[a];
                        }
                    }
                    fprintf(emitter->out, "%s(", node->as.call.callee);
                    for (int p = 0; p < paramCount; p++) {
                        Node *argToEmit = resolved[p] ? resolved[p] : targetFn->as.function.paramDefaults[p];
                        if (argToEmit) emitExpr(emitter, argToEmit);
                        else fprintf(emitter->out, "sppNil()");
                        if (p < paramCount - 1) fprintf(emitter->out, ", ");
                    }
                    fprintf(emitter->out, ")");
                    free(resolved);
                } else {
                    fprintf(emitter->out, "%s(", node->as.call.callee);
                    for (int i = 0; i < node->as.call.argCount; i++) {
                        emitExpr(emitter, node->as.call.args[i]);
                        if (i < node->as.call.argCount - 1) fprintf(emitter->out, ", ");
                    }
                    fprintf(emitter->out, ")");
                }
            }
            break;
        case NodeMethod:
            if (strcmp(node->as.method.method, "amend") == 0) {
                fprintf(emitter->out, "sppArrayAmend(&");
                emitExpr(emitter, node->as.method.object);
                fprintf(emitter->out, ", ");
                emitExpr(emitter, node->as.method.args[0]);
                fprintf(emitter->out, ")");
            } else if (strcmp(node->as.method.method, "amendToIndex") == 0) {
                fprintf(emitter->out, "sppArrayAmendToIndex(&");
                emitExpr(emitter, node->as.method.object);
                fprintf(emitter->out, ", ");
                emitExpr(emitter, node->as.method.args[0]);
                fprintf(emitter->out, ", ");
                emitExpr(emitter, node->as.method.args[1]);
                fprintf(emitter->out, ")");
            } else if (strcmp(node->as.method.method, "removeLast") == 0) {
                fprintf(emitter->out, "sppArrayRemoveLast(&");
                emitExpr(emitter, node->as.method.object);
                fprintf(emitter->out, ")");
            } else if (strcmp(node->as.method.method, "removeByIndex") == 0) {
                fprintf(emitter->out, "sppArrayRemoveByIndex(&");
                emitExpr(emitter, node->as.method.object);
                fprintf(emitter->out, ", ");
                emitExpr(emitter, node->as.method.args[0]);
                fprintf(emitter->out, ")");
            } else if (strcmp(node->as.method.method, "purge") == 0) {
                fprintf(emitter->out, "sppArrayPurge(&");
                emitExpr(emitter, node->as.method.object);
                fprintf(emitter->out, ", ");
                emitExpr(emitter, node->as.method.args[0]);
                fprintf(emitter->out, ")");
            } else if (strcmp(node->as.method.method, "length") == 0) {
                fprintf(emitter->out, "sppLength(");
                emitExpr(emitter, node->as.method.object);
                fprintf(emitter->out, ")");
            } else if (strcmp(node->as.method.method, "getFromIndex") == 0) {
                fprintf(emitter->out, "sppGetFromIndex(");
                emitExpr(emitter, node->as.method.object);
                fprintf(emitter->out, ", ");
                emitExpr(emitter, node->as.method.args[0]);
                fprintf(emitter->out, ")");
            } else if (strcmp(node->as.method.method, "getIndexFromElement") == 0) {
                fprintf(emitter->out, "sppFindIndex(");
                emitExpr(emitter, node->as.method.object);
                fprintf(emitter->out, ", ");
                emitExpr(emitter, node->as.method.args[0]);
                fprintf(emitter->out, ")");
            } else if (strcmp(node->as.method.method, "merge") == 0) {
                fprintf(emitter->out, "sppMerge(");
                emitExpr(emitter, node->as.method.object);
                fprintf(emitter->out, ", ");
                emitExpr(emitter, node->as.method.args[0]);
                fprintf(emitter->out, ")");
            } else if (strcmp(node->as.method.method, "intersect") == 0) {
                fprintf(emitter->out, "sppIntersect(");
                emitExpr(emitter, node->as.method.object);
                fprintf(emitter->out, ", ");
                emitExpr(emitter, node->as.method.args[0]);
                fprintf(emitter->out, ")");
            } else if (strcmp(node->as.method.method, "split") == 0) {
                fprintf(emitter->out, "sppStrSplit(");
                emitExpr(emitter, node->as.method.object);
                fprintf(emitter->out, ", ");
                emitExpr(emitter, node->as.method.args[0]);
                fprintf(emitter->out, ")");
            } else if (strcmp(node->as.method.method, "clone") == 0) {
                fprintf(emitter->out, "sppClone(");
                emitExpr(emitter, node->as.method.object);
                fprintf(emitter->out, ")");
            }
            break;
        case NodeArray:
            fprintf(emitter->out, "sppArrayVarargs(%d", node->as.array.count);
            for (int i = 0; i < node->as.array.count; i++) {
                fprintf(emitter->out, ", ");
                emitExpr(emitter, node->as.array.elements[i]);
            }
            fprintf(emitter->out, ")");
            break;
        case NodeRange:
            fprintf(emitter->out, "sppRange(sppToInt(");
            emitExpr(emitter, node->as.range.start);
            fprintf(emitter->out, "), sppToInt(");
            emitExpr(emitter, node->as.range.end);
            fprintf(emitter->out, "))");
            break;
        case NodeIndex:
            fprintf(emitter->out, "sppGetFromIndex(");
            emitExpr(emitter, node->as.index.object);
            fprintf(emitter->out, ", ");
            emitExpr(emitter, node->as.index.index);
            fprintf(emitter->out, ")");
            break;
        case NodeRawC:
            if (node->as.rawC.skipped) {
                fprintf(emitter->out, "/* runC skipped */ 0");
            } else {
                fprintf(emitter->out, "%s", node->as.rawC.code);
            }
            break;
        case NodeRawAsm:
            if (node->as.rawAsm.skipped) {
                fprintf(emitter->out, "/* runAsm skipped */ 0");
            } else if (node->as.rawAsm.hasStringLiterals) {
                fprintf(emitter->out, "__asm__ volatile (%s)", node->as.rawAsm.code);
            } else {
                fprintf(emitter->out, "__asm__ volatile (");
                emitEscapedString(emitter->out, node->as.rawAsm.code);
                fprintf(emitter->out, ")");
            }
            break;
    }
}

static void emitStmt(Emitter *emitter, Stmt *stmt) {
    if (!stmt) return;
    switch (stmt->type) {
        case StmtUsing:
        case StmtImport:
            break;
        case StmtStructDeclaration:
            fprintf(emitter->out, "static SppValue %s(void) {\n", stmt->as.structDecl.name);
            fprintf(emitter->out, "    SppValue s = sppStructCreate();\n");
            for (int i = 0; i < stmt->as.structDecl.fieldCount; i++) {
                fprintf(emitter->out, "    sppStructSet(&s, \"%s\", sppNil());\n", stmt->as.structDecl.fieldNames[i]);
            }
            fprintf(emitter->out, "    return s;\n}\n\n");
            break;
        case StmtFunction:
            if (!stmt->as.function.body) return;
            emitIndent(emitter);
            if (strcmp(stmt->as.function.name, "Main") == 0) {
                fprintf(emitter->out, "int main(int argc, char **argv) {\n");
                emitter->indent++;
                emitIndent(emitter);
                fprintf(emitter->out, "sppGlobalArgc = argc; sppGlobalArgv = argv;\n");
                emitIndent(emitter);
                fprintf(emitter->out, "atexit(sppGcFreeAll);\n");
                emitIndent(emitter);
                fprintf(emitter->out, "sppInitGlobals();\n");
                emitIndent(emitter);
                fprintf(emitter->out, "int savedGcRoot = gcRootCount;\n");
                if (stmt->as.function.body->type == StmtScope) {
                    for (int i = 0; i < stmt->as.function.body->as.scope.count; i++) {
                        emitStmt(emitter, stmt->as.function.body->as.scope.body[i]);
                    }
                } else {
                    emitStmt(emitter, stmt->as.function.body);
                }
                emitIndent(emitter);
                fprintf(emitter->out, "sppGcPopTo(savedGcRoot);\n");
                emitter->indent--;
                emitIndent(emitter);
                fprintf(emitter->out, "}\n");
            } else {
                if (stmt->isPrivate) fprintf(emitter->out, "static ");
                fprintf(emitter->out, "SppValue %s(", stmt->as.function.name);
                for (int i = 0; i < stmt->as.function.paramCount; i++) {
                    fprintf(emitter->out, "SppValue %s", stmt->as.function.paramNames[i]);
                    if (i < stmt->as.function.paramCount - 1) fprintf(emitter->out, ", ");
                }
                fprintf(emitter->out, ") {\n");
                emitter->indent++;
                emitIndent(emitter);
                fprintf(emitter->out, "int savedGcRoot = gcRootCount;\n");
                for (int i = 0; i < stmt->as.function.paramCount; i++) {
                    emitIndent(emitter);
                    fprintf(emitter->out, "sppGcPushRoot(&%s);\n", stmt->as.function.paramNames[i]);
                }
                if (stmt->as.function.body->type == StmtScope) {
                    for (int i = 0; i < stmt->as.function.body->as.scope.count; i++) {
                        emitStmt(emitter, stmt->as.function.body->as.scope.body[i]);
                    }
                } else {
                    emitStmt(emitter, stmt->as.function.body);
                }
                emitIndent(emitter);
                fprintf(emitter->out, "sppGcPopTo(savedGcRoot);\n");
                emitIndent(emitter);
                fprintf(emitter->out, "return sppNil();\n");
                emitter->indent--;
                emitIndent(emitter);
                fprintf(emitter->out, "}\n\n");
            }
            break;
        case StmtDeclaration:
            emitIndent(emitter);
            fprintf(emitter->out, "SppValue %s = ", stmt->as.declaration.name);
            if (stmt->as.declaration.init) {
                if (stmt->as.declaration.init->type == NodeVariable || stmt->as.declaration.init->type == NodeMemberAccess) {
                    fprintf(emitter->out, "sppClone(");
                    emitExpr(emitter, stmt->as.declaration.init);
                    fprintf(emitter->out, ")");
                } else {
                    emitExpr(emitter, stmt->as.declaration.init);
                }
            } else {
                fprintf(emitter->out, "sppNil()");
            }
            fprintf(emitter->out, "; sppGcPushRoot(&%s); sppGcSafePoint();\n", stmt->as.declaration.name);
            break;
        case StmtOverwrite:
            emitIndent(emitter);
            fprintf(emitter->out, "%s = ", stmt->as.overwrite.name);
            if (stmt->as.overwrite.forcedType != TokenUndef) {
                const char *targetType = "SppInt";
                if (stmt->as.overwrite.forcedType == TokenFloat) targetType = "SppFloat";
                else if (stmt->as.overwrite.forcedType == TokenStr) targetType = "SppStr";
                else if (stmt->as.overwrite.forcedType == TokenBool) targetType = "SppBool";
                else if (stmt->as.overwrite.forcedType == TokenPath) targetType = "SppPath";
                else if (stmt->as.overwrite.forcedType == TokenArray) targetType = "SppArrayType";
                fprintf(emitter->out, "sppCast(");
                emitExpr(emitter, stmt->as.overwrite.value);
                fprintf(emitter->out, ", %s)", targetType);
            } else {
                emitExpr(emitter, stmt->as.overwrite.value);
            }
            fprintf(emitter->out, "; sppGcSafePoint();\n");
            break;
        case StmtGlobal:
            break;
        case StmtExpression:
            emitIndent(emitter);
            emitExpr(emitter, stmt->as.expression.expr);
            fprintf(emitter->out, "; sppGcSafePoint();\n");
            break;
        case StmtConditional:
            emitIndent(emitter);
            fprintf(emitter->out, "if (sppIsTruthy(");
            emitExpr(emitter, stmt->as.conditional.cond);
            fprintf(emitter->out, ")) ");
            emitStmt(emitter, stmt->as.conditional.thenBranch);
            if (stmt->as.conditional.elseBranch) {
                emitIndent(emitter);
                fprintf(emitter->out, "else ");
                emitStmt(emitter, stmt->as.conditional.elseBranch);
            }
            break;
        case StmtWhile: {
            int depth = ++emitter->loopDepth;
            emitIndent(emitter);
            fprintf(emitter->out, "{\n");
            emitter->indent++;
            emitIndent(emitter);
            fprintf(emitter->out, "int sppLoopGcRoot_%d = gcRootCount;\n", depth);
            if (stmt->as.whileLoop.init) {
                emitStmt(emitter, stmt->as.whileLoop.init);
            }
            emitIndent(emitter);
            fprintf(emitter->out, "int sppIterGcRoot_%d = gcRootCount;\n", depth);
            emitIndent(emitter);
            fprintf(emitter->out, "while (sppIsTruthy(");
            emitExpr(emitter, stmt->as.whileLoop.cond);
            fprintf(emitter->out, ")) {\n");
            emitter->indent++;
            emitIndent(emitter);
            fprintf(emitter->out, "sppGcPopTo(sppIterGcRoot_%d);\n", depth);
            emitStmt(emitter, stmt->as.whileLoop.body);
            emitIndent(emitter);
            fprintf(emitter->out, "sppGcPopTo(sppIterGcRoot_%d);\n", depth);
            emitter->indent--;
            emitIndent(emitter);
            fprintf(emitter->out, "}\n");
            emitIndent(emitter);
            fprintf(emitter->out, "sppGcPopTo(sppLoopGcRoot_%d);\n", depth);
            emitter->indent--;
            emitIndent(emitter);
            fprintf(emitter->out, "}\n");
            emitter->loopDepth--;
            break;
        }
        case StmtFor: {
            int depth = ++emitter->loopDepth;
            emitIndent(emitter);
            fprintf(emitter->out, "{\n");
            emitter->indent++;
            emitIndent(emitter);
            fprintf(emitter->out, "int sppLoopGcRoot_%d = gcRootCount;\n", depth);
            if (stmt->as.forLoop.init) emitStmt(emitter, stmt->as.forLoop.init);
            emitIndent(emitter);
            fprintf(emitter->out, "int sppIterGcRoot_%d = gcRootCount;\n", depth);
            emitIndent(emitter);
            fprintf(emitter->out, "for (; ");
            if (stmt->as.forLoop.cond) {
                fprintf(emitter->out, "sppIsTruthy(");
                emitExpr(emitter, stmt->as.forLoop.cond);
                fprintf(emitter->out, ")");
            }
            fprintf(emitter->out, "; ");
            if (stmt->as.forLoop.step) emitExpr(emitter, stmt->as.forLoop.step);
            fprintf(emitter->out, ") {\n");
            emitter->indent++;
            emitIndent(emitter);
            fprintf(emitter->out, "sppGcPopTo(sppIterGcRoot_%d);\n", depth);
            emitStmt(emitter, stmt->as.forLoop.body);
            emitIndent(emitter);
            fprintf(emitter->out, "sppGcPopTo(sppIterGcRoot_%d);\n", depth);
            emitter->indent--;
            emitIndent(emitter);
            fprintf(emitter->out, "}\n");
            emitIndent(emitter);
            fprintf(emitter->out, "sppGcPopTo(sppLoopGcRoot_%d);\n", depth);
            emitter->indent--;
            emitIndent(emitter);
            fprintf(emitter->out, "}\n");
            emitter->loopDepth--;
            break;
        }
        case StmtBreak:
            emitIndent(emitter);
            if (emitter->loopDepth > 0) {
                fprintf(emitter->out, "{ sppGcPopTo(sppLoopGcRoot_%d); break; }\n", emitter->loopDepth);
            } else {
                fprintf(emitter->out, "break;\n");
            }
            break;
        case StmtContinue:
            emitIndent(emitter);
            if (emitter->loopDepth > 0) {
                fprintf(emitter->out, "{ sppGcPopTo(sppIterGcRoot_%d); continue; }\n", emitter->loopDepth);
            } else {
                fprintf(emitter->out, "continue;\n");
            }
            break;
        case StmtReturn:
            emitIndent(emitter);
            fprintf(emitter->out, "{ SppValue retVal = ");
            if (stmt->as.returnStmt.value) emitExpr(emitter, stmt->as.returnStmt.value);
            else fprintf(emitter->out, "sppNil()");
            fprintf(emitter->out, "; sppGcPopTo(savedGcRoot); return retVal; }\n");
            break;
        case StmtScope:
            fprintf(emitter->out, "{\n");
            emitter->indent++;
            emitIndent(emitter);
            fprintf(emitter->out, "int scopeGcRoot = gcRootCount;\n");
            for (int i = 0; i < stmt->as.scope.count; i++) emitStmt(emitter, stmt->as.scope.body[i]);
            emitIndent(emitter);
            fprintf(emitter->out, "sppGcPopTo(scopeGcRoot); sppGcSafePoint();\n");
            emitter->indent--;
            emitIndent(emitter);
            fprintf(emitter->out, "}\n");
            break;
        case StmtAttempt:
            emitIndent(emitter);
            fprintf(emitter->out, "{\n");
            emitter->indent++;
            emitIndent(emitter);
            fprintf(emitter->out, "jmp_buf localBuf; jmp_buf *prevBuf = sppActiveJumpBuffer;\n");
            emitIndent(emitter);
            fprintf(emitter->out, "volatile int attemptGcRoot = gcRootCount;\n");
            emitIndent(emitter);
            fprintf(emitter->out, "sppActiveJumpBuffer = &localBuf;\n");
            emitIndent(emitter);
            fprintf(emitter->out, "if (setjmp(localBuf) == 0) {\n");
            emitter->indent++;
            emitStmt(emitter, stmt->as.attempt.tryBlock);
            emitIndent(emitter);
            fprintf(emitter->out, "sppActiveJumpBuffer = prevBuf;\n");
            emitter->indent--;
            emitIndent(emitter);
            fprintf(emitter->out, "} else {\n");
            emitter->indent++;
            emitIndent(emitter);
            fprintf(emitter->out, "sppActiveJumpBuffer = prevBuf;\n");
            emitIndent(emitter);
            fprintf(emitter->out, "sppGcPopTo(attemptGcRoot);\n");
            emitStmt(emitter, stmt->as.attempt.catchBlock);
            emitter->indent--;
            emitIndent(emitter);
            fprintf(emitter->out, "}\n");
            emitter->indent--;
            emitIndent(emitter);
            fprintf(emitter->out, "}\n");
            break;
        case StmtSabotage:
            emitIndent(emitter);
            fprintf(emitter->out, "sppSabotage(");
            emitExpr(emitter, stmt->as.sabotage.errorExpr);
            fprintf(emitter->out, ");\n");
            break;
        case StmtExit:
            emitIndent(emitter);
            fprintf(emitter->out, "exit(");
            if (stmt->as.exitStmt.codeExpr) {
                fprintf(emitter->out, "(int)sppToInt(");
                emitExpr(emitter, stmt->as.exitStmt.codeExpr);
                fprintf(emitter->out, ")");
            } else {
                fprintf(emitter->out, "0");
            }
            fprintf(emitter->out, ");\n");
            break;
    }
}

bool emitProgram(FILE *out, Stmt **stmts, int count, char **error) {
    fprintf(out, "%s", sppRuntimeTypes);
    fprintf(out, "%s", getGcRuntimeCode());
    fprintf(out, "%s", sppRuntimeFunctions);
    emitStdlibRuntime(out);

    for (int i = 0; i < count; i++) {
        if (stmts[i]->type == StmtFunction &&
            stmts[i]->as.function.body != NULL &&
            strcmp(stmts[i]->as.function.name, "Main") != 0) {
            if (stmts[i]->isPrivate) fprintf(out, "static ");
            fprintf(out, "SppValue %s(", stmts[i]->as.function.name);
            for (int p = 0; p < stmts[i]->as.function.paramCount; p++) {
                fprintf(out, "SppValue %s", stmts[i]->as.function.paramNames[p]);
                if (p < stmts[i]->as.function.paramCount - 1) fprintf(out, ", ");
            }
            fprintf(out, ");\n");
        }
    }
    fprintf(out, "\n");

    for (int i = 0; i < count; i++) {
        if (stmts[i]->type == StmtDeclaration) {
            if (stmts[i]->isPrivate) fprintf(out, "static ");
            fprintf(out, "SppValue %s;\n", stmts[i]->as.declaration.name);
        }
    }
    fprintf(out, "\n");

    Emitter emitter = { out, 0, 0, stmts, count };
    fprintf(out, "static void sppInitGlobals(void) {\n");
    emitter.indent++;
    for (int i = 0; i < count; i++) {
        if (stmts[i]->type == StmtDeclaration) {
            emitIndent(&emitter);
            fprintf(out, "%s = ", stmts[i]->as.declaration.name);
            if (stmts[i]->as.declaration.init) {
                emitExpr(&emitter, stmts[i]->as.declaration.init);
            } else {
                fprintf(out, "sppNil()");
            }
            fprintf(out, "; sppGcAddGlobal(&%s);\n", stmts[i]->as.declaration.name);
        }
    }
    emitter.indent--;
    fprintf(out, "}\n\n");

    bool hasMain = false;
    for (int i = 0; i < count; i++) {
        if (stmts[i]->type == StmtFunction || stmts[i]->type == StmtStructDeclaration) {
            emitStmt(&emitter, stmts[i]);
            if (stmts[i]->type == StmtFunction && strcmp(stmts[i]->as.function.name, "Main") == 0) hasMain = true;
        }
    }

    if (!hasMain) {
        *error = strdup("no 'declare function Main()' found");
        return false;
    }
    return true;
}