/*
(C) 2026 github.com/fds-studio @ FDS
This program is licensed under AGPLv3 terms
SPDX-License-Identifier: AGPL-3.0-only
*/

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

#include "sys_core.h"

#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#ifdef _WIN32
#include <direct.h>
#include <io.h>
#ifndef S_ISREG
#define S_ISREG(m) (((m) & _S_IFMT) == _S_IFREG)
#endif
#ifndef S_ISDIR
#define S_ISDIR(m) (((m) & _S_IFMT) == _S_IFDIR)
#endif
#else
#include <dirent.h>
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

#define SYS_MAX_READ_BYTES (64u * 1024u * 1024u)

static void setErr(char *errBuf, size_t errCap, const char *msg) {
    if (!errBuf || errCap == 0) return;
    snprintf(errBuf, errCap, "%s", msg ? msg : "unknown error");
}

static void setSysErr(char *errBuf, size_t errCap, const char *prefix) {
    if (!errBuf || errCap == 0) return;
    snprintf(errBuf, errCap, "%s: %s", prefix, strerror(errno));
}

char *sysReadFile(const char *path, size_t *outLen, char *errBuf, size_t errCap) {
    if (!path || !path[0]) {
        setErr(errBuf, errCap, "empty file path");
        return NULL;
    }

    FILE *fp = fopen(path, "rb");
    if (!fp) {
        setSysErr(errBuf, errCap, "cannot open file");
        return NULL;
    }

#ifdef _MSC_VER
    struct _stat64 st;
    if (_fstat64(_fileno(fp), &st) != 0 || !S_ISREG(st.st_mode) || st.st_size < 0) {
#else
    struct stat st;
    if (fstat(fileno(fp), &st) != 0 || !S_ISREG(st.st_mode) || st.st_size < 0) {
#endif
        fclose(fp);
        setErr(errBuf, errCap, "not a regular file");
        return NULL;
    }

    size_t fileSize = (size_t)st.st_size;
    if (fileSize > SYS_MAX_READ_BYTES) {
        fclose(fp);
        setErr(errBuf, errCap, "file exceeds 64 MiB limit");
        return NULL;
    }

    char *buf = malloc(fileSize + 1);
    if (!buf) {
        fclose(fp);
        setErr(errBuf, errCap, "out of memory");
        return NULL;
    }

    size_t readBytes = fread(buf, 1, fileSize, fp);
    if (ferror(fp)) {
        free(buf);
        fclose(fp);
        setErr(errBuf, errCap, "read error");
        return NULL;
    }

    buf[readBytes] = '\0';
    fclose(fp);
    if (outLen) *outLen = readBytes;
    return buf;
}

bool sysWriteFile(const char *path, const char *content, size_t len, char *errBuf, size_t errCap) {
    if (!path || !path[0]) {
        setErr(errBuf, errCap, "empty file path");
        return false;
    }

    FILE *fp = fopen(path, "wb");
    if (!fp) {
        setSysErr(errBuf, errCap, "cannot write file");
        return false;
    }

    if (len > 0 && content) {
        size_t written = fwrite(content, 1, len, fp);
        if (written != len || ferror(fp)) {
            fclose(fp);
            setErr(errBuf, errCap, "write error");
            return false;
        }
    }

    if (fclose(fp) != 0) {
        setSysErr(errBuf, errCap, "flush failed");
        return false;
    }
    return true;
}

bool sysPathExists(const char *path) {
    if (!path || !path[0]) return false;
#ifdef _WIN32
    return GetFileAttributesA(path) != INVALID_FILE_ATTRIBUTES;
#else
    struct stat st;
    return stat(path, &st) == 0;
#endif
}

bool sysIsDir(const char *path) {
    if (!path || !path[0]) return false;
#ifdef _WIN32
    DWORD attr = GetFileAttributesA(path);
    return attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY) != 0;
#else
    struct stat st;
    return stat(path, &st) == 0 && S_ISDIR(st.st_mode);
#endif
}

bool sysIsExecutable(const char *path) {
    if (!path || !path[0]) return false;
#ifdef _WIN32
    DWORD attr = GetFileAttributesA(path);
    return attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY) == 0;
#else
    struct stat st;
    if (stat(path, &st) != 0 || S_ISDIR(st.st_mode)) return false;
    return access(path, X_OK) == 0;
#endif
}

bool sysMakeDir(const char *path, char *errBuf, size_t errCap) {
    if (!path || !path[0]) {
        setErr(errBuf, errCap, "empty directory path");
        return false;
    }
#ifdef _WIN32
    if (_mkdir(path) == 0 || errno == EEXIST) return true;
#else
    if (mkdir(path, 0755) == 0 || errno == EEXIST) return true;
#endif
    setSysErr(errBuf, errCap, "mkdir failed");
    return false;
}

bool sysRemovePath(const char *path, char *errBuf, size_t errCap) {
    if (!path || !path[0]) {
        setErr(errBuf, errCap, "empty path");
        return false;
    }
    if (sysIsDir(path)) {
#ifdef _WIN32
        if (_rmdir(path) == 0) return true;
#else
        if (rmdir(path) == 0) return true;
#endif
        setSysErr(errBuf, errCap, "rmdir failed (directory must be empty)");
        return false;
    }
    if (remove(path) == 0) return true;
    setSysErr(errBuf, errCap, "remove failed");
    return false;
}

static int compareDirEntries(const void *a, const void *b) {
    const SysDirEntry *ea = (const SysDirEntry *)a;
    const SysDirEntry *eb = (const SysDirEntry *)b;
    if (ea->isDir != eb->isDir) return ea->isDir ? -1 : 1;
    const char *pa = ea->name;
    const char *pb = eb->name;
    while (*pa && *pb) {
        int ca = tolower((unsigned char)*pa);
        int cb = tolower((unsigned char)*pb);
        if (ca != cb) return ca - cb;
        pa++;
        pb++;
    }
    return (unsigned char)*pa - (unsigned char)*pb;
}

bool sysListDir(const char *dirPath, SysDirList *outList, char *errBuf, size_t errCap) {
    outList->items = NULL;
    outList->count = 0;

    if (!dirPath || !dirPath[0]) {
        setErr(errBuf, errCap, "empty directory path");
        return false;
    }

    int cap = 32;
    SysDirEntry *entries = malloc((size_t)cap * sizeof(SysDirEntry));
    if (!entries) {
        setErr(errBuf, errCap, "out of memory");
        return false;
    }

#ifdef _WIN32
    size_t dlen = strlen(dirPath);
    char *pattern = malloc(dlen + 4);
    if (!pattern) {
        free(entries);
        setErr(errBuf, errCap, "out of memory");
        return false;
    }
    memcpy(pattern, dirPath, dlen + 1);
    while (dlen > 0 && (pattern[dlen - 1] == '/' || pattern[dlen - 1] == '\\')) {
        if (dlen == 3 && pattern[1] == ':') break;
        pattern[--dlen] = '\0';
    }
    if (dlen > 0 && pattern[dlen - 1] == '\\') strcat(pattern, "*");
    else strcat(pattern, "\\*");

    WIN32_FIND_DATAA ffd;
    HANDLE hFind = FindFirstFileA(pattern, &ffd);
    free(pattern);
    if (hFind == INVALID_HANDLE_VALUE) {
        free(entries);
        setErr(errBuf, errCap, "cannot open directory");
        return false;
    }

    do {
        if (strcmp(ffd.cFileName, ".") == 0 || strcmp(ffd.cFileName, "..") == 0) continue;
        if (outList->count >= cap) {
            cap *= 2;
            SysDirEntry *grown = realloc(entries, (size_t)cap * sizeof(SysDirEntry));
            if (!grown) {
                FindClose(hFind);
                free(entries);
                setErr(errBuf, errCap, "out of memory");
                return false;
            }
            entries = grown;
        }
        snprintf(entries[outList->count].name, sizeof(entries[0].name), "%s", ffd.cFileName);
        entries[outList->count].isDir = (ffd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
        outList->count++;
    } while (FindNextFileA(hFind, &ffd));

    FindClose(hFind);
#else
    DIR *dp = opendir(dirPath);
    if (!dp) {
        free(entries);
        setSysErr(errBuf, errCap, "cannot open directory");
        return false;
    }

    struct dirent *de;
    while ((de = readdir(dp)) != NULL) {
        if (strcmp(de->d_name, ".") == 0 || strcmp(de->d_name, "..") == 0) continue;
        if (outList->count >= cap) {
            cap *= 2;
            SysDirEntry *grown = realloc(entries, (size_t)cap * sizeof(SysDirEntry));
            if (!grown) {
                closedir(dp);
                free(entries);
                setErr(errBuf, errCap, "out of memory");
                return false;
            }
            entries = grown;
        }
        char fullPath[SYS_PATH_MAX];
        sysJoinPath(dirPath, de->d_name, fullPath, sizeof(fullPath));
        snprintf(entries[outList->count].name, sizeof(entries[0].name), "%s", de->d_name);
        entries[outList->count].isDir = sysIsDir(fullPath);
        outList->count++;
    }

    closedir(dp);
#endif

    if (outList->count > 1) {
        qsort(entries, (size_t)outList->count, sizeof(SysDirEntry), compareDirEntries);
    }
    outList->items = entries;
    return true;
}

void sysFreeDirList(SysDirList *list) {
    if (!list) return;
    free(list->items);
    list->items = NULL;
    list->count = 0;
}

void sysJoinPath(const char *base, const char *child, char *outPath, size_t outCap) {
    if (!outPath || outCap == 0) return;
    if (!base || !base[0]) {
        snprintf(outPath, outCap, "%s", child ? child : "");
        return;
    }
    if (!child || !child[0]) {
        snprintf(outPath, outCap, "%s", base);
        return;
    }
    size_t blen = strlen(base);
    bool hasSep = (base[blen - 1] == '/' || base[blen - 1] == '\\');
#ifdef _WIN32
    const char sep = '\\';
#else
    const char sep = '/';
#endif
    if (hasSep) snprintf(outPath, outCap, "%s%s", base, child);
    else snprintf(outPath, outCap, "%s%c%s", base, sep, child);
}

void sysParentDir(const char *filePath, char *outDir, size_t outCap) {
    if (!outDir || outCap == 0) return;
    if (!filePath || !filePath[0]) {
        snprintf(outDir, outCap, ".");
        return;
    }
    const char *slash = strrchr(filePath, '/');
    const char *bslash = strrchr(filePath, '\\');
    if (bslash && (!slash || bslash > slash)) slash = bslash;
    if (!slash) {
        snprintf(outDir, outCap, ".");
        return;
    }
    size_t len = (size_t)(slash - filePath);
    if (len == 0) {
        snprintf(outDir, outCap, "/");
        return;
    }
    if (len >= outCap) len = outCap - 1;
    memcpy(outDir, filePath, len);
    outDir[len] = '\0';
}

void sysFileStem(const char *filePath, char *outStem, size_t outCap) {
    if (!outStem || outCap == 0) return;
    const char *slash = strrchr(filePath, '/');
    const char *bslash = strrchr(filePath, '\\');
    if (bslash && (!slash || bslash > slash)) slash = bslash;
    const char *base = slash ? slash + 1 : filePath;
    const char *dot = strrchr(base, '.');
    size_t len = dot ? (size_t)(dot - base) : strlen(base);
    if (len >= outCap) len = outCap - 1;
    memcpy(outStem, base, len);
    outStem[len] = '\0';
}

bool sysFindTool(const char *toolName, char *outPath, size_t outCap) {
    if (!toolName || !toolName[0] || !outPath || outCap == 0) return false;
    outPath[0] = '\0';

#ifdef _WIN32
    char fileName[128];
    if (strstr(toolName, ".exe")) snprintf(fileName, sizeof(fileName), "%s", toolName);
    else snprintf(fileName, sizeof(fileName), "%s.exe", toolName);

    char candidate[SYS_PATH_MAX];
    const char *progFiles = getenv("ProgramFiles");
    if (progFiles && progFiles[0]) {
        snprintf(candidate, sizeof(candidate), "%s\\Spp\\bin\\%s", progFiles, fileName);
        if (sysIsExecutable(candidate)) {
            snprintf(outPath, outCap, "%s", candidate);
            return true;
        }
    }

    snprintf(candidate, sizeof(candidate), "C:\\Program Files\\Spp\\bin\\%s", fileName);
    if (sysIsExecutable(candidate)) {
        snprintf(outPath, outCap, "%s", candidate);
        return true;
    }

    const char *userProfile = getenv("USERPROFILE");
    if (userProfile && userProfile[0]) {
        snprintf(candidate, sizeof(candidate), "%s\\Spp\\bin\\%s", userProfile, fileName);
        if (sysIsExecutable(candidate)) {
            snprintf(outPath, outCap, "%s", candidate);
            return true;
        }
    }

    const char *pathEnv = getenv("PATH");
    if (pathEnv && pathEnv[0]) {
        char *copy = strdup(pathEnv);
        if (copy) {
            char *ctx = NULL;
            char *tok = strtok_s(copy, ";", &ctx);
            while (tok) {
                if (tok[0]) {
                    sysJoinPath(tok, fileName, candidate, sizeof(candidate));
                    if (sysIsExecutable(candidate)) {
                        snprintf(outPath, outCap, "%s", candidate);
                        free(copy);
                        return true;
                    }
                }
                tok = strtok_s(NULL, ";", &ctx);
            }
            free(copy);
        }
    }
#else
    char candidate[SYS_PATH_MAX];
    snprintf(candidate, sizeof(candidate), "/usr/local/bin/%s", toolName);
    if (sysIsExecutable(candidate)) {
        snprintf(outPath, outCap, "%s", candidate);
        return true;
    }

    const char *home = getenv("HOME");
    if (home && home[0]) {
        snprintf(candidate, sizeof(candidate), "%s/.local/bin/%s", home, toolName);
        if (sysIsExecutable(candidate)) {
            snprintf(outPath, outCap, "%s", candidate);
            return true;
        }
    }

    snprintf(candidate, sizeof(candidate), "/usr/bin/%s", toolName);
    if (sysIsExecutable(candidate)) {
        snprintf(outPath, outCap, "%s", candidate);
        return true;
    }

    const char *pathEnv = getenv("PATH");
    if (pathEnv && pathEnv[0]) {
        char *copy = strdup(pathEnv);
        if (copy) {
            char *saveptr = NULL;
            char *tok = strtok_r(copy, ":", &saveptr);
            while (tok) {
                if (tok[0]) {
                    sysJoinPath(tok, toolName, candidate, sizeof(candidate));
                    if (sysIsExecutable(candidate)) {
                        snprintf(outPath, outCap, "%s", candidate);
                        free(copy);
                        return true;
                    }
                }
                tok = strtok_r(NULL, ":", &saveptr);
            }
            free(copy);
        }
    }
#endif

    return false;
}

void sysProcessHandleInit(SysProcessHandle *handle) {
    if (!handle) return;
#ifdef _WIN32
    InitializeCriticalSection(&handle->lock);
    handle->pid = 0;
#else
    pthread_mutex_init(&handle->lock, NULL);
    handle->pid = -1;
#endif
    handle->running = false;
}

void sysProcessHandleDestroy(SysProcessHandle *handle) {
    if (!handle) return;
#ifdef _WIN32
    DeleteCriticalSection(&handle->lock);
#else
    pthread_mutex_destroy(&handle->lock);
#endif
}

#ifdef _WIN32
static bool appendWinQuoted(char **buf, size_t *len, size_t *cap, const char *arg) {
    bool needQuotes = (*arg == '\0');
    for (const char *p = arg; *p; p++) {
        if (*p == ' ' || *p == '\t' || *p == '"') {
            needQuotes = true;
            break;
        }
    }
    #define SYS_PUSH(ch) do { \
        if (*len + 2 >= *cap) { \
            *cap *= 2; \
            char *g = realloc(*buf, *cap); \
            if (!g) return false; \
            *buf = g; \
        } \
        (*buf)[(*len)++] = (ch); \
    } while (0)

    if (!needQuotes) {
        for (const char *p = arg; *p; p++) SYS_PUSH(*p);
        (*buf)[*len] = '\0';
        return true;
    }
    SYS_PUSH('"');
    const char *p = arg;
    while (*p) {
        size_t bsCount = 0;
        while (*p == '\\') { bsCount++; p++; }
        if (*p == '\0') {
            for (size_t i = 0; i < bsCount * 2; i++) SYS_PUSH('\\');
            break;
        } else if (*p == '"') {
            for (size_t i = 0; i < bsCount * 2 + 1; i++) SYS_PUSH('\\');
            SYS_PUSH('"');
            p++;
        } else {
            for (size_t i = 0; i < bsCount; i++) SYS_PUSH('\\');
            SYS_PUSH(*p);
            p++;
        }
    }
    SYS_PUSH('"');
    (*buf)[*len] = '\0';
    return true;
    #undef SYS_PUSH
}
#endif

bool sysRunProcess(const char *const argv[], const char *workingDir,
                   SysOutputFn onOutput, void *userData,
                   SysProcessHandle *handle, int *outExitCode,
                   char *errBuf, size_t errCap) {
    if (!argv || !argv[0]) {
        setErr(errBuf, errCap, "empty command");
        return false;
    }
    if (outExitCode) *outExitCode = -1;

#ifdef _WIN32
    size_t cmdLen = 0, cmdCap = 256;
    char *cmdLine = malloc(cmdCap);
    if (!cmdLine) {
        setErr(errBuf, errCap, "out of memory");
        return false;
    }
    cmdLine[0] = '\0';
    for (int i = 0; argv[i]; i++) {
        if (i > 0) {
            if (cmdLen + 2 >= cmdCap) {
                cmdCap *= 2;
                char *g = realloc(cmdLine, cmdCap);
                if (!g) { free(cmdLine); setErr(errBuf, errCap, "out of memory"); return false; }
                cmdLine = g;
            }
            cmdLine[cmdLen++] = ' ';
            cmdLine[cmdLen] = '\0';
        }
        if (!appendWinQuoted(&cmdLine, &cmdLen, &cmdCap, argv[i])) {
            free(cmdLine);
            setErr(errBuf, errCap, "out of memory");
            return false;
        }
    }

    SECURITY_ATTRIBUTES sa;
    sa.nLength = sizeof(sa);
    sa.lpSecurityDescriptor = NULL;
    sa.bInheritHandle = TRUE;

    HANDLE hReadPipe = NULL, hWritePipe = NULL;
    if (!CreatePipe(&hReadPipe, &hWritePipe, &sa, 0)) {
        free(cmdLine);
        setErr(errBuf, errCap, "cannot create output pipe");
        return false;
    }
    SetHandleInformation(hReadPipe, HANDLE_FLAG_INHERIT, 0);

    STARTUPINFOA si;
    PROCESS_INFORMATION pi;
    ZeroMemory(&si, sizeof(si));
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    si.hStdOutput = hWritePipe;
    si.hStdError = hWritePipe;
    ZeroMemory(&pi, sizeof(pi));

    const char *cwd = (workingDir && workingDir[0]) ? workingDir : NULL;
    BOOL ok = CreateProcessA(NULL, cmdLine, NULL, NULL, TRUE, CREATE_NO_WINDOW, NULL, cwd, &si, &pi);
    free(cmdLine);
    CloseHandle(hWritePipe);

    if (!ok) {
        CloseHandle(hReadPipe);
        setErr(errBuf, errCap, "failed launching process");
        return false;
    }

    if (handle) {
        EnterCriticalSection(&handle->lock);
        handle->pid = pi.dwProcessId;
        handle->running = true;
        LeaveCriticalSection(&handle->lock);
    }

    char buf[4096];
    DWORD bytesRead = 0;
    while (ReadFile(hReadPipe, buf, sizeof(buf) - 1, &bytesRead, NULL) && bytesRead > 0) {
        buf[bytesRead] = '\0';
        if (onOutput) onOutput(buf, (size_t)bytesRead, userData);
    }
    CloseHandle(hReadPipe);

    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD exitCode = 1;
    GetExitCodeProcess(pi.hProcess, &exitCode);

    if (handle) {
        EnterCriticalSection(&handle->lock);
        handle->running = false;
        handle->pid = 0;
        LeaveCriticalSection(&handle->lock);
    }

    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    if (outExitCode) *outExitCode = (int)exitCode;
    return true;
#else
    int pipefd[2];
    if (pipe(pipefd) != 0) {
        setSysErr(errBuf, errCap, "pipe failed");
        return false;
    }

    pid_t pid = fork();
    if (pid < 0) {
        close(pipefd[0]);
        close(pipefd[1]);
        setSysErr(errBuf, errCap, "fork failed");
        return false;
    }

    if (pid == 0) {
        close(pipefd[0]);
        dup2(pipefd[1], STDOUT_FILENO);
        dup2(pipefd[1], STDERR_FILENO);
        close(pipefd[1]);
        if (workingDir && workingDir[0]) {
            if (chdir(workingDir) != 0) _exit(127);
        }
        execvp(argv[0], (char *const *)argv);
        _exit(127);
    }

    close(pipefd[1]);

    if (handle) {
        pthread_mutex_lock(&handle->lock);
        handle->pid = pid;
        handle->running = true;
        pthread_mutex_unlock(&handle->lock);
    }

    char buf[4096];
    for (;;) {
        ssize_t n = read(pipefd[0], buf, sizeof(buf) - 1);
        if (n > 0) {
            buf[n] = '\0';
            if (onOutput) onOutput(buf, (size_t)n, userData);
        } else if (n == 0) {
            break;
        } else if (errno != EINTR) {
            break;
        }
    }
    close(pipefd[0]);

    int status = 0;
    while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {}

    if (handle) {
        pthread_mutex_lock(&handle->lock);
        handle->running = false;
        handle->pid = -1;
        pthread_mutex_unlock(&handle->lock);
    }

    if (outExitCode) {
        if (WIFEXITED(status)) *outExitCode = WEXITSTATUS(status);
        else if (WIFSIGNALED(status)) *outExitCode = 128 + WTERMSIG(status);
        else *outExitCode = -1;
    }
    return true;
#endif
}

bool sysStopProcess(SysProcessHandle *handle) {
    if (!handle) return false;
#ifdef _WIN32
    DWORD pid = 0;
    bool active = false;
    EnterCriticalSection(&handle->lock);
    active = handle->running;
    pid = handle->pid;
    LeaveCriticalSection(&handle->lock);
    if (!active || pid == 0) return false;
    HANDLE hProc = OpenProcess(PROCESS_TERMINATE, FALSE, pid);
    if (!hProc) return false;
    BOOL ok = TerminateProcess(hProc, 1);
    CloseHandle(hProc);
    return ok != 0;
#else
    pid_t pid = -1;
    bool active = false;
    pthread_mutex_lock(&handle->lock);
    active = handle->running;
    pid = handle->pid;
    pthread_mutex_unlock(&handle->lock);
    if (!active || pid <= 0) return false;
    return kill(pid, SIGTERM) == 0;
#endif
}