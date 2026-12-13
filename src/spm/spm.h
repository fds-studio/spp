/*
(C) 2026 github.com/fds-studio @ FDS
This program is licensed under AGPLv3 terms
SPDX-License-Identifier: AGPL-3.0-only
*/

#ifndef SPM_H
#define SPM_H

#ifdef _WIN32
#ifndef _CRT_SECURE_NO_WARNINGS
#define _CRT_SECURE_NO_WARNINGS
#endif
#ifndef _CRT_NONSTDC_NO_DEPRECATE
#define _CRT_NONSTDC_NO_DEPRECATE
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <aclapi.h>
#include <direct.h>
#include <io.h>
#else
#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif
#ifndef _XOPEN_SOURCE
#define _XOPEN_SOURCE 700
#endif
#include <dirent.h>
#include <fcntl.h>
#include <sys/wait.h>
#include <termios.h>
#include <unistd.h>
#endif

#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <math.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <time.h>

#if defined(__APPLE__)
#include <mach-o/dyld.h>
#endif

#ifndef PATH_MAX
#define PATH_MAX 4096
#endif

#ifdef _WIN32
#define SPM_EXE_EXT ".exe"
#define SPM_RUN_PREFIX ""
#define SPM_PATH_SEP "\\"
#define SPM_ENV_PATH_DELIM ";"
#else
#define SPM_EXE_EXT ""
#define SPM_RUN_PREFIX "./"
#define SPM_PATH_SEP "/"
#define SPM_ENV_PATH_DELIM ":"
#endif

#define SPM_MAX_ENTRIES 64
#define SPM_PATH_BUF 4096
#define SPM_LARGE_BUF 8192
#define SPM_MAX_ARCHIVE_BYTES (64u * 1024u * 1024u)

typedef enum {
    LogFatal = 0,
    LogError = 1,
    LogWarn = 2,
    LogInfo = 3,
    LogDebug = 4,
    LogTrace = 5
} SpmLogLevel;

typedef struct {
    char **items;
    int count;
    int capacity;
} ArgList;

typedef struct {
    char key[64];
    char value[256];
} ConfigPair;

typedef struct {
    char name[128];
    char version[64];
    char registryUrl[256];
    char libs[SPM_MAX_ENTRIES][64];
    int libCount;
    ConfigPair scripts[SPM_MAX_ENTRIES];
    int scriptCount;
    ConfigPair deps[SPM_MAX_ENTRIES];
    int depCount;
    ConfigPair devDeps[SPM_MAX_ENTRIES];
    int devDepCount;
    ConfigPair locals[SPM_MAX_ENTRIES];
    int localCount;
} SpmConfig;

typedef struct {
    char name[128];
    char type[16];
    char version[64];
    char source[1024];
    char checksum[80];
} LockPackage;

typedef struct {
    int version;
    LockPackage packages[SPM_MAX_ENTRIES * 2];
    int packageCount;
} LockFile;

typedef struct {
    char name[128];
    char version[64];
    char header[128];
    char sources[32][128];
    int sourceCount;
    char libs[32][64];
    int libCount;
    ConfigPair deps[SPM_MAX_ENTRIES];
    int depCount;
} SeManifest;

typedef struct {
    char names[SPM_MAX_ENTRIES * 2][64];
    char paths[SPM_MAX_ENTRIES * 2][SPM_PATH_BUF];
    int pkgCount;
    char libs[SPM_MAX_ENTRIES][64];
    int libCount;
} ResolvedGraph;

typedef struct {
    char pattern[256];
    bool negated;
    bool dirOnly;
    bool anchored;
} IgnoreRule;

typedef struct {
    IgnoreRule *rules;
    int count;
    int capacity;
} IgnoreList;

SpmLogLevel effectiveLogLevel(void);
bool shouldShowSubprocessOutput(void);
void logOut(SpmLogLevel level, const char *fmt, ...);
bool scanVerbosityFlags(int argc, char **argv);

void argListPush(ArgList *list, const char *arg);
void argListFree(ArgList *list);
int runSubprocess(char *const argv[], bool quiet);
int runSubprocessCapture(char *const argv[], char *outBuf, size_t outCap);

FILE* spmFopen(const char *path, const char *mode);
int spmRemove(const char *path);
bool spmRename(const char *srcPath, const char *dstPath);
bool spmIsDir(const char *path);
bool spmIsRegularFile(const char *path);
bool spmAccessExec(const char *path);
bool spmFullPath(const char *path, char *outPath, size_t maxLen);
bool spmRestrictOwner(const char *path);
bool spmGetExecutablePath(char *outPath, size_t maxLen);
void spmGetDefaultPrefix(char *outPrefix, size_t maxLen);
void spmGetDefaultCredentialsPath(char *outPath, size_t maxLen);
void spmReadSecretPrompt(const char *prompt, char *outBuf, size_t maxLen);
bool spmCollectSppFiles(const char *dirPath, char ***outFiles, int *outCount);

void loadSpmIgnore(const char *dirPath, IgnoreList *outList);
void freeIgnoreList(IgnoreList *list);
bool isPathIgnored(const IgnoreList *list, const char *relPath, const char *entryName, bool isDir);

void copyStr(char *dst, size_t dstCap, const char *src);
bool joinPath(char *dst, size_t dstCap, const char *a, const char *b);
bool joinPath3(char *dst, size_t dstCap, const char *a, const char *b, const char *c);
bool joinRelPath(char *dst, size_t dstCap, const char *relPrefix, const char *name);
void trimNewline(char *str);
bool startsWithIgnoreCase(const char *str, const char *prefix, size_t prefixLen);
bool isIdentifierChars(const char *str);
bool isSafeVersionStr(const char *str);
bool isSafeRelativeFile(const char *str);
bool isHttpUrl(const char *spec);
bool isUrlSpec(const char *spec);
const char* stripUrlPrefix(const char *spec);
bool isSafeHttpUrl(const char *url);

void ensureDirSingle(const char *path);
bool ensureDirRecursive(const char *path);
void removeDirRecursive(const char *dirPath);
bool copyFileBinary(const char *srcPath, const char *dstPath);
bool copyDirRecursive(const char *srcDir, const char *dstDir);
bool copyDirFiltered(const char *srcDir, const char *dstDir, const char *relPrefix, const IgnoreList *ignores);
void clearDirectoryContents(const char *dirPath);
long long nowMillis(void);

bool computeFileSha256(const char *filePath, char outHex[80]);
bool computeDirSha256(const char *dirPath, char outHex[80]);

bool matchesConstraint(const char *actualStr, const char *constraint);
void stripQuotes(const char *src, char *dest, size_t maxLen);
bool loadSpmConfig(SpmConfig *cfg, bool required);
bool upsertConfigSectionKey(const char *sectionName, const char *key, const char *value);

bool loadLockFile(LockFile *lock);
bool writeLockFile(const LockFile *lock);
const LockPackage* findLockPackage(const LockFile *lock, const char *name);
void upsertLockPackage(LockFile *lock, const LockPackage *entry);
bool verifyLockSync(const SpmConfig *cfg, const LockFile *lock);

bool readSeManifest(const char *seConfigPath, SeManifest *out);
void resolveCompilerPrefix(char *outPrefix, size_t maxLen);
void getGlobalModulesDir(char *outDir, size_t maxLen);
bool resolveStdPackagePath(const char *pkgName, char *outSePath, size_t maxLen, char *outVersion, size_t verMax);
bool resolveInstalledModulePath(const char *pkgName, char *outSePath, size_t maxLen, char *outVersion, size_t verMax);

int cmdInstall(SpmConfig *cfg, int argc, char **argv);
int cmdUpdate(SpmConfig *cfg);
int cmdLogin(SpmConfig *cfg);
int cmdPack(void);
int cmdPush(SpmConfig *cfg);

int cmdInit(void);
int cmdClean(void);
int buildTarget(SpmConfig *cfg, const char *targetPath, const char *outputName, int extraArgc, char **extraArgv, bool quiet, bool useSanitize);
int cmdTest(SpmConfig *cfg, int argc, char **argv);
int cmdBuild(SpmConfig *cfg, int argc, char **argv);
int cmdRun(SpmConfig *cfg, int argc, char **argv);

#endif