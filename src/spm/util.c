#include "spm.h"

static int globalVerbosity = 0;
static int globalQuietness = 0;

SpmLogLevel effectiveLogLevel(void) {
    if (globalQuietness >= 3) return LogFatal;
    if (globalQuietness == 2) return LogError;
    if (globalQuietness == 1) return LogWarn;
    if (globalVerbosity >= 2) return LogTrace;
    if (globalVerbosity == 1) return LogDebug;
    return LogInfo;
}

bool shouldShowSubprocessOutput(void) {
    return globalVerbosity >= 3 && globalQuietness == 0;
}

void logOut(SpmLogLevel level, const char *fmt, ...) {
    if (level > effectiveLogLevel()) return;
    FILE *stream = (level <= LogWarn) ? stderr : stdout;
    const char *prefix = "info";
    if (level == LogFatal) prefix = "fatal";
    else if (level == LogError) prefix = "error";
    else if (level == LogWarn) prefix = "warning";
    else if (level == LogDebug) prefix = "debug";
    else if (level == LogTrace) prefix = "trace";
    fprintf(stream, "%s: ", prefix);
    va_list args;
    va_start(args, fmt);
    vfprintf(stream, fmt, args);
    va_end(args);
    fprintf(stream, "\n");
}

bool scanVerbosityFlags(int argc, char **argv) {
    for (int i = 2; i < argc; i++) {
        if (strcmp(argv[i], "--verbose") == 0) {
            globalVerbosity++;
        } else if (strcmp(argv[i], "--quiet") == 0) {
            globalQuietness++;
        } else if (argv[i][0] == '-' && argv[i][1] == 'v') {
            bool allV = true;
            int count = 0;
            for (int j = 1; argv[i][j]; j++) {
                if (argv[i][j] != 'v') {
                    allV = false;
                    break;
                }
                count++;
            }
            if (allV) globalVerbosity += count;
        } else if (argv[i][0] == '-' && argv[i][1] == 'q') {
            bool allQ = true;
            int count = 0;
            for (int j = 1; argv[i][j]; j++) {
                if (argv[i][j] != 'q') {
                    allQ = false;
                    break;
                }
                count++;
            }
            if (allQ) globalQuietness += count;
        }
    }
    if (globalVerbosity > 3) globalVerbosity = 3;
    if (globalQuietness > 3) globalQuietness = 3;
    if (globalVerbosity > 0 && globalQuietness > 0) {
        fprintf(stderr, "fatal: -q and -v cannot be used together\n");
        return false;
    }
    return true;
}

void argListPush(ArgList *list, const char *arg) {
    if (list->count + 1 >= list->capacity) {
        int nextCap = list->capacity == 0 ? 16 : list->capacity * 2;
        char **grown = realloc(list->items, (size_t)nextCap * sizeof(char*));
        if (!grown) exit(1);
        list->items = grown;
        list->capacity = nextCap;
    }
    list->items[list->count++] = strdup(arg);
    list->items[list->count] = NULL;
}

void argListFree(ArgList *list) {
    for (int i = 0; i < list->count; i++) free(list->items[i]);
    free(list->items);
    list->items = NULL;
    list->count = 0;
    list->capacity = 0;
}

