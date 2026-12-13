/*
(C) 2026 github.com/fds-studio @ FDS
This program is licensed under AGPLv3 terms
SPDX-License-Identifier: AGPL-3.0-only
*/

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
        dst[lenA] = SPM_PATH_SEP[0];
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

bool joinRelPath(char *dst, size_t dstCap, const char *relPrefix, const char *name) {
    if (!dst || dstCap == 0 || !name) return false;
    if (!relPrefix || relPrefix[0] == '\0') {
        if (strlen(name) >= dstCap) return false;
        copyStr(dst, dstCap, name);
        return true;
    }
    size_t lenA = strlen(relPrefix);
    size_t lenB = strlen(name);
    if (lenA + 1u + lenB >= dstCap) return false;
    memcpy(dst, relPrefix, lenA);
    dst[lenA] = '/';
    memcpy(dst + lenA + 1u, name, lenB);
    dst[lenA + 1u + lenB] = '\0';
    return true;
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

static bool globMatchPath(const char *pat, const char *str) {
    while (*pat != '\0') {
        if (pat[0] == '*' && pat[1] == '*') {
            if (pat[2] == '\0') return true;
            if (pat[2] == '/') {
                if (globMatchPath(pat + 3, str)) return true;
                const char *cur = str;
                while (*cur != '\0') {
                    if (*cur == '/' && globMatchPath(pat + 3, cur + 1)) return true;
                    cur++;
                }
                return false;
            }
        }
        if (pat[0] == '*') {
            const char *cur = str;
            while (true) {
                if (globMatchPath(pat + 1, cur)) return true;
                if (*cur == '\0' || *cur == '/') break;
                cur++;
            }
            return false;
        }
        if (pat[0] == '?') {
            if (*str == '\0' || *str == '/') return false;
            pat++;
            str++;
            continue;
        }
        if (*pat != *str) return false;
        pat++;
        str++;
    }
    return *str == '\0';
}

static void addIgnoreRule(IgnoreList *list, const IgnoreRule *rule) {
    if (list->count >= list->capacity) {
        int nextCap = list->capacity == 0 ? 32 : list->capacity * 2;
        IgnoreRule *grown = realloc(list->rules, (size_t)nextCap * sizeof(IgnoreRule));
        if (!grown) return;
        list->rules = grown;
        list->capacity = nextCap;
    }
    list->rules[list->count++] = *rule;
}

void loadSpmIgnore(const char *dirPath, IgnoreList *outList) {
    memset(outList, 0, sizeof(IgnoreList));
    char ignorePath[SPM_PATH_BUF];
    if (!joinPath(ignorePath, sizeof(ignorePath), dirPath, ".spmignore")) return;
    FILE *f = spmFopen(ignorePath, "r");
    if (!f) return;

    char line[512];
    while (fgets(line, sizeof(line), f)) {
        trimNewline(line);
        size_t len = strlen(line);
        while (len > 0 && (line[len - 1] == ' ' || line[len - 1] == '\t')) {
            if (len >= 2 && line[len - 2] == '\\') break;
            line[--len] = '\0';
        }
        if (len == 0 || line[0] == '#') continue;

        const char *cursor = line;
        IgnoreRule rule;
        memset(&rule, 0, sizeof(rule));

        if (cursor[0] == '!') {
            rule.negated = true;
            cursor++;
        } else if (cursor[0] == '\\' && (cursor[1] == '#' || cursor[1] == '!')) {
            cursor++;
        }

        if (cursor[0] == '/') {
            rule.anchored = true;
            cursor++;
        }

        size_t patLen = strlen(cursor);
        while (patLen > 0 && cursor[patLen - 1] == '/') {
            rule.dirOnly = true;
            patLen--;
        }
        if (patLen == 0 || patLen >= sizeof(rule.pattern)) continue;

        memcpy(rule.pattern, cursor, patLen);
        rule.pattern[patLen] = '\0';

        if (!rule.anchored && strchr(rule.pattern, '/') != NULL) {
            rule.anchored = true;
        }
        addIgnoreRule(outList, &rule);
    }
    fclose(f);
}

void freeIgnoreList(IgnoreList *list) {
    free(list->rules);
    list->rules = NULL;
    list->count = 0;
    list->capacity = 0;
}

bool isPathIgnored(const IgnoreList *list, const char *relPath, const char *entryName, bool isDir) {
    if (strcmp(entryName, ".git") == 0 ||
        strcmp(entryName, "dependencies") == 0 ||
        strcmp(entryName, ".spmignore") == 0) {
        return true;
    }
    if (!list || list->count == 0) return false;

    bool ignored = false;
    for (int i = 0; i < list->count; i++) {
        const IgnoreRule *rule = &list->rules[i];
        if (rule->dirOnly && !isDir) continue;
        bool matched = rule->anchored
            ? globMatchPath(rule->pattern, relPath)
            : globMatchPath(rule->pattern, entryName);
        if (matched) {
            ignored = !rule->negated;
        }
    }
    return ignored;
}

bool copyFileBinary(const char *srcPath, const char *dstPath) {
    FILE *in = spmFopen(srcPath, "rb");
    if (!in) return false;
    FILE *out = spmFopen(dstPath, "wb");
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
    return copyDirFiltered(srcDir, dstDir, "", NULL);
}

#ifndef _WIN32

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

FILE* spmFopen(const char *path, const char *mode) {
    return fopen(path, mode);
}

int spmRemove(const char *path) {
    return remove(path);
}

bool spmRename(const char *srcPath, const char *dstPath) {
    return rename(srcPath, dstPath) == 0;
}

bool spmIsDir(const char *path) {
    struct stat st;
    return stat(path, &st) == 0 && S_ISDIR(st.st_mode);
}

bool spmIsRegularFile(const char *path) {
    struct stat st;
    return stat(path, &st) == 0 && S_ISREG(st.st_mode);
}

bool spmAccessExec(const char *path) {
    return access(path, X_OK) == 0;
}

bool spmFullPath(const char *path, char *outPath, size_t maxLen) {
    char resolved[SPM_PATH_BUF];
    if (!realpath(path, resolved)) return false;
    copyStr(outPath, maxLen, resolved);
    return true;
}

bool spmRestrictOwner(const char *path) {
    return chmod(path, 0600) == 0;
}

bool spmGetExecutablePath(char *outPath, size_t maxLen) {
#if defined(__APPLE__)
    uint32_t sz = (uint32_t)maxLen;
    return _NSGetExecutablePath(outPath, &sz) == 0;
#else
    ssize_t n = readlink("/proc/self/exe", outPath, maxLen - 1);
    if (n <= 0) return false;
    outPath[n] = '\0';
    return true;
#endif
}

void spmGetDefaultPrefix(char *outPrefix, size_t maxLen) {
    const char *home = getenv("HOME");
    if (!joinPath(outPrefix, maxLen, home ? home : "/usr/local", ".local")) {
        copyStr(outPrefix, maxLen, "/usr/local");
    }
}

void spmGetDefaultCredentialsPath(char *outPath, size_t maxLen) {
    const char *home = getenv("HOME");
    if (!joinPath3(outPath, maxLen, home ? home : ".", ".spp", "credentials")) {
        copyStr(outPath, maxLen, "credentials");
    }
}

void spmReadSecretPrompt(const char *prompt, char *outBuf, size_t maxLen) {
    printf("%s", prompt);
    fflush(stdout);
    struct termios oldTerm;
    struct termios newTerm;
    bool echoDisabled = false;
    if (isatty(STDIN_FILENO) != 0 && tcgetattr(STDIN_FILENO, &oldTerm) == 0) {
        newTerm = oldTerm;
        newTerm.c_lflag &= ~(tcflag_t)ECHO;
        if (tcsetattr(STDIN_FILENO, TCSANOW, &newTerm) == 0) {
            echoDisabled = true;
        }
    }
    if (!fgets(outBuf, (int)maxLen, stdin)) outBuf[0] = '\0';
    if (echoDisabled) {
        tcsetattr(STDIN_FILENO, TCSANOW, &oldTerm);
        printf("\n");
    }
    trimNewline(outBuf);
}

void ensureDirSingle(const char *path) {
    mkdir(path, 0755);
}

bool ensureDirRecursive(const char *path) {
    if (!path || !path[0]) return false;
    size_t len = strlen(path);
    char *buf = malloc(len + 1);
    if (!buf) return false;
    memcpy(buf, path, len + 1);
    for (char *p = buf + 1; *p; p++) {
        if (*p == '/') {
            *p = '\0';
            mkdir(buf, 0755);
            *p = '/';
        }
    }
    struct stat st;
    bool ok = (mkdir(buf, 0755) == 0 || errno == EEXIST || (stat(buf, &st) == 0 && S_ISDIR(st.st_mode)));
    free(buf);
    return ok;
}

void removeDirRecursive(const char *dirPath) {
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
}

bool copyDirFiltered(const char *srcDir, const char *dstDir, const char *relPrefix, const IgnoreList *ignores) {
    if (!ensureDirRecursive(dstDir)) return false;
    DIR *dir = opendir(srcDir);
    if (!dir) return false;
    struct dirent *entry;
    bool ok = true;
    while ((entry = readdir(dir)) != NULL) {
        if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0) continue;

        char srcFull[SPM_PATH_BUF];
        char dstFull[SPM_PATH_BUF];
        char relChild[SPM_PATH_BUF];
        if (!joinPath(srcFull, sizeof(srcFull), srcDir, entry->d_name) ||
            !joinPath(dstFull, sizeof(dstFull), dstDir, entry->d_name) ||
            !joinRelPath(relChild, sizeof(relChild), relPrefix, entry->d_name)) {
            ok = false;
            break;
        }
        struct stat st;
        if (lstat(srcFull, &st) != 0) continue;
        if (S_ISLNK(st.st_mode)) continue;

        bool isDir = S_ISDIR(st.st_mode);
        if (isPathIgnored(ignores, relChild, entry->d_name, isDir)) continue;

        if (isDir) {
            if (!copyDirFiltered(srcFull, dstFull, relChild, ignores)) {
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
}

void clearDirectoryContents(const char *dirPath) {
    DIR *dir = opendir(dirPath);
    if (!dir) return;
    struct dirent *entry;
    char fullPath[SPM_PATH_BUF];
    while ((entry = readdir(dir)) != NULL) {
        if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0) continue;
        if (joinPath(fullPath, sizeof(fullPath), dirPath, entry->d_name)) remove(fullPath);
    }
    closedir(dir);
}

bool spmCollectSppFiles(const char *dirPath, char ***outFiles, int *outCount) {
    *outFiles = NULL;
    *outCount = 0;
    DIR *dir = opendir(dirPath);
    if (!dir) return false;
    struct dirent *entry;
    while ((entry = readdir(dir)) != NULL) {
        size_t len = strlen(entry->d_name);
        if (len >= 4 && strcmp(entry->d_name + len - 4, ".spp") == 0) {
            char fullPath[SPM_PATH_BUF];
            if (joinPath(fullPath, sizeof(fullPath), dirPath, entry->d_name)) {
                char **grown = realloc(*outFiles, (size_t)(*outCount + 1) * sizeof(char*));
                if (grown) {
                    *outFiles = grown;
                    (*outFiles)[(*outCount)++] = strdup(fullPath);
                }
            }
        }
    }
    closedir(dir);
    return true;
}

long long nowMillis(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long long)ts.tv_sec * 1000LL + (long long)(ts.tv_nsec / 1000000L);
}

#endif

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
    FILE *f = spmFopen(filePath, "rb");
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