/*
(C) 2026 github.com/fds-studio @ FDS
This program is licensed under AGPLv3 terms
SPDX-License-Identifier: AGPL-3.0-only
*/

#include "modules/sppc.h"
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

void logMessage(LogLevel level, const char *format, ...) {
    const char *prefix = "info: ";
    if (level == LogLevelDebug) prefix = "debug: ";
    else if (level == LogLevelWarn) prefix = "warning: ";
    else if (level == LogLevelError) prefix = "error: ";
    else if (level == LogLevelFatal) prefix = "fatal: ";

    printf("%s", prefix);
    va_list args;
    va_start(args, format);
    vprintf(format, args);
    va_end(args);
    printf("\n");
}

static void renderLinePointer(const char *source, const char *filePath, int line, int column) {
    fprintf(stderr, "  --> %s:%d:%d\n", filePath, line, column);

    int currentLine = 1;
    const char *lineStart = source;
    for (const char *cursor = source; *cursor; cursor++) {
        if (currentLine == line) {
            lineStart = cursor;
            break;
        }
        if (*cursor == '\n') currentLine++;
    }

    const char *lineEnd = lineStart;
    while (*lineEnd && *lineEnd != '\n') lineEnd++;

    int lineLen = (int)(lineEnd - lineStart);
    if (lineLen < 0) lineLen = 0;
    char *displayLine = malloc((size_t)lineLen + 1);
    if (!displayLine) return;
    memcpy(displayLine, lineStart, (size_t)lineLen);
    displayLine[lineLen] = '\0';

    fprintf(stderr, "   |\n");
    fprintf(stderr, "%2d | %s\n", line, displayLine);
    fprintf(stderr, "   | ");
    for (int i = 1; i < column; i++) fprintf(stderr, " ");
    fprintf(stderr, "^\n\n");

    free(displayLine);
}

void printSourceSnippet(const char *source, const char *filePath, int line, int column, const char *message) {
    logMessage(LogLevelError, "%s", message);
    renderLinePointer(source, filePath, line, column);
}

void printDiagnosticNote(const char *source, const char *filePath, int line, int column, const char *message) {
    fprintf(stderr, "note: %s\n", message);
    renderLinePointer(source, filePath, line, column);
}

#ifdef _WIN32
static void appendWinQuotedArg(CharBuffer *buf, const char *arg) {
    bool needQuotes = (*arg == '\0');
    for (const char *p = arg; *p; p++) {
        if (*p == ' ' || *p == '\t' || *p == '"') {
            needQuotes = true;
            break;
        }
    }
    if (!needQuotes) {
        for (const char *p = arg; *p; p++) charBufferPush(buf, *p);
        return;
    }
    charBufferPush(buf, '"');
    const char *p = arg;
    while (*p) {
        size_t bsCount = 0;
        while (*p == '\\') { bsCount++; p++; }
        if (*p == '\0') {
            for (size_t i = 0; i < bsCount * 2; i++) charBufferPush(buf, '\\');
            break;
        } else if (*p == '"') {
            for (size_t i = 0; i < bsCount * 2 + 1; i++) charBufferPush(buf, '\\');
            charBufferPush(buf, '"');
            p++;
        } else {
            for (size_t i = 0; i < bsCount; i++) charBufferPush(buf, '\\');
            charBufferPush(buf, *p);
            p++;
        }
    }
    charBufferPush(buf, '"');
}

static int runSubprocess(char *const argv[], const char *logPath) {
    if (!argv || !argv[0]) return -1;

    CharBuffer cmdLine;
    charBufferInit(&cmdLine);
    for (int i = 0; argv[i]; i++) {
        if (i > 0) charBufferPush(&cmdLine, ' ');
        appendWinQuotedArg(&cmdLine, argv[i]);
    }

    STARTUPINFOA si;
    PROCESS_INFORMATION pi;
    ZeroMemory(&si, sizeof(si));
    si.cb = sizeof(si);
    ZeroMemory(&pi, sizeof(pi));

    HANDLE hLog = INVALID_HANDLE_VALUE;
    BOOL inheritHandles = FALSE;
    if (logPath) {
        SECURITY_ATTRIBUTES sa;
        sa.nLength = sizeof(sa);
        sa.lpSecurityDescriptor = NULL;
        sa.bInheritHandle = TRUE;
        hLog = CreateFileA(logPath, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                           &sa, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
        if (hLog == INVALID_HANDLE_VALUE) {
            free(cmdLine.data);
            return -1;
        }
        si.dwFlags = STARTF_USESTDHANDLES;
        si.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
        si.hStdOutput = hLog;
        si.hStdError = hLog;
        inheritHandles = TRUE;
    }

    BOOL ok = CreateProcessA(NULL, cmdLine.data, NULL, NULL, inheritHandles, 0, NULL, NULL, &si, &pi);
    free(cmdLine.data);
    if (hLog != INVALID_HANDLE_VALUE) CloseHandle(hLog);
    if (!ok) return -1;

    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD exitCode = 1;
    GetExitCodeProcess(pi.hProcess, &exitCode);
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    return (int)exitCode;
}
#else
static int runSubprocess(char *const argv[], const char *logPath) {
    pid_t pid = fork();
    if (pid < 0) return -1;
    if (pid == 0) {
        if (logPath) {
            int logFd = open(logPath, O_WRONLY | O_CREAT | O_TRUNC, 0600);
            if (logFd < 0) _exit(127);
            dup2(logFd, STDOUT_FILENO);
            dup2(logFd, STDERR_FILENO);
            close(logFd);
        }
        execvp(argv[0], argv);
        _exit(127);
    }
    int status = 0;
    if (waitpid(pid, &status, 0) < 0) return -1;
    if (WIFEXITED(status)) return WEXITSTATUS(status);
    return -1;
}
#endif

static bool isValidOptFlag(const char *flag) {
    if (!flag) return false;
    if (strcmp(flag, "-g") == 0) return true;
    if (strcmp(flag, "-O0") == 0 || strcmp(flag, "-O1") == 0 ||
        strcmp(flag, "-O2") == 0 || strcmp(flag, "-O3") == 0 ||
        strcmp(flag, "-Os") == 0 || strcmp(flag, "-Og") == 0 ||
        strcmp(flag, "-Ofast") == 0) {
        return true;
    }
    return false;
}

static bool isValidTargetTriple(const char *triple) {
    if (!triple || triple[0] == '\0' || triple[0] == '-') return false;
    size_t len = strlen(triple);
    if (len >= 128) return false;
    for (size_t i = 0; i < len; i++) {
        unsigned char ch = (unsigned char)triple[i];
        if (!isalnum(ch) && ch != '_' && ch != '-' && ch != '.') return false;
    }
    return true;
}

static void freeCompilerOptions(CompilerOptions *options) {
    for (int i = 0; i < options->packageCount; i++) {
        free(options->packages[i].name);
        free(options->packages[i].configPath);
    }
    free(options->packages);
    options->packages = NULL;
    options->packageCount = 0;
}

static int runRepl(const char *compilerBin) {
    char tmpDir[PATH_MAX];
#ifdef _WIN32
    char tempBase[PATH_MAX - 64];
    DWORD tlen = GetTempPathA(sizeof(tempBase), tempBase);
    if (tlen == 0 || tlen >= sizeof(tempBase)) {
        snprintf(tempBase, sizeof(tempBase), ".\\");
    }
    bool created = false;
    DWORD pid = GetCurrentProcessId();
    for (int attempt = 0; attempt < 64; attempt++) {
        snprintf(tmpDir, sizeof(tmpDir), "%ssppc_repl_%lu_%d", tempBase, (unsigned long)pid, attempt);
        if (_mkdir(tmpDir) == 0) {
            created = true;
            break;
        }
    }
    if (!created) {
        logMessage(LogLevelFatal, "cannot create temporary repl directory");
        return 1;
    }
#else
    snprintf(tmpDir, sizeof(tmpDir), "/tmp/sppc_repl_XXXXXX");
    if (!mkdtemp(tmpDir)) {
        logMessage(LogLevelFatal, "cannot create temporary repl directory");
        return 1;
    }
#endif

    char unitSppPath[PATH_MAX + 32];
    char unitCPath[PATH_MAX + 32];
    char unitBinPath[PATH_MAX + 32];
    char errLogPath[PATH_MAX + 32];
    snprintf(unitSppPath, sizeof(unitSppPath), "%s/unit.spp", tmpDir);
    snprintf(unitCPath, sizeof(unitCPath), "%s/unit.c", tmpDir);
#ifdef _WIN32
    snprintf(unitBinPath, sizeof(unitBinPath), "%s/unit_bin.exe", tmpDir);
#else
    snprintf(unitBinPath, sizeof(unitBinPath), "%s/unit_bin", tmpDir);
#endif
    snprintf(errLogPath, sizeof(errLogPath), "%s/err.log", tmpDir);

    printf("S++ v1.0.0 REPL (:help, :clear, :quit)\n");

    CharBuffer prelude;
    charBufferInit(&prelude);
    char line[2048];

    while (true) {
        printf("spp> ");
        fflush(stdout);
        if (!fgets(line, sizeof(line), stdin)) break;

        size_t len = strlen(line);
        while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r')) line[--len] = '\0';
        if (len == 0) continue;

        if (strcmp(line, ":quit") == 0 || strcmp(line, ":exit") == 0) break;
        if (strcmp(line, ":clear") == 0) {
            free(prelude.data);
            charBufferInit(&prelude);
            printf("info: cleared repl state\n");
            continue;
        }
        if (strcmp(line, ":help") == 0) {
            printf("commands: :clear (reset session), :quit (exit)\n");
            continue;
        }

        bool isTopLevel = (strncmp(line, "import ", 7) == 0 ||
                           strncmp(line, "declare function ", 17) == 0 ||
                           strncmp(line, "declare struct ", 15) == 0);
        bool isDecl = (strncmp(line, "declare ", 8) == 0);

        char stmtBuf[2100];
        if (line[len - 1] != ';' && line[len - 1] != '}') {
            snprintf(stmtBuf, sizeof(stmtBuf), "%s;", line);
        } else {
            snprintf(stmtBuf, sizeof(stmtBuf), "%s", line);
        }

        FILE *tmp = fopen(unitSppPath, "w");
        if (!tmp) continue;
        fprintf(tmp, "%s\n", prelude.data);
        if (isTopLevel) {
            fprintf(tmp, "%s\ndeclare function Main() { exit 0; }\n", stmtBuf);
        } else {
            fprintf(tmp, "declare function Main() {\n%s\n}\n", stmtBuf);
        }
        fclose(tmp);

        char *buildArgs[] = {
            (char *)compilerBin,
            unitSppPath,
            "--emit-c",
            unitCPath,
            "-o",
            unitBinPath,
            "--allow-foreign",
            NULL
        };

        if (runSubprocess(buildArgs, errLogPath) != 0) {
            FILE *errLog = fopen(errLogPath, "r");
            if (errLog) {
                char errLine[512];
                while (fgets(errLine, sizeof(errLine), errLog)) fputs(errLine, stderr);
                fclose(errLog);
            }
            continue;
        }

        if (isTopLevel || isDecl) {
            for (int i = 0; stmtBuf[i]; i++) charBufferPush(&prelude, stmtBuf[i]);
            charBufferPush(&prelude, '\n');
        }
        if (!isTopLevel) {
            char *runArgs[] = { unitBinPath, NULL };
            runSubprocess(runArgs, NULL);
        }
    }

    remove(unitSppPath);
    remove(unitCPath);
    remove(unitBinPath);
    remove(errLogPath);
#ifdef _WIN32
    _rmdir(tmpDir);
#else
    rmdir(tmpDir);
#endif
    free(prelude.data);
    return 0;
}

int main(int argc, char **argv) {
    if (argc < 2) {
        logMessage(LogLevelFatal, "usage: sppc <file.spp|fmt|repl> [options]");
        return 1;
    }

    if (strcmp(argv[1], "--version") == 0 || strcmp(argv[1], "-v") == 0) {
        printf("sppc v1.0.0\n");
        return 0;
    }

    if (strcmp(argv[1], "repl") == 0) {
        return runRepl(argv[0]);
    }

    if (strcmp(argv[1], "fmt") == 0) {
        if (argc < 3) {
            logMessage(LogLevelFatal, "usage: sppc fmt <file.spp> [--check]");
            return 1;
        }
        const char *targetPath = NULL;
        bool checkFmt = false;
        for (int i = 2; i < argc; i++) {
            if (strcmp(argv[i], "--check") == 0) checkFmt = true;
            else targetPath = argv[i];
        }
        if (!targetPath) {
            logMessage(LogLevelFatal, "no target file specified for fmt");
            return 1;
        }
        return formatSppFile(targetPath, checkFmt) ? 0 : 1;
    }

    CompilerOptions options = { NULL, NULL, "output.c", "-O0", NULL, false, false, false, false, NULL, 0 };

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--allow-foreign") == 0) {
            options.allowForeign = true;
        } else if (strcmp(argv[i], "--check") == 0 || strcmp(argv[i], "-c") == 0) {
            options.checkOnly = true;
        } else if (strcmp(argv[i], "--keep-c") == 0) {
            options.keepC = true;
        } else if (strcmp(argv[i], "--sanitize") == 0) {
            options.sanitize = true;
        } else if (strcmp(argv[i], "--target") == 0 && i + 1 < argc) {
            const char *triple = argv[++i];
            if (!isValidTargetTriple(triple)) {
                logMessage(LogLevelFatal, "invalid target triple '%s'", triple);
                freeCompilerOptions(&options);
                return 1;
            }
            options.targetTriple = triple;
        } else if (strcmp(argv[i], "--emit-c") == 0 && i + 1 < argc) {
            options.cOutput = argv[++i];
            options.keepC = true;
        } else if (strcmp(argv[i], "-o") == 0 && i + 1 < argc) {
            options.binaryOutput = argv[++i];
        } else if (strcmp(argv[i], "--pkg") == 0 && i + 1 < argc) {
            char *arg = argv[++i];
            char *eq = strchr(arg, '=');
            if (eq) {
                *eq = '\0';
                PackageMapping *grown = realloc(options.packages, (size_t)(options.packageCount + 1) * sizeof(PackageMapping));
                if (!grown) {
                    freeCompilerOptions(&options);
                    return 1;
                }
                options.packages = grown;
                options.packages[options.packageCount].name = strdup(arg);
                options.packages[options.packageCount].configPath = strdup(eq + 1);
                options.packageCount++;
            }
        } else if (strncmp(argv[i], "-O", 2) == 0 || strcmp(argv[i], "-g") == 0) {
            if (!isValidOptFlag(argv[i])) {
                logMessage(LogLevelFatal, "unsupported optimization flag '%s'", argv[i]);
                freeCompilerOptions(&options);
                return 1;
            }
            options.optLevel = argv[i];
        } else if (argv[i][0] != '-') {
            options.inputPath = argv[i];
        }
    }

    if (!options.inputPath) {
        logMessage(LogLevelFatal, "no input file specified");
        freeCompilerOptions(&options);
        return 1;
    }

    logMessage(LogLevelInfo, "compiling target file '%s'", options.inputPath);

    size_t readBytes = 0;
    char *sourceText = readRegularFile(options.inputPath, &readBytes);
    if (!sourceText) {
        logMessage(LogLevelFatal, "cannot open input file '%s'", options.inputPath);
        freeCompilerOptions(&options);
        return 1;
    }

    logMessage(LogLevelDebug, "lexing %zu bytes of source code", readBytes);
    TokenList tokens = lex(sourceText);

    int stmtCount = 0;
    char *error = NULL;
    int errorLine = 1;
    int errorCol = 1;

    logMessage(LogLevelDebug, "parsing statement nodes");
    Stmt **program = parseProgram(tokens, &stmtCount, &error, &errorLine, &errorCol);
    if (error) {
        printSourceSnippet(sourceText, options.inputPath, errorLine, errorCol, error);
        free(error);
        freeTokenList(&tokens);
        free(sourceText);
        freeCompilerOptions(&options);
        return 1;
    }

    logMessage(LogLevelDebug, "resolving module imports");
    if (!resolveImports(&program, &stmtCount, &options, sourceText, options.inputPath)) {
        freeProgram(program, stmtCount);
        freeTokenList(&tokens);
        free(sourceText);
        freeCompilerOptions(&options);
        return 1;
    }

    logMessage(LogLevelDebug, "running semantic validation pass");
    if (!validateProgram(program, stmtCount, sourceText, options.inputPath, options.allowForeign)) {
        logMessage(LogLevelFatal, "semantic analysis failed with errors");
        freeProgram(program, stmtCount);
        freeTokenList(&tokens);
        free(sourceText);
        freeCompilerOptions(&options);
        return 1;
    }

    eliminateDeadCode(&program, &stmtCount);

    if (options.checkOnly) {
        logMessage(LogLevelInfo, "syntax and semantic check passed");
        freeProgram(program, stmtCount);
        freeTokenList(&tokens);
        free(sourceText);
        freeCompilerOptions(&options);
        return 0;
    }

    FILE *targetFile = fopen(options.cOutput, "w");
    if (!targetFile) {
        logMessage(LogLevelFatal, "cannot write %s", options.cOutput);
        freeProgram(program, stmtCount);
        freeTokenList(&tokens);
        free(sourceText);
        freeCompilerOptions(&options);
        return 1;
    }

    logMessage(LogLevelDebug, "emitting c translation unit to '%s'", options.cOutput);
    if (!emitProgram(targetFile, program, stmtCount, &error)) {
        fclose(targetFile);
        logMessage(LogLevelFatal, "emission error: %s", error);
        free(error);
        freeProgram(program, stmtCount);
        freeTokenList(&tokens);
        free(sourceText);
        freeCompilerOptions(&options);
        return 1;
    }

    fclose(targetFile);
    freeProgram(program, stmtCount);
    freeTokenList(&tokens);
    free(sourceText);
    logMessage(LogLevelInfo, "compilation successful: wrote '%s'", options.cOutput);

    if (options.binaryOutput) {
        char compilerTool[256];
        if (options.targetTriple) {
            snprintf(compilerTool, sizeof(compilerTool), "%s-gcc", options.targetTriple);
        } else {
            snprintf(compilerTool, sizeof(compilerTool), "gcc");
        }

        char *gccArgs[16];
        int argIdx = 0;
        gccArgs[argIdx++] = compilerTool;
        gccArgs[argIdx++] = "-std=c99";
        gccArgs[argIdx++] = (char *)options.optLevel;
        if (options.sanitize) {
            gccArgs[argIdx++] = "-fsanitize=address,undefined";
            gccArgs[argIdx++] = "-g";
        }
        gccArgs[argIdx++] = (char *)options.cOutput;
        gccArgs[argIdx++] = "-o";
        gccArgs[argIdx++] = (char *)options.binaryOutput;
        #ifndef _WIN32
            gccArgs[argIdx++] = "-lm";
        #endif
        gccArgs[argIdx] = NULL;

        logMessage(LogLevelInfo, "building native binary '%s' (%s)", options.binaryOutput, options.optLevel);
        int exitStatus = runSubprocess(gccArgs, NULL);
        if (exitStatus != 0) {
            logMessage(LogLevelFatal, "c backend compiler failed with exit code %d", exitStatus);
            freeCompilerOptions(&options);
            return 1;
        }
        if (!options.keepC) {
            remove(options.cOutput);
            logMessage(LogLevelDebug, "removed temporary artifact '%s'", options.cOutput);
        }
        logMessage(LogLevelInfo, "binary build complete: '%s'", options.binaryOutput);
        }

    freeCompilerOptions(&options);
    return 0;
}