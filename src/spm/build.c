/*
(C) 2026 github.com/fds-studio @ FDS
This program is licensed under AGPLv3 terms
SPDX-License-Identifier: AGPL-3.0-only
*/

#include "spm.h"

static void printCommandArgs(char *const argv[]) {
    if (effectiveLogLevel() < LogInfo) return;
    printf("info:");
    for (int i = 0; argv[i]; i++) printf(" %s", argv[i]);
    printf("\n");
}

static bool graphHasPackage(const ResolvedGraph *graph, const char *name) {
    for (int i = 0; i < graph->pkgCount; i++) {
        if (strcmp(graph->names[i], name) == 0) return true;
    }
    return false;
}

static void graphAddLib(ResolvedGraph *graph, const char *libName) {
    if (!isIdentifierChars(libName)) return;
    for (int i = 0; i < graph->libCount; i++) {
        if (strcmp(graph->libs[i], libName) == 0) return;
    }
    if (graph->libCount < SPM_MAX_ENTRIES) {
        copyStr(graph->libs[graph->libCount++], sizeof(graph->libs[0]), libName);
    }
}

static void graphCollectPackage(ResolvedGraph *graph, const SpmConfig *cfg, const char *pkgName, const char *explicitSePath) {
    if (!isIdentifierChars(pkgName) || graphHasPackage(graph, pkgName)) return;
    if (graph->pkgCount >= SPM_MAX_ENTRIES * 2) return;

    char sePath[SPM_PATH_BUF] = "";
    if (explicitSePath && explicitSePath[0]) {
        if (spmIsDir(explicitSePath)) {
            joinPath(sePath, sizeof(sePath), explicitSePath, "se.config.toml");
        } else {
            copyStr(sePath, sizeof(sePath), explicitSePath);
        }
    } else {
        for (int i = 0; i < cfg->localCount; i++) {
            if (strcmp(cfg->locals[i].key, pkgName) == 0) {
                if (spmIsDir(cfg->locals[i].value)) {
                    joinPath(sePath, sizeof(sePath), cfg->locals[i].value, "se.config.toml");
                } else {
                    copyStr(sePath, sizeof(sePath), cfg->locals[i].value);
                }
                break;
            }
        }
        if (!sePath[0]) {
            char verBuf[64];
            if (!resolveInstalledModulePath(pkgName, sePath, sizeof(sePath), verBuf, sizeof(verBuf))) {
                resolveStdPackagePath(pkgName, sePath, sizeof(sePath), verBuf, sizeof(verBuf));
            }
        }
    }

    if (!sePath[0]) return;
    SeManifest man;
    if (!readSeManifest(sePath, &man)) return;

    int idx = graph->pkgCount++;
    copyStr(graph->names[idx], sizeof(graph->names[0]), pkgName);
    copyStr(graph->paths[idx], sizeof(graph->paths[0]), sePath);

    for (int i = 0; i < man.libCount; i++) {
        graphAddLib(graph, man.libs[i]);
    }
    for (int i = 0; i < man.depCount; i++) {
        graphCollectPackage(graph, cfg, man.deps[i].key, NULL);
    }
}

int cmdInit(void) {
    char projectName[128];
    char description[256];

    printf("project name: ");
    if (!fgets(projectName, sizeof(projectName), stdin)) return 1;
    trimNewline(projectName);
    if (!isIdentifierChars(projectName)) {
        logOut(LogFatal, "invalid project name '%s'", projectName);
        return 1;
    }

    printf("description: ");
    if (!fgets(description, sizeof(description), stdin)) return 1;
    trimNewline(description);

    ensureDirSingle("src");
    ensureDirRecursive("src" SPM_PATH_SEP "SPPCache");
    ensureDirRecursive("src" SPM_PATH_SEP "SPPOutput");
    ensureDirSingle("dependencies");

    FILE *toml = spmFopen("spm.config.toml", "w");
    if (!toml) {
        logOut(LogFatal, "failed creating spm.config.toml");
        return 1;
    }
    fprintf(toml,
        "[init]\n"
        "name = \"%s\"\n"
        "description = \"%s\"\n"
        "version = \"0.1.0\"\n"
        "libs = [\"m\"]\n\n"
        "[scripts]\n"
        "entry = \"src/main.spp\"\n\n"
        "[dependencies]\n\n"
        "[dev-dependencies]\n\n"
        "[local]\n",
        projectName, description);
    fclose(toml);

    FILE *mainSpp = spmFopen("src/main.spp", "w");
    if (!mainSpp) return 1;
    fprintf(mainSpp,
        "declare function Main() {\n"
        "    printf(\"Hello, World!\");\n"
        "    exit;\n"
        "}\n");
    fclose(mainSpp);

    FILE *gitignore = spmFopen(".gitignore", "w");
    if (gitignore) {
        fprintf(gitignore, "*.tmp\nSPPOutput/\nSPPCache/\ndependencies/\n");
        fclose(gitignore);
    }

    logOut(LogInfo, "initialized project '%s'", projectName);
    return 0;
}

int cmdClean(void) {
    clearDirectoryContents("src" SPM_PATH_SEP "SPPCache");
    clearDirectoryContents("src" SPM_PATH_SEP "SPPOutput");
    logOut(LogInfo, "cleaned src/SPPCache and src/SPPOutput");
    return 0;
}

int buildTarget(SpmConfig *cfg, const char *targetPath, const char *outputName, int extraArgc, char **extraArgv, bool quiet, bool useSanitize) {
    if (!isIdentifierChars(outputName)) {
        logOut(LogFatal, "invalid build output name '%s'", outputName);
        return 1;
    }
    ensureDirSingle("src");
    ensureDirRecursive("src" SPM_PATH_SEP "SPPCache");
    ensureDirRecursive("src" SPM_PATH_SEP "SPPOutput");

    ResolvedGraph graph;
    memset(&graph, 0, sizeof(graph));
    for (int i = 0; i < cfg->libCount; i++) graphAddLib(&graph, cfg->libs[i]);
    for (int i = 0; i < cfg->localCount; i++) graphCollectPackage(&graph, cfg, cfg->locals[i].key, cfg->locals[i].value);
    for (int i = 0; i < cfg->depCount; i++) graphCollectPackage(&graph, cfg, cfg->deps[i].key, NULL);
    for (int i = 0; i < cfg->devDepCount; i++) graphCollectPackage(&graph, cfg, cfg->devDeps[i].key, NULL);

    char cArtifact[256];
    char binArtifact[256];
    snprintf(cArtifact, sizeof(cArtifact), "src%sSPPCache%s%s.c", SPM_PATH_SEP, SPM_PATH_SEP, outputName);
    snprintf(binArtifact, sizeof(binArtifact), "src%sSPPOutput%s%s%s", SPM_PATH_SEP, SPM_PATH_SEP, outputName, SPM_EXE_EXT);

    ArgList sppcArgs = { NULL, 0, 0 };
    argListPush(&sppcArgs, "sppc");
    argListPush(&sppcArgs, targetPath);
    argListPush(&sppcArgs, "--emit-c");
    argListPush(&sppcArgs, cArtifact);
    argListPush(&sppcArgs, "--keep-c");

    for (int i = 0; i < graph.pkgCount; i++) {
        char pkgArg[SPM_LARGE_BUF];
        snprintf(pkgArg, sizeof(pkgArg), "%s=%s", graph.names[i], graph.paths[i]);
        argListPush(&sppcArgs, "--pkg");
        argListPush(&sppcArgs, pkgArg);
    }
    for (int i = 0; i < extraArgc; i++) {
        if (strcmp(extraArgv[i], "-v") == 0 || strcmp(extraArgv[i], "-vv") == 0 ||
            strcmp(extraArgv[i], "-vvv") == 0 || strcmp(extraArgv[i], "--verbose") == 0 ||
            strcmp(extraArgv[i], "-q") == 0 || strcmp(extraArgv[i], "-qq") == 0 ||
            strcmp(extraArgv[i], "-qqq") == 0 || strcmp(extraArgv[i], "--quiet") == 0) {
            continue;
        }
        argListPush(&sppcArgs, extraArgv[i]);
    }

    if (!quiet) printCommandArgs(sppcArgs.items);
    int rc = runSubprocess(sppcArgs.items, quiet || (effectiveLogLevel() < LogInfo));
    argListFree(&sppcArgs);
    if (rc != 0) return 1;

    ArgList gccArgs = { NULL, 0, 0 };
    argListPush(&gccArgs, "gcc");
    argListPush(&gccArgs, "-std=c99");
    argListPush(&gccArgs, "-O2");
    if (useSanitize) {
        argListPush(&gccArgs, "-fsanitize=address,undefined");
        argListPush(&gccArgs, "-g");
    }
    argListPush(&gccArgs, cArtifact);
    argListPush(&gccArgs, "-o");
    argListPush(&gccArgs, binArtifact);
    for (int i = 0; i < graph.libCount; i++) {
        char libFlag[128];
        snprintf(libFlag, sizeof(libFlag), "-l%s", graph.libs[i]);
        argListPush(&gccArgs, libFlag);
    }

    if (!quiet) printCommandArgs(gccArgs.items);
    rc = runSubprocess(gccArgs.items, quiet || (effectiveLogLevel() < LogInfo));
    argListFree(&gccArgs);
    if (rc != 0) return 1;

    if (!quiet) logOut(LogInfo, "built '%s'", binArtifact);
    return 0;
}

static int compareStrings(const void *a, const void *b) {
    return strcmp(*(const char**)a, *(const char**)b);
}

static bool isNegativeTest(const char *filePath) {
    const char *slash = strrchr(filePath, '/');
    const char *bslash = strrchr(filePath, '\\');
    const char *base = (bslash && (!slash || bslash > slash)) ? bslash + 1 : (slash ? slash + 1 : filePath);
    if (strncmp(base, "fail_", 5) == 0) return true;

    FILE *f = spmFopen(filePath, "r");
    if (!f) return false;
    char firstLine[256] = "";
    if (fgets(firstLine, sizeof(firstLine), f)) {
        fclose(f);
        return strstr(firstLine, "@expect-error") != NULL;
    }
    fclose(f);
    return false;
}

int cmdTest(SpmConfig *cfg, int argc, char **argv) {
    const char *testTarget = "tests";
    int extraStart = 2;
    bool useSanitize = false;

    if (argc >= 3 && argv[2][0] != '-') {
        testTarget = argv[2];
        extraStart = 3;
    }
    for (int i = 2; i < argc; i++) {
        if (strcmp(argv[i], "--sanitize") == 0) useSanitize = true;
    }

    char **testFiles = NULL;
    int testCount = 0;

    if (spmIsRegularFile(testTarget)) {
        testFiles = malloc(sizeof(char*));
        if (testFiles) testFiles[testCount++] = strdup(testTarget);
    } else if (spmIsDir(testTarget)) {
        spmCollectSppFiles(testTarget, &testFiles, &testCount);
        if (testCount > 1) qsort(testFiles, (size_t)testCount, sizeof(char*), compareStrings);
    } else {
        logOut(LogFatal, "test target '%s' does not exist", testTarget);
        return 1;
    }

    if (testCount == 0) {
        logOut(LogWarn, "no .spp test files found in '%s'", testTarget);
        return 0;
    }

    int passed = 0;
    int failed = 0;
    int extraArgc = argc > extraStart ? argc - extraStart : 0;
    char **extraArgv = argc > extraStart ? argv + extraStart : NULL;

    for (int i = 0; i < testCount; i++) {
        long long t0 = nowMillis();

        if (isNegativeTest(testFiles[i])) {
            char *checkArgs[] = { "sppc", testFiles[i], "--check", NULL };
            int rc = runSubprocess(checkArgs, true);
            long long elapsed = nowMillis() - t0;
            if (rc != 0) {
                logOut(LogInfo, "%s - PASS (expected error, %lldms)", testFiles[i], elapsed);
                passed++;
            } else {
                logOut(LogError, "%s - FAIL (expected compile error, but succeeded, %lldms)", testFiles[i], elapsed);
                failed++;
            }
        } else {
            char outName[64];
            snprintf(outName, sizeof(outName), "testRunner_%d", i);
            if (buildTarget(cfg, testFiles[i], outName, extraArgc, extraArgv, true, useSanitize) != 0) {
                logOut(LogError, "%s - BUILD FAIL", testFiles[i]);
                failed++;
            } else {
                char runBin[128];
                snprintf(runBin, sizeof(runBin), "%ssrc%sSPPOutput%s%s%s", SPM_RUN_PREFIX, SPM_PATH_SEP, SPM_PATH_SEP, outName, SPM_EXE_EXT);
                char *runArgs[] = { runBin, NULL };
                int rc = runSubprocess(runArgs, true);
                long long elapsed = nowMillis() - t0;
                if (rc == 0) {
                    logOut(LogInfo, "%s - PASS (%lldms)", testFiles[i], elapsed);
                    passed++;
                } else {
                    logOut(LogError, "%s - FAIL (exit %d, %lldms)", testFiles[i], rc, elapsed);
                    failed++;
                }
            }
        }
        free(testFiles[i]);
    }
    free(testFiles);

    logOut(LogInfo, "test summary: %d passed, %d failed", passed, failed);
    return failed == 0 ? 0 : 1;
}

int cmdBuild(SpmConfig *cfg, int argc, char **argv) {
    const char *entryPath = "src/main.spp";
    for (int i = 0; i < cfg->scriptCount; i++) {
        if (strcmp(cfg->scripts[i].key, "entry") == 0) {
            entryPath = cfg->scripts[i].value;
            break;
        }
    }
    return buildTarget(cfg, entryPath, cfg->name, argc - 2, argv + 2, false, false);
}

int cmdRun(SpmConfig *cfg, int argc, char **argv) {
    const char *scriptKey = (argc >= 3 && argv[2][0] != '-') ? argv[2] : "entry";
    if (!isIdentifierChars(scriptKey)) {
        logOut(LogFatal, "invalid script name '%s'", scriptKey);
        return 1;
    }
    const char *scriptPath = NULL;
    for (int i = 0; i < cfg->scriptCount; i++) {
        if (strcmp(cfg->scripts[i].key, scriptKey) == 0) {
            scriptPath = cfg->scripts[i].value;
            break;
        }
    }
    if (!scriptPath) {
        logOut(LogFatal, "script '%s' not defined in [scripts]", scriptKey);
        return 1;
    }
    int extraStart = (argc >= 3 && argv[2][0] != '-') ? 3 : 2;
    if (buildTarget(cfg, scriptPath, scriptKey, argc - extraStart, argv + extraStart, false, false) != 0) {
        return 1;
    }
    char runBin[128];
    snprintf(runBin, sizeof(runBin), "%ssrc%sSPPOutput%s%s%s", SPM_RUN_PREFIX, SPM_PATH_SEP, SPM_PATH_SEP, scriptKey, SPM_EXE_EXT);
    char *runArgs[] = { runBin, NULL };
    return runSubprocess(runArgs, false);
}