#ifdef _WIN32
static void appendWinQuotedArg(char **buf, size_t *len, size_t *cap, const char *arg) {
    bool needQuotes = (*arg == '\0');
    for (const char *p = arg; *p; p++) {
        if (*p == ' ' || *p == '\t' || *p == '"') {
            needQuotes = true;
            break;
        }
    }
    if (!needQuotes) {
        size_t alen = strlen(arg);
        while (*len + alen + 2 >= *cap) {
            *cap *= 2;
            char *g = realloc(*buf, *cap);
            if (!g) exit(1);
            *buf = g;
        }
        memcpy(*buf + *len, arg, alen);
        *len += alen;
        (*buf)[*len] = '\0';
        return;
    }
    if (*len + 2 >= *cap) {
        *cap *= 2;
        char *g = realloc(*buf, *cap);
        if (!g) exit(1);
        *buf = g;
    }
    (*buf)[(*len)++] = '"';
    const char *p = arg;
    while (*p) {
        size_t bsCount = 0;
        while (*p == '\\') {
            bsCount++;
            p++;
        }
        size_t needed = bsCount * 2 + 4;
        while (*len + needed >= *cap) {
            *cap *= 2;
            char *g = realloc(*buf, *cap);
            if (!g) exit(1);
            *buf = g;
        }
        if (*p == '\0') {
            for (size_t i = 0; i < bsCount * 2; i++) (*buf)[(*len)++] = '\\';
            break;
        } else if (*p == '"') {
            for (size_t i = 0; i < bsCount * 2 + 1; i++) (*buf)[(*len)++] = '\\';
            (*buf)[(*len)++] = '"';
            p++;
        } else {
            for (size_t i = 0; i < bsCount; i++) (*buf)[(*len)++] = '\\';
            (*buf)[(*len)++] = *p++;
        }
    }
    (*buf)[(*len)++] = '"';
    (*buf)[*len] = '\0';
}

int runSubprocess(char *const argv[], bool quiet) {
    if (!argv || !argv[0]) return -1;
    size_t len = 0;
    size_t cap = 256;
    char *cmdLine = malloc(cap);
    if (!cmdLine) return -1;
    cmdLine[0] = '\0';

    for (int i = 0; argv[i]; i++) {
        if (i > 0) {
            if (len + 2 >= cap) {
                cap *= 2;
                char *g = realloc(cmdLine, cap);
                if (!g) {
                    free(cmdLine);
                    return -1;
                }
                cmdLine = g;
            }
            cmdLine[len++] = ' ';
            cmdLine[len] = '\0';
        }
        appendWinQuotedArg(&cmdLine, &len, &cap, argv[i]);
    }

    STARTUPINFOA si;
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
        hNul = CreateFileA("NUL", GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                           &sa, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
        if (hNul != INVALID_HANDLE_VALUE) {
            si.dwFlags = STARTF_USESTDHANDLES;
            si.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
            si.hStdOutput = hNul;
            si.hStdError = hNul;
            inheritHandles = TRUE;
        }
    }

    BOOL ok = CreateProcessA(NULL, cmdLine, NULL, NULL, inheritHandles, 0, NULL, NULL, &si, &pi);
    free(cmdLine);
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
    size_t len = 0;
    size_t cap = 256;
    char *cmdLine = malloc(cap);
    if (!cmdLine) return -1;
    cmdLine[0] = '\0';
    for (int i = 0; argv[i]; i++) {
        if (i > 0) {
            if (len + 2 >= cap) {
                cap *= 2;
                char *g = realloc(cmdLine, cap);
                if (!g) {
                    free(cmdLine);
                    return -1;
                }
                cmdLine = g;
            }
            cmdLine[len++] = ' ';
            cmdLine[len] = '\0';
        }
        appendWinQuotedArg(&cmdLine, &len, &cap, argv[i]);
    }
    SECURITY_ATTRIBUTES sa;
    sa.nLength = sizeof(sa);
    sa.lpSecurityDescriptor = NULL;
    sa.bInheritHandle = TRUE;
    HANDLE hRead = NULL;
    HANDLE hWrite = NULL;
    if (!CreatePipe(&hRead, &hWrite, &sa, 0)) {
        free(cmdLine);
        return -1;
    }
    SetHandleInformation(hRead, HANDLE_FLAG_INHERIT, 0);
    STARTUPINFOA si;
    PROCESS_INFORMATION pi;
    ZeroMemory(&si, sizeof(si));
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    si.hStdOutput = hWrite;
    si.hStdError = hWrite;
    ZeroMemory(&pi, sizeof(pi));
    BOOL ok = CreateProcessA(NULL, cmdLine, NULL, NULL, TRUE, 0, NULL, NULL, &si, &pi);
    free(cmdLine);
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
#else
int runSubprocess(char *const argv[], bool quiet) {
    pid_t pid = fork();
    if (pid < 0) return -1;
    if (pid == 0) {
        if (quiet) {
            int nullFd = open("/dev/null", O_WRONLY);
            if (nullFd >= 0) {
                dup2(nullFd, STDOUT_FILENO);
                dup2(nullFd, STDERR_FILENO);
                close(nullFd);
            }
        }
        execvp(argv[0], argv);
        _exit(127);
    }
    int status = 0;
    if (waitpid(pid, &status, 0) < 0) return -1;
    if (WIFEXITED(status)) return WEXITSTATUS(status);
    return -1;
}

int runSubprocessCapture(char *const argv[], char *outBuf, size_t outCap) {
    if (!argv || !argv[0] || !outBuf || outCap == 0) return -1;
    outBuf[0] = '\0';
    int pipeFds[2];
    if (pipe(pipeFds) != 0) return -1;
    pid_t pid = fork();
    if (pid < 0) {
        close(pipeFds[0]);
        close(pipeFds[1]);
        return -1;
    }
    if (pid == 0) {
        close(pipeFds[0]);
        dup2(pipeFds[1], STDOUT_FILENO);
        dup2(pipeFds[1], STDERR_FILENO);
        close(pipeFds[1]);
        execvp(argv[0], argv);
        _exit(127);
    }
    close(pipeFds[1]);
    size_t total = 0;
    ssize_t nr;
    char chunk[512];
    while ((nr = read(pipeFds[0], chunk, sizeof(chunk))) > 0) {
        size_t copyLen = (total + (size_t)nr < outCap) ? (size_t)nr : (outCap - 1 - total);
        if (copyLen > 0) {
            memcpy(outBuf + total, chunk, copyLen);
            total += copyLen;
        }
    }
    outBuf[total] = '\0';
    close(pipeFds[0]);
    int status = 0;
    if (waitpid(pid, &status, 0) < 0) return -1;
    if (WIFEXITED(status)) return WEXITSTATUS(status);
    return -1;
}
#endif

void copyStr(char *dst, size_t dstCap, const char *src) {
    if (!dst || dstCap == 0) return;
    if (!src) {
        dst[0] = '\0';
        return;
    }
    size_t len = strlen(src);
    if (len >= dstCap) len = dstCap - 1;
    memcpy(dst, src, len);
    dst[len] = '\0';
}

bool joinPath(char *dst, size_t dstCap, const char *a, const char *b) {
    if (!dst || dstCap == 0 || !a || !b) return false;
    size_t lenA = strlen(a);
    size_t lenB = strlen(b);
    bool needSep = (lenA > 0 && a[lenA - 1] != '/' && a[lenA - 1] != '\\');
    size_t sepLen = needSep ? 1u : 0u;
    if (lenA + sepLen + lenB >= dstCap) {
        dst[0] = '\0';
        return false;
    }
    memcpy(dst, a, lenA);
    if (needSep) {
#ifdef _WIN32
        dst[lenA] = '\\';
#else
        dst[lenA] = '/';
#endif
    }
    memcpy(dst + lenA + sepLen, b, lenB);
    dst[lenA + sepLen + lenB] = '\0';
    return true;
}

bool joinPath3(char *dst, size_t dstCap, const char *a, const char *b, const char *c) {
    char step[SPM_PATH_BUF];
    if (!joinPath(step, sizeof(step), a, b)) {
        if (dst && dstCap > 0) dst[0] = '\0';
        return false;
    }
    return joinPath(dst, dstCap, step, c);
}

void trimNewline(char *str) {
    size_t len = strlen(str);
    while (len > 0 && (str[len - 1] == '\n' || str[len - 1] == '\r')) {
        str[--len] = '\0';
    }
}

bool startsWithIgnoreCase(const char *str, const char *prefix, size_t prefixLen) {
    for (size_t i = 0; i < prefixLen; i++) {
        if (str[i] == '\0') return false;
        if (tolower((unsigned char)str[i]) != tolower((unsigned char)prefix[i])) return false;
    }
    return true;
}

bool isIdentifierChars(const char *str) {
    if (!str || str[0] == '\0') return false;
    size_t len = strlen(str);
    if (len > 64) return false;
    for (size_t i = 0; i < len; i++) {
        unsigned char ch = (unsigned char)str[i];
        if (!isalnum(ch) && ch != '_' && ch != '-') return false;
    }
    return true;
}

bool isSafeVersionStr(const char *str) {
    if (!str || str[0] == '\0') return false;
    size_t len = strlen(str);
    if (len > 32) return false;
    for (size_t i = 0; i < len; i++) {
        unsigned char ch = (unsigned char)str[i];
        if (!isalnum(ch) && ch != '.' && ch != '+' && ch != '-') return false;
    }
    return true;
}

bool isSafeRelativeFile(const char *str) {
    if (!str || str[0] == '\0' || str[0] == '/' || str[0] == '\\' || str[0] == '-') return false;
    if (isalpha((unsigned char)str[0]) && str[1] == ':') return false;
    size_t len = strlen(str);
    if (len > 200) return false;
    for (size_t i = 0; i < len; i++) {
        unsigned char ch = (unsigned char)str[i];
        if (ch == '\\' || ch <= 0x20) return false;
        if (str[i] == '.' && str[i + 1] == '.') {
            bool startBoundary = (i == 0 || str[i - 1] == '/');
            bool endBoundary = (str[i + 2] == '\0' || str[i + 2] == '/');
            if (startBoundary && endBoundary) return false;
        }
    }
    return true;
}

bool isHttpUrl(const char *spec) {
    return spec && (strncmp(spec, "http://", 7) == 0 || strncmp(spec, "https://", 8) == 0);
}

bool isUrlSpec(const char *spec) {
    if (!spec) return false;
    if (strncmp(spec, "url:", 4) == 0) return isHttpUrl(spec + 4);
    return isHttpUrl(spec);
}

const char* stripUrlPrefix(const char *spec) {
    if (spec && strncmp(spec, "url:", 4) == 0) return spec + 4;
    return spec;
}

bool isSafeHttpUrl(const char *url) {
    if (!isHttpUrl(url)) return false;
    size_t len = strlen(url);
    if (len >= 512) return false;
    for (size_t i = 0; i < len; i++) {
        unsigned char ch = (unsigned char)url[i];
        if (ch <= 0x20 || ch == 0x7f || ch == '"' || ch == '\'') return false;
    }
    return true;
}

void ensureDirSingle(const char *path) {
#ifdef _WIN32
    _mkdir(path);
#else
    mkdir(path, 0755);
#endif
}

bool ensureDirRecursive(const char *path) {
    if (!path || !path[0]) return false;
    size_t len = strlen(path);
    char *buf = malloc(len + 1);
    if (!buf) return false;
    memcpy(buf, path, len + 1);
    size_t start = 1;
#ifdef _WIN32
    if (len >= 3 && isalpha((unsigned char)buf[0]) && buf[1] == ':' && (buf[2] == '/' || buf[2] == '\\')) start = 3;
    else if (len >= 2 && (buf[0] == '/' || buf[0] == '\\') && (buf[1] == '/' || buf[1] == '\\')) start = 2;
    for (char *p = buf + start; *p; p++) {
        if (*p == '/' || *p == '\\') {
            char saved = *p;
            *p = '\0';
            _mkdir(buf);
            *p = saved;
        }
    }
    struct stat st;
    bool ok = (_mkdir(buf) == 0 || errno == EEXIST || (stat(buf, &st) == 0 && S_ISDIR(st.st_mode)));
#else
    for (char *p = buf + start; *p; p++) {
        if (*p == '/') {
            *p = '\0';
            mkdir(buf, 0755);
            *p = '/';
        }
    }
    struct stat st;
    bool ok = (mkdir(buf, 0755) == 0 || errno == EEXIST || (stat(buf, &st) == 0 && S_ISDIR(st.st_mode)));
#endif
    free(buf);
    return ok;
}

void removeDirRecursive(const char *dirPath) {
#ifdef _WIN32
    char pattern[SPM_PATH_BUF];
    if (!joinPath(pattern, sizeof(pattern), dirPath, "*")) return;
    WIN32_FIND_DATAA ffd;
    HANDLE hFind = FindFirstFileA(pattern, &ffd);
    if (hFind == INVALID_HANDLE_VALUE) return;
    do {
        if (strcmp(ffd.cFileName, ".") == 0 || strcmp(ffd.cFileName, "..") == 0) continue;
        char fullPath[SPM_PATH_BUF];
        if (!joinPath(fullPath, sizeof(fullPath), dirPath, ffd.cFileName)) continue;
        if (ffd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            if (ffd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) _rmdir(fullPath);
            else removeDirRecursive(fullPath);
        } else {
            DeleteFileA(fullPath);
        }
    } while (FindNextFileA(hFind, &ffd));
    FindClose(hFind);
    _rmdir(dirPath);
#else
    DIR *dir = opendir(dirPath);
    if (!dir) return;
    struct dirent *entry;
    while ((entry = readdir(dir)) != NULL) {
        if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0) continue;
        char fullPath[SPM_PATH_BUF];
        if (!joinPath(fullPath, sizeof(fullPath), dirPath, entry->d_name)) continue;
        struct stat st;
        if (lstat(fullPath, &st) == 0 && S_ISDIR(st.st_mode)) {
            removeDirRecursive(fullPath);
        } else {
            unlink(fullPath);
        }
    }
    closedir(dir);
    rmdir(dirPath);
#endif
}

bool copyFileBinary(const char *srcPath, const char *dstPath) {
    FILE *in = fopen(srcPath, "rb");
    if (!in) return false;
    FILE *out = fopen(dstPath, "wb");
    if (!out) {
        fclose(in);
        return false;
    }
    char buf[8192];
    size_t nr;
    bool ok = true;
    while ((nr = fread(buf, 1, sizeof(buf), in)) > 0) {
        if (fwrite(buf, 1, nr, out) != nr) {
            ok = false;
            break;
        }
    }
    fclose(in);
    fclose(out);
    return ok;
}

bool copyDirRecursive(const char *srcDir, const char *dstDir) {
    if (!ensureDirRecursive(dstDir)) return false;
#ifdef _WIN32
    char pattern[SPM_PATH_BUF];
    if (!joinPath(pattern, sizeof(pattern), srcDir, "*")) return false;
    WIN32_FIND_DATAA ffd;
    HANDLE hFind = FindFirstFileA(pattern, &ffd);
    if (hFind == INVALID_HANDLE_VALUE) return false;
    bool ok = true;
    do {
        if (strcmp(ffd.cFileName, ".") == 0 || strcmp(ffd.cFileName, "..") == 0) continue;
        if (strcmp(ffd.cFileName, ".git") == 0 || strcmp(ffd.cFileName, "dependencies") == 0) continue;
        char srcFull[SPM_PATH_BUF];
        char dstFull[SPM_PATH_BUF];
        if (!joinPath(srcFull, sizeof(srcFull), srcDir, ffd.cFileName) ||
            !joinPath(dstFull, sizeof(dstFull), dstDir, ffd.cFileName)) {
            ok = false;
            break;
        }
        if (ffd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            if (!(ffd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)) {
                if (!copyDirRecursive(srcFull, dstFull)) {
                    ok = false;
                    break;
                }
            }
        } else {
            if (!copyFileBinary(srcFull, dstFull)) {
                ok = false;
                break;
            }
        }
    } while (FindNextFileA(hFind, &ffd));
    FindClose(hFind);
    return ok;
#else
    DIR *dir = opendir(srcDir);
    if (!dir) return false;
    struct dirent *entry;
    bool ok = true;
    while ((entry = readdir(dir)) != NULL) {
        if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0) continue;
        if (strcmp(entry->d_name, ".git") == 0 || strcmp(entry->d_name, "dependencies") == 0) continue;
        char srcFull[SPM_PATH_BUF];
        char dstFull[SPM_PATH_BUF];
        if (!joinPath(srcFull, sizeof(srcFull), srcDir, entry->d_name) ||
            !joinPath(dstFull, sizeof(dstFull), dstDir, entry->d_name)) {
            ok = false;
            break;
        }
        struct stat st;
        if (lstat(srcFull, &st) != 0) continue;
        if (S_ISLNK(st.st_mode)) continue;
        if (S_ISDIR(st.st_mode)) {
            if (!copyDirRecursive(srcFull, dstFull)) {
                ok = false;
                break;
            }
        } else if (S_ISREG(st.st_mode)) {
            if (!copyFileBinary(srcFull, dstFull)) {
                ok = false;
                break;
            }
        }
    }
    closedir(dir);
    return ok;
#endif
}

void clearDirectoryContents(const char *dirPath) {
#ifdef _WIN32
    char pattern[SPM_PATH_BUF];
    if (!joinPath(pattern, sizeof(pattern), dirPath, "*")) return;
    WIN32_FIND_DATAA ffd;
    HANDLE hFind = FindFirstFileA(pattern, &ffd);
    if (hFind == INVALID_HANDLE_VALUE) return;
    char fullPath[SPM_PATH_BUF];
    do {
        if (strcmp(ffd.cFileName, ".") == 0 || strcmp(ffd.cFileName, "..") == 0) continue;
        if (joinPath(fullPath, sizeof(fullPath), dirPath, ffd.cFileName)) remove(fullPath);
    } while (FindNextFileA(hFind, &ffd));
    FindClose(hFind);
#else
    DIR *dir = opendir(dirPath);
    if (!dir) return;
    struct dirent *entry;
    char fullPath[SPM_PATH_BUF];
    while ((entry = readdir(dir)) != NULL) {
        if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0) continue;
        if (joinPath(fullPath, sizeof(fullPath), dirPath, entry->d_name)) remove(fullPath);
    }
    closedir(dir);
#endif
}

long long nowMillis(void) {
#ifdef _WIN32
    LARGE_INTEGER freq;
    LARGE_INTEGER counter;
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&counter);
    long long sec = counter.QuadPart / freq.QuadPart;
    long long rem = counter.QuadPart % freq.QuadPart;
    return sec * 1000LL + (rem * 1000LL) / freq.QuadPart;
#else
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long long)ts.tv_sec * 1000LL + (long long)(ts.tv_nsec / 1000000L);
#endif
}

typedef struct {
    uint32_t state[8];
    uint64_t bitCount;
    uint8_t buffer[64];
    uint32_t roundConstants[64];
} Sha256Context;

static uint32_t rotr32(uint32_t x, uint32_t n) {
    return (x >> n) | (x << (32u - n));
}

static void computeSha256Constants(uint32_t h0[8], uint32_t k[64]) {
    int found = 0;
    uint32_t candidate = 2;
    while (found < 64) {
        bool isPrime = true;
        for (uint32_t d = 2; d * d <= candidate; d++) {
            if (candidate % d == 0) {
                isPrime = false;
                break;
            }
        }
        if (isPrime) {
            if (found < 8) {
                double root = sqrt((double)candidate);
                h0[found] = (uint32_t)floor((root - floor(root)) * 4294967296.0);
            }
            double cube = cbrt((double)candidate);
            k[found] = (uint32_t)floor((cube - floor(cube)) * 4294967296.0);
            found++;
        }
        candidate++;
    }
}

static void sha256Transform(Sha256Context *ctx, const uint8_t block[64]) {
    uint32_t w[64];
    for (int i = 0; i < 16; i++) {
        w[i] = ((uint32_t)block[i * 4] << 24) |
               ((uint32_t)block[i * 4 + 1] << 16) |
               ((uint32_t)block[i * 4 + 2] << 8) |
               ((uint32_t)block[i * 4 + 3]);
    }
    for (int i = 16; i < 64; i++) {
        uint32_t s0 = rotr32(w[i - 15], 7) ^ rotr32(w[i - 15], 18) ^ (w[i - 15] >> 3);
        uint32_t s1 = rotr32(w[i - 2], 17) ^ rotr32(w[i - 2], 19) ^ (w[i - 2] >> 10);
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }

    uint32_t a = ctx->state[0];
    uint32_t b = ctx->state[1];
    uint32_t c = ctx->state[2];
    uint32_t d = ctx->state[3];
    uint32_t e = ctx->state[4];
    uint32_t f = ctx->state[5];
    uint32_t g = ctx->state[6];
    uint32_t h = ctx->state[7];

    for (int i = 0; i < 64; i++) {
        uint32_t s1 = rotr32(e, 6) ^ rotr32(e, 11) ^ rotr32(e, 25);
        uint32_t ch = (e & f) ^ ((~e) & g);
        uint32_t temp1 = h + s1 + ch + ctx->roundConstants[i] + w[i];
        uint32_t s0 = rotr32(a, 2) ^ rotr32(a, 13) ^ rotr32(a, 22);
        uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
        uint32_t temp2 = s0 + maj;
        h = g;
        g = f;
        f = e;
        e = d + temp1;
        d = c;
        c = b;
        b = a;
        a = temp1 + temp2;
    }

    ctx->state[0] += a;
    ctx->state[1] += b;
    ctx->state[2] += c;
    ctx->state[3] += d;
    ctx->state[4] += e;
    ctx->state[5] += f;
    ctx->state[6] += g;
    ctx->state[7] += h;
}

static void sha256Init(Sha256Context *ctx) {
    computeSha256Constants(ctx->state, ctx->roundConstants);
    ctx->bitCount = 0;
}

static void sha256Update(Sha256Context *ctx, const uint8_t *data, size_t len) {
    size_t idx = (size_t)((ctx->bitCount / 8) % 64);
    ctx->bitCount += (uint64_t)len * 8;
    size_t offset = 0;

    if (idx > 0 && idx + len >= 64) {
        size_t fill = 64 - idx;
        memcpy(ctx->buffer + idx, data, fill);
        sha256Transform(ctx, ctx->buffer);
        offset = fill;
        idx = 0;
    }
    while (offset + 64 <= len) {
        sha256Transform(ctx, data + offset);
        offset += 64;
    }
    if (offset < len) {
        memcpy(ctx->buffer + idx, data + offset, len - offset);
    }
}

static void sha256Final(Sha256Context *ctx, uint8_t digest[32]) {
    size_t idx = (size_t)((ctx->bitCount / 8) % 64);
    ctx->buffer[idx++] = 0x80;
    if (idx > 56) {
        while (idx < 64) ctx->buffer[idx++] = 0;
        sha256Transform(ctx, ctx->buffer);
        idx = 0;
    }
    while (idx < 56) ctx->buffer[idx++] = 0;
    uint64_t totalBits = ctx->bitCount;
    for (int i = 0; i < 8; i++) {
        ctx->buffer[63 - i] = (uint8_t)((totalBits >> (i * 8)) & 0xff);
    }
    sha256Transform(ctx, ctx->buffer);
    for (int i = 0; i < 8; i++) {
        digest[i * 4] = (uint8_t)((ctx->state[i] >> 24) & 0xff);
        digest[i * 4 + 1] = (uint8_t)((ctx->state[i] >> 16) & 0xff);
        digest[i * 4 + 2] = (uint8_t)((ctx->state[i] >> 8) & 0xff);
        digest[i * 4 + 3] = (uint8_t)(ctx->state[i] & 0xff);
    }
}

bool computeFileSha256(const char *filePath, char outHex[80]) {
    FILE *f = fopen(filePath, "rb");
    if (!f) return false;
    Sha256Context ctx;
    sha256Init(&ctx);
    uint8_t chunk[4096];
    size_t nr;
    while ((nr = fread(chunk, 1, sizeof(chunk), f)) > 0) {
        sha256Update(&ctx, chunk, nr);
    }
    fclose(f);
    uint8_t digest[32];
    sha256Final(&ctx, digest);
    memcpy(outHex, "sha256:", 7);
    for (int i = 0; i < 32; i++) {
        snprintf(outHex + 7 + i * 2, 3, "%02x", digest[i]);
    }
    return true;
}

bool computeDirSha256(const char *dirPath, char outHex[80]) {
    char sePath[SPM_PATH_BUF];
    if (!joinPath(sePath, sizeof(sePath), dirPath, "se.config.toml")) return false;
    return computeFileSha256(sePath, outHex);
}