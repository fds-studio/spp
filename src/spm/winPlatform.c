/*
(C) 2026 github.com/fds-studio @ FDS
This program is licensed under AGPLv3 terms
SPDX-License-Identifier: AGPL-3.0-only
*/

#include "spm.h"

typedef int SpmWinPlatformUnit;

#ifdef _WIN32

#ifdef _MSC_VER
#pragma comment(lib, "advapi32.lib")
#endif

static wchar_t* utf8ToWide(const char *utf8) {
    if (!utf8) return NULL;
    int needed = MultiByteToWideChar(CP_UTF8, 0, utf8, -1, NULL, 0);
    if (needed <= 0) return NULL;
    wchar_t *wbuf = malloc((size_t)needed * sizeof(wchar_t));
    if (!wbuf) return NULL;
    if (MultiByteToWideChar(CP_UTF8, 0, utf8, -1, wbuf, needed) <= 0) {
        free(wbuf);
        return NULL;
    }
    return wbuf;
}

static char* wideToUtf8(const wchar_t *wide) {
    if (!wide) return NULL;
    int needed = WideCharToMultiByte(CP_UTF8, 0, wide, -1, NULL, 0, NULL, NULL);
    if (needed <= 0) return NULL;
    char *buf = malloc((size_t)needed);
    if (!buf) return NULL;
    if (WideCharToMultiByte(CP_UTF8, 0, wide, -1, buf, needed, NULL, NULL) <= 0) {
        free(buf);
        return NULL;
    }
    return buf;
}

static void pushWideChar(wchar_t **buf, size_t *len, size_t *cap, wchar_t ch) {
    if (*len + 2 >= *cap) {
        size_t nextCap = (*cap == 0) ? 256u : (*cap * 2u);
        wchar_t *grown = realloc(*buf, nextCap * sizeof(wchar_t));
        if (!grown) exit(1);
        *buf = grown;
        *cap = nextCap;
    }
    (*buf)[(*len)++] = ch;
    (*buf)[*len] = L'\0';
}

static void appendWinQuotedArgW(wchar_t **buf, size_t *len, size_t *cap, const char *arg) {
    wchar_t *wArg = utf8ToWide(arg ? arg : "");
    if (!wArg) exit(1);

    bool needQuotes = (wArg[0] == L'\0');
    for (const wchar_t *p = wArg; *p; p++) {
        if (*p == L' ' || *p == L'\t' || *p == L'\n' || *p == L'\v' || *p == L'"') {
            needQuotes = true;
            break;
        }
    }

    if (!needQuotes) {
        for (const wchar_t *p = wArg; *p; p++) pushWideChar(buf, len, cap, *p);
        free(wArg);
        return;
    }

    pushWideChar(buf, len, cap, L'"');
    const wchar_t *p = wArg;
    while (*p) {
        size_t bsCount = 0;
        while (*p == L'\\') {
            bsCount++;
            p++;
        }
        if (*p == L'\0') {
            for (size_t i = 0; i < bsCount * 2; i++) pushWideChar(buf, len, cap, L'\\');
            break;
        } else if (*p == L'"') {
            for (size_t i = 0; i < bsCount * 2 + 1; i++) pushWideChar(buf, len, cap, L'\\');
            pushWideChar(buf, len, cap, L'"');
            p++;
        } else {
            for (size_t i = 0; i < bsCount; i++) pushWideChar(buf, len, cap, L'\\');
            pushWideChar(buf, len, cap, *p++);
        }
    }
    pushWideChar(buf, len, cap, L'"');
    free(wArg);
}

static wchar_t* buildWideCommandLine(char *const argv[]) {
    size_t len = 0;
    size_t cap = 256;
    wchar_t *cmdLine = malloc(cap * sizeof(wchar_t));
    if (!cmdLine) return NULL;
    cmdLine[0] = L'\0';

    for (int i = 0; argv[i]; i++) {
        if (i > 0) pushWideChar(&cmdLine, &len, &cap, L' ');
        appendWinQuotedArgW(&cmdLine, &len, &cap, argv[i]);
    }
    return cmdLine;
}

int runSubprocess(char *const argv[], bool quiet) {
    if (!argv || !argv[0]) return -1;
    wchar_t *wCmdLine = buildWideCommandLine(argv);
    if (!wCmdLine) return -1;

    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    ZeroMemory(&si, sizeof(si));
    si.cb = sizeof(si);
    ZeroMemory(&pi, sizeof(pi));

    HANDLE hNul = INVALID_HANDLE_VALUE;
    BOOL inheritHandles = FALSE;
    if (quiet) {
        SECURITY_ATTRIBUTES sa;
        sa.nLength = sizeof(sa);
        sa.lpSecurityDescriptor = NULL;
        sa.bInheritHandle = TRUE;
        hNul = CreateFileW(L"NUL", GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                           &sa, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
        if (hNul != INVALID_HANDLE_VALUE) {
            si.dwFlags = STARTF_USESTDHANDLES;
            si.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
            si.hStdOutput = hNul;
            si.hStdError = hNul;
            inheritHandles = TRUE;
        }
    }

    BOOL ok = CreateProcessW(NULL, wCmdLine, NULL, NULL, inheritHandles, 0, NULL, NULL, &si, &pi);
    free(wCmdLine);
    if (hNul != INVALID_HANDLE_VALUE) CloseHandle(hNul);
    if (!ok) return -1;

    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD exitCode = 1;
    GetExitCodeProcess(pi.hProcess, &exitCode);
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    return (int)exitCode;
}

int runSubprocessCapture(char *const argv[], char *outBuf, size_t outCap) {
    if (!argv || !argv[0] || !outBuf || outCap == 0) return -1;
    outBuf[0] = '\0';
    wchar_t *wCmdLine = buildWideCommandLine(argv);
    if (!wCmdLine) return -1;

    SECURITY_ATTRIBUTES sa;
    sa.nLength = sizeof(sa);
    sa.lpSecurityDescriptor = NULL;
    sa.bInheritHandle = TRUE;
    HANDLE hRead = NULL;
    HANDLE hWrite = NULL;
    if (!CreatePipe(&hRead, &hWrite, &sa, 0)) {
        free(wCmdLine);
        return -1;
    }
    SetHandleInformation(hRead, HANDLE_FLAG_INHERIT, 0);

    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    ZeroMemory(&si, sizeof(si));
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    si.hStdOutput = hWrite;
    si.hStdError = hWrite;
    ZeroMemory(&pi, sizeof(pi));

    BOOL ok = CreateProcessW(NULL, wCmdLine, NULL, NULL, TRUE, 0, NULL, NULL, &si, &pi);
    free(wCmdLine);
    CloseHandle(hWrite);
    if (!ok) {
        CloseHandle(hRead);
        return -1;
    }

    size_t total = 0;
    DWORD nr = 0;
    char chunk[512];
    while (ReadFile(hRead, chunk, sizeof(chunk), &nr, NULL) && nr > 0) {
        size_t copyLen = (total + nr < outCap) ? (size_t)nr : (outCap - 1 - total);
        if (copyLen > 0) {
            memcpy(outBuf + total, chunk, copyLen);
            total += copyLen;
        }
    }
    outBuf[total] = '\0';
    CloseHandle(hRead);

    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD exitCode = 1;
    GetExitCodeProcess(pi.hProcess, &exitCode);
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    return (int)exitCode;
}

FILE* spmFopen(const char *path, const char *mode) {
    wchar_t *wPath = utf8ToWide(path);
    wchar_t *wMode = utf8ToWide(mode);
    FILE *f = (wPath && wMode) ? _wfopen(wPath, wMode) : NULL;
    free(wPath);
    free(wMode);
    return f;
}

int spmRemove(const char *path) {
    wchar_t *wPath = utf8ToWide(path);
    if (!wPath) return -1;
    BOOL ok = DeleteFileW(wPath);
    if (!ok) {
        DWORD attr = GetFileAttributesW(wPath);
        if (attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_READONLY)) {
            SetFileAttributesW(wPath, attr & ~(DWORD)FILE_ATTRIBUTE_READONLY);
            ok = DeleteFileW(wPath);
        }
    }
    free(wPath);
    return ok ? 0 : -1;
}

bool spmRename(const char *srcPath, const char *dstPath) {
    wchar_t *wSrc = utf8ToWide(srcPath);
    wchar_t *wDst = utf8ToWide(dstPath);
    BOOL ok = (wSrc && wDst) ? MoveFileExW(wSrc, wDst, MOVEFILE_REPLACE_EXISTING) : FALSE;
    free(wSrc);
    free(wDst);
    return ok != 0;
}

bool spmIsDir(const char *path) {
    wchar_t *wPath = utf8ToWide(path);
    if (!wPath) return false;
    DWORD attr = GetFileAttributesW(wPath);
    free(wPath);
    return attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY) != 0;
}

bool spmIsRegularFile(const char *path) {
    wchar_t *wPath = utf8ToWide(path);
    if (!wPath) return false;
    DWORD attr = GetFileAttributesW(wPath);
    free(wPath);
    return attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

bool spmAccessExec(const char *path) {
    return spmIsRegularFile(path);
}

bool spmFullPath(const char *path, char *outPath, size_t maxLen) {
    wchar_t *wPath = utf8ToWide(path);
    if (!wPath) return false;
    wchar_t *wResolved = _wfullpath(NULL, wPath, 0);
    free(wPath);
    if (!wResolved) return false;
    char *utf8 = wideToUtf8(wResolved);
    free(wResolved);
    if (!utf8) return false;
    copyStr(outPath, maxLen, utf8);
    free(utf8);
    return true;
}

bool spmRestrictOwner(const char *path) {
    HANDLE hToken = NULL;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &hToken)) return false;

    DWORD needed = 0;
    GetTokenInformation(hToken, TokenUser, NULL, 0, &needed);
    if (needed == 0) {
        CloseHandle(hToken);
        return false;
    }

    TOKEN_USER *tokenUser = malloc(needed);
    if (!tokenUser || !GetTokenInformation(hToken, TokenUser, tokenUser, needed, &needed)) {
        free(tokenUser);
        CloseHandle(hToken);
        return false;
    }
    CloseHandle(hToken);

    EXPLICIT_ACCESS_W ea;
    ZeroMemory(&ea, sizeof(ea));
    ea.grfAccessPermissions = GENERIC_ALL;
    ea.grfAccessMode = SET_ACCESS;
    ea.grfInheritance = NO_INHERITANCE;
    ea.Trustee.TrusteeForm = TRUSTEE_IS_SID;
    ea.Trustee.TrusteeType = TRUSTEE_IS_USER;
    ea.Trustee.ptstrName = (LPWCH)tokenUser->User.Sid;

    PACL pDacl = NULL;
    DWORD aclErr = SetEntriesInAclW(1, &ea, NULL, &pDacl);
    free(tokenUser);
    if (aclErr != ERROR_SUCCESS || !pDacl) return false;

    wchar_t *wPath = utf8ToWide(path);
    DWORD secErr = ERROR_INVALID_PARAMETER;
    if (wPath) {
        secErr = SetNamedSecurityInfoW(
            wPath,
            SE_FILE_OBJECT,
            DACL_SECURITY_INFORMATION | PROTECTED_DACL_SECURITY_INFORMATION,
            NULL,
            NULL,
            pDacl,
            NULL
        );
        free(wPath);
    }
    LocalFree(pDacl);
    return secErr == ERROR_SUCCESS;
}

bool spmGetExecutablePath(char *outPath, size_t maxLen) {
    wchar_t wBuf[MAX_PATH];
    DWORD len = GetModuleFileNameW(NULL, wBuf, MAX_PATH);
    if (len == 0 || len >= MAX_PATH) return false;
    char *utf8 = wideToUtf8(wBuf);
    if (!utf8) return false;
    copyStr(outPath, maxLen, utf8);
    free(utf8);
    return true;
}

void spmGetDefaultPrefix(char *outPrefix, size_t maxLen) {
    const char *localApp = getenv("LOCALAPPDATA");
    if (localApp && localApp[0]) {
        if (joinPath(outPrefix, maxLen, localApp, "spp")) return;
    }
    const char *userProf = getenv("USERPROFILE");
    if (userProf && userProf[0]) {
        if (joinPath(outPrefix, maxLen, userProf, ".spp")) return;
    }
    copyStr(outPrefix, maxLen, ".");
}

void spmGetDefaultCredentialsPath(char *outPath, size_t maxLen) {
    char prefix[SPM_PATH_BUF];
    spmGetDefaultPrefix(prefix, sizeof(prefix));
    if (!joinPath(outPath, maxLen, prefix, "credentials")) {
        copyStr(outPath, maxLen, "credentials");
    }
}

void spmReadSecretPrompt(const char *prompt, char *outBuf, size_t maxLen) {
    printf("%s", prompt);
    fflush(stdout);
    HANDLE hIn = GetStdHandle(STD_INPUT_HANDLE);
    DWORD mode = 0;
    bool hasConsole = GetConsoleMode(hIn, &mode) != 0;
    if (hasConsole) SetConsoleMode(hIn, mode & ~(DWORD)ENABLE_ECHO_INPUT);
    if (!fgets(outBuf, (int)maxLen, stdin)) outBuf[0] = '\0';
    if (hasConsole) {
        SetConsoleMode(hIn, mode);
        printf("\n");
    }
    trimNewline(outBuf);
}

void ensureDirSingle(const char *path) {
    wchar_t *wPath = utf8ToWide(path);
    if (wPath) {
        CreateDirectoryW(wPath, NULL);
        free(wPath);
    }
}

bool ensureDirRecursive(const char *path) {
    if (!path || !path[0]) return false;
    size_t len = strlen(path);
    char *buf = malloc(len + 1);
    if (!buf) return false;
    memcpy(buf, path, len + 1);
    size_t start = 1;
    if (len >= 3 && isalpha((unsigned char)buf[0]) && buf[1] == ':' && (buf[2] == '/' || buf[2] == '\\')) start = 3;
    else if (len >= 2 && (buf[0] == '/' || buf[0] == '\\') && (buf[1] == '/' || buf[1] == '\\')) start = 2;

    for (char *p = buf + start; *p; p++) {
        if (*p == '/' || *p == '\\') {
            char saved = *p;
            *p = '\0';
            ensureDirSingle(buf);
            *p = saved;
        }
    }
    ensureDirSingle(buf);
    bool ok = spmIsDir(buf);
    free(buf);
    return ok;
}

void removeDirRecursive(const char *dirPath) {
    char pattern[SPM_PATH_BUF];
    if (!joinPath(pattern, sizeof(pattern), dirPath, "*")) return;
    wchar_t *wPattern = utf8ToWide(pattern);
    if (!wPattern) return;

    WIN32_FIND_DATAW ffd;
    HANDLE hFind = FindFirstFileW(wPattern, &ffd);
    free(wPattern);
    if (hFind == INVALID_HANDLE_VALUE) return;

    do {
        if (wcscmp(ffd.cFileName, L".") == 0 || wcscmp(ffd.cFileName, L"..") == 0) continue;
        char *nameUtf8 = wideToUtf8(ffd.cFileName);
        if (!nameUtf8) continue;
        char fullPath[SPM_PATH_BUF];
        bool built = joinPath(fullPath, sizeof(fullPath), dirPath, nameUtf8);
        free(nameUtf8);
        if (!built) continue;

        if (ffd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            if (ffd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) {
                wchar_t *wFull = utf8ToWide(fullPath);
                if (wFull) {
                    RemoveDirectoryW(wFull);
                    free(wFull);
                }
            } else {
                removeDirRecursive(fullPath);
            }
        } else {
            spmRemove(fullPath);
        }
    } while (FindNextFileW(hFind, &ffd));

    FindClose(hFind);
    wchar_t *wDir = utf8ToWide(dirPath);
    if (wDir) {
        RemoveDirectoryW(wDir);
        free(wDir);
    }
}

bool copyDirFiltered(const char *srcDir, const char *dstDir, const char *relPrefix, const IgnoreList *ignores) {
    if (!ensureDirRecursive(dstDir)) return false;
    char pattern[SPM_PATH_BUF];
    if (!joinPath(pattern, sizeof(pattern), srcDir, "*")) return false;
    wchar_t *wPattern = utf8ToWide(pattern);
    if (!wPattern) return false;

    WIN32_FIND_DATAW ffd;
    HANDLE hFind = FindFirstFileW(wPattern, &ffd);
    free(wPattern);
    if (hFind == INVALID_HANDLE_VALUE) return false;

    bool ok = true;
    do {
        if (wcscmp(ffd.cFileName, L".") == 0 || wcscmp(ffd.cFileName, L"..") == 0) continue;
        if (ffd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) continue;

        char *nameUtf8 = wideToUtf8(ffd.cFileName);
        if (!nameUtf8) {
            ok = false;
            break;
        }

        char srcFull[SPM_PATH_BUF];
        char dstFull[SPM_PATH_BUF];
        char relChild[SPM_PATH_BUF];
        bool built = joinPath(srcFull, sizeof(srcFull), srcDir, nameUtf8) &&
                     joinPath(dstFull, sizeof(dstFull), dstDir, nameUtf8) &&
                     joinRelPath(relChild, sizeof(relChild), relPrefix, nameUtf8);

        bool isDir = (ffd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
        bool skip = built ? isPathIgnored(ignores, relChild, nameUtf8, isDir) : true;
        free(nameUtf8);

        if (!built) {
            ok = false;
            break;
        }
        if (skip) continue;

        if (isDir) {
            if (!copyDirFiltered(srcFull, dstFull, relChild, ignores)) {
                ok = false;
                break;
            }
        } else {
            if (!copyFileBinary(srcFull, dstFull)) {
                ok = false;
                break;
            }
        }
    } while (FindNextFileW(hFind, &ffd));

    FindClose(hFind);
    return ok;
}

void clearDirectoryContents(const char *dirPath) {
    char pattern[SPM_PATH_BUF];
    if (!joinPath(pattern, sizeof(pattern), dirPath, "*")) return;
    wchar_t *wPattern = utf8ToWide(pattern);
    if (!wPattern) return;

    WIN32_FIND_DATAW ffd;
    HANDLE hFind = FindFirstFileW(wPattern, &ffd);
    free(wPattern);
    if (hFind == INVALID_HANDLE_VALUE) return;

    do {
        if (wcscmp(ffd.cFileName, L".") == 0 || wcscmp(ffd.cFileName, L"..") == 0) continue;
        if (ffd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
        char *nameUtf8 = wideToUtf8(ffd.cFileName);
        if (!nameUtf8) continue;
        char fullPath[SPM_PATH_BUF];
        if (joinPath(fullPath, sizeof(fullPath), dirPath, nameUtf8)) spmRemove(fullPath);
        free(nameUtf8);
    } while (FindNextFileW(hFind, &ffd));

    FindClose(hFind);
}

bool spmCollectSppFiles(const char *dirPath, char ***outFiles, int *outCount) {
    *outFiles = NULL;
    *outCount = 0;
    char pattern[SPM_PATH_BUF];
    if (!joinPath(pattern, sizeof(pattern), dirPath, "*.spp")) return false;
    wchar_t *wPattern = utf8ToWide(pattern);
    if (!wPattern) return false;

    WIN32_FIND_DATAW ffd;
    HANDLE hFind = FindFirstFileW(wPattern, &ffd);
    free(wPattern);
    if (hFind == INVALID_HANDLE_VALUE) return true;

    do {
        if (ffd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
        if (ffd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) continue;
        char *nameUtf8 = wideToUtf8(ffd.cFileName);
        if (!nameUtf8) continue;
        size_t len = strlen(nameUtf8);
        if (len >= 4 && strcmp(nameUtf8 + len - 4, ".spp") == 0) {
            char fullPath[SPM_PATH_BUF];
            if (joinPath(fullPath, sizeof(fullPath), dirPath, nameUtf8)) {
                char **grown = realloc(*outFiles, (size_t)(*outCount + 1) * sizeof(char*));
                if (grown) {
                    *outFiles = grown;
                    (*outFiles)[(*outCount)++] = strdup(fullPath);
                }
            }
        }
        free(nameUtf8);
    } while (FindNextFileW(hFind, &ffd));

    FindClose(hFind);
    return true;
}

long long nowMillis(void) {
    LARGE_INTEGER freq;
    LARGE_INTEGER counter;
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&counter);
    long long sec = counter.QuadPart / freq.QuadPart;
    long long rem = counter.QuadPart % freq.QuadPart;
    return sec * 1000LL + (rem * 1000LL) / freq.QuadPart;
}

#endif