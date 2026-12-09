/*
(C) 2026 github.com/fds-studio @ FDS
This program is licensed under AGPLv3 terms
SPDX-License-Identifier: AGPL-3.0-only
*/

#ifndef SYS_CORE_H
#define SYS_CORE_H

#include <stdbool.h>
#include <stddef.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <pthread.h>
#include <sys/types.h>
#endif

#ifdef __cplusplus
extern "C" {
#endif

#define SYS_PATH_MAX 4096

typedef struct {
    char name[256];
    bool isDir;
} SysDirEntry;

typedef struct {
    SysDirEntry *items;
    int count;
} SysDirList;

typedef struct {
#ifdef _WIN32
    CRITICAL_SECTION lock;
    DWORD pid;
#else
    pthread_mutex_t lock;
    pid_t pid;
#endif
    bool running;
} SysProcessHandle;

typedef void (*SysOutputFn)(const char *chunk, size_t len, void *userData);

char *sysReadFile(const char *path, size_t *outLen, char *errBuf, size_t errCap);
bool sysWriteFile(const char *path, const char *content, size_t len, char *errBuf, size_t errCap);

bool sysPathExists(const char *path);
bool sysIsDir(const char *path);
bool sysIsExecutable(const char *path);
bool sysMakeDir(const char *path, char *errBuf, size_t errCap);
bool sysRemovePath(const char *path, char *errBuf, size_t errCap);

bool sysListDir(const char *dirPath, SysDirList *outList, char *errBuf, size_t errCap);
void sysFreeDirList(SysDirList *list);

void sysJoinPath(const char *base, const char *child, char *outPath, size_t outCap);
void sysParentDir(const char *filePath, char *outDir, size_t outCap);
void sysFileStem(const char *filePath, char *outStem, size_t outCap);

bool sysFindTool(const char *toolName, char *outPath, size_t outCap);

void sysProcessHandleInit(SysProcessHandle *handle);
void sysProcessHandleDestroy(SysProcessHandle *handle);
bool sysRunProcess(const char *const argv[], const char *workingDir,
                   SysOutputFn onOutput, void *userData,
                   SysProcessHandle *handle, int *outExitCode,
                   char *errBuf, size_t errCap);
bool sysStopProcess(SysProcessHandle *handle);

#ifdef __cplusplus
}
#endif

#endif