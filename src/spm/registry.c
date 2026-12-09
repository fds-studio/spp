#include "spm.h"

static bool isSafeTarEntryPath(const char *entry) {
    if (!entry || entry[0] == '\0') return true;
    if (entry[0] == '/' || entry[0] == '\\') return false;
    if (isalpha((unsigned char)entry[0]) && entry[1] == ':') return false;
    size_t len = strlen(entry);
    for (size_t i = 0; i < len; i++) {
        if (entry[i] == '\\') return false;
        if (entry[i] == '.' && entry[i + 1] == '.') {
            bool startOk = (i == 0 || entry[i - 1] == '/');
            bool endOk = (entry[i + 2] == '\0' || entry[i + 2] == '/');
            if (startOk && endOk) return false;
        }
    }
    return true;
}

static bool inspectArchiveLayout(const char *archivePath, bool *shouldStripTopDir) {
    *shouldStripTopDir = false;
    char listing[65536];
    char *listArgs[] = { "tar", "-tf", (char*)archivePath, NULL };
    if (runSubprocessCapture(listArgs, listing, sizeof(listing)) != 0) {
        logOut(LogError, "unable to inspect archive '%s'", archivePath);
        return false;
    }

    char topPrefix[128] = "";
    bool uniformTop = true;
    bool hasRootManifest = false;
    bool hasSubManifest = false;
    int entryCount = 0;

    char *line = strtok(listing, "\r\n");
    while (line) {
        if (line[0] != '\0') {
            if (!isSafeTarEntryPath(line)) {
                logOut(LogFatal, "unsafe path in archive: '%s'", line);
                return false;
            }
            entryCount++;
            if (entryCount > 4096) {
                logOut(LogFatal, "archive exceeds entry count limit");
                return false;
            }
            const char *clean = (strncmp(line, "./", 2) == 0) ? line + 2 : line;
            if (strcmp(clean, "se.config.toml") == 0) hasRootManifest = true;
            const char *slash = strchr(clean, '/');
            if (slash) {
                size_t plen = (size_t)(slash - clean);
                char curTop[128];
                if (plen >= sizeof(curTop)) plen = sizeof(curTop) - 1;
                memcpy(curTop, clean, plen);
                curTop[plen] = '\0';
                if (topPrefix[0] == '\0') copyStr(topPrefix, sizeof(topPrefix), curTop);
                else if (strcmp(topPrefix, curTop) != 0) uniformTop = false;
                if (strcmp(slash + 1, "se.config.toml") == 0) hasSubManifest = true;
            } else if (clean[0] != '\0') {
                uniformTop = false;
            }
        }
        line = strtok(NULL, "\r\n");
    }

    if (!hasRootManifest && uniformTop && hasSubManifest) {
        *shouldStripTopDir = true;
    }
    return entryCount > 0;
}

static bool downloadWithHeaders(const char *url, const char *outArchive, const char *outHeaders) {
    char *curlArgs[] = {
        "curl",
        "-f",
        "-L",
        "-sS",
        "--proto",
        "=http,https",
        "--max-filesize",
        "67108864",
        "-D",
        (char*)outHeaders,
        "-o",
        (char*)outArchive,
        (char*)url,
        NULL
    };
    logOut(LogDebug, "fetching %s", url);
    return runSubprocess(curlArgs, !shouldShowSubprocessOutput()) == 0;
}

static void parseResponseHeader(const char *headerFile, const char *targetHeader, char *outVal, size_t maxLen) {
    outVal[0] = '\0';
    FILE *f = fopen(headerFile, "r");
    if (!f) return;
    char line[512];
    size_t hlen = strlen(targetHeader);
    while (fgets(line, sizeof(line), f)) {
        trimNewline(line);
        if (startsWithIgnoreCase(line, targetHeader, hlen) && line[hlen] == ':') {
            const char *val = line + hlen + 1;
            while (*val == ' ' || *val == '\t') val++;
            copyStr(outVal, maxLen, val);
        }
    }
    fclose(f);
}

static void extractNameFromUrl(const char *url, char *outName, size_t maxLen) {
    const char *slash = strrchr(url, '/');
    const char *base = slash ? slash + 1 : url;
    copyStr(outName, maxLen, base);
    char *q = strchr(outName, '?');
    if (q) *q = '\0';
    const char *exts[] = { ".tar.gz", ".tar.xz", ".tgz", ".tar" };
    for (int i = 0; i < 4; i++) {
        char *p = strstr(outName, exts[i]);
        if (p) {
            *p = '\0';
            break;
        }
    }
    char *dash = strrchr(outName, '-');
    if (dash && isdigit((unsigned char)dash[1])) *dash = '\0';
}

static bool installArchivePackage(
    const char *pkgNameHint,
    const char *url,
    const char *installRoot,
    const char *expectedVersion,
    const char *expectedChecksum,
    bool forceReinstall,
    char *outPkgName,
    size_t outPkgNameCap,
    char *outVersion,
    size_t outVersionCap,
    char outChecksum[80]
) {
    if (!isSafeHttpUrl(url)) {
        logOut(LogFatal, "invalid url '%s'", url);
        return false;
    }
    if (!ensureDirRecursive(installRoot)) {
        logOut(LogFatal, "cannot create module directory '%s'", installRoot);
        return false;
    }

    if (!forceReinstall && pkgNameHint && pkgNameHint[0]) {
        char existingSe[SPM_PATH_BUF];
        if (joinPath3(existingSe, sizeof(existingSe), installRoot, pkgNameHint, "se.config.toml")) {
            SeManifest existing;
            if (readSeManifest(existingSe, &existing)) {
                bool versionOk = !expectedVersion || !expectedVersion[0] ||
                                 strcmp(existing.version, expectedVersion) == 0;
                if (versionOk) {
                    copyStr(outPkgName, outPkgNameCap, pkgNameHint);
                    copyStr(outVersion, outVersionCap, existing.version);
                    outChecksum[0] = '\0';
                    logOut(LogDebug, "using cached '%s' (%s)", pkgNameHint, existing.version);
                    return true;
                }
            }
        }
    }

    long long stamp = (long long)time(NULL);
    char archiveName[64];
    char headerName[64];
    char stageName[64];
    snprintf(archiveName, sizeof(archiveName), ".spm_%lld.tar", stamp);
    snprintf(headerName, sizeof(headerName), ".spm_%lld.hdr", stamp);
    snprintf(stageName, sizeof(stageName), ".spm_stage_%lld", stamp);

    char tmpArchive[SPM_PATH_BUF];
    char tmpHeaders[SPM_PATH_BUF];
    char tmpStage[SPM_PATH_BUF];
    if (!joinPath(tmpArchive, sizeof(tmpArchive), installRoot, archiveName) ||
        !joinPath(tmpHeaders, sizeof(tmpHeaders), installRoot, headerName) ||
        !joinPath(tmpStage, sizeof(tmpStage), installRoot, stageName)) {
        logOut(LogFatal, "module path exceeds limit");
        return false;
    }

    if (!downloadWithHeaders(url, tmpArchive, tmpHeaders)) {
        remove(tmpArchive);
        remove(tmpHeaders);
        logOut(LogFatal, "failed downloading '%s'", url);
        return false;
    }

    if (!computeFileSha256(tmpArchive, outChecksum)) {
        remove(tmpArchive);
        remove(tmpHeaders);
        logOut(LogFatal, "checksum computation failed");
        return false;
    }

    char serverChecksum[80];
    parseResponseHeader(tmpHeaders, "X-Checksum-Sha256", serverChecksum, sizeof(serverChecksum));
    if (serverChecksum[0]) {
        char normalizedServer[96];
        if (strncmp(serverChecksum, "sha256:", 7) == 0) {
            copyStr(normalizedServer, sizeof(normalizedServer), serverChecksum);
        } else {
            snprintf(normalizedServer, sizeof(normalizedServer), "sha256:%s", serverChecksum);
        }
        if (strcmp(outChecksum, normalizedServer) != 0) {
            remove(tmpArchive);
            remove(tmpHeaders);
            logOut(LogFatal, "archive checksum mismatch against registry header");
            return false;
        }
    }

    if (expectedChecksum && expectedChecksum[0] && strcmp(outChecksum, expectedChecksum) != 0) {
        remove(tmpArchive);
        remove(tmpHeaders);
        logOut(LogFatal, "lockfile checksum mismatch for '%s'", url);
        return false;
    }

    bool stripTop = false;
    if (!inspectArchiveLayout(tmpArchive, &stripTop)) {
        remove(tmpArchive);
        remove(tmpHeaders);
        logOut(LogFatal, "archive validation failed for '%s'", url);
        return false;
    }

    removeDirRecursive(tmpStage);
    if (!ensureDirRecursive(tmpStage)) {
        remove(tmpArchive);
        remove(tmpHeaders);
        return false;
    }

    int tarRc;
    if (stripTop) {
        char *tarArgs[] = { "tar", "-xf", tmpArchive, "-C", tmpStage, "--strip-components=1", NULL };
        tarRc = runSubprocess(tarArgs, !shouldShowSubprocessOutput());
    } else {
        char *tarArgs[] = { "tar", "-xf", tmpArchive, "-C", tmpStage, NULL };
        tarRc = runSubprocess(tarArgs, !shouldShowSubprocessOutput());
    }
    remove(tmpArchive);
    remove(tmpHeaders);

    if (tarRc != 0) {
        removeDirRecursive(tmpStage);
        logOut(LogFatal, "failed extracting archive from '%s'", url);
        return false;
    }

    char stagedSe[SPM_PATH_BUF];
    if (!joinPath(stagedSe, sizeof(stagedSe), tmpStage, "se.config.toml")) {
        removeDirRecursive(tmpStage);
        return false;
    }
    SeManifest man;
    if (!readSeManifest(stagedSe, &man)) {
        removeDirRecursive(tmpStage);
        logOut(LogFatal, "archive lacks se.config.toml");
        return false;
    }

    const char *finalName = (pkgNameHint && pkgNameHint[0]) ? pkgNameHint : man.name;
    if (!isIdentifierChars(finalName)) {
        removeDirRecursive(tmpStage);
        logOut(LogFatal, "invalid package name '%s'", finalName);
        return false;
    }

    if (expectedVersion && expectedVersion[0] && strcmp(man.version, expectedVersion) != 0) {
        removeDirRecursive(tmpStage);
        logOut(LogFatal, "requested version %s of '%s', got %s", expectedVersion, finalName, man.version);
        return false;
    }

    char finalDir[SPM_PATH_BUF];
    if (!joinPath(finalDir, sizeof(finalDir), installRoot, finalName)) {
        removeDirRecursive(tmpStage);
        return false;
    }
    removeDirRecursive(finalDir);
    if (rename(tmpStage, finalDir) != 0) {
        bool copied = copyDirRecursive(tmpStage, finalDir);
        removeDirRecursive(tmpStage);
        if (!copied) {
            logOut(LogFatal, "failed placing package at '%s'", finalDir);
            return false;
        }
    }

    copyStr(outPkgName, outPkgNameCap, finalName);
    copyStr(outVersion, outVersionCap, man.version);
    return true;
}

static bool installLocalDiskPackage(
    const char *pkgNameHint,
    const char *sourceDir,
    const char *installRoot,
    const char *expectedVersion,
    bool forceReinstall,
    char *outPkgName,
    size_t outPkgNameCap,
    char *outVersion,
    size_t outVersionCap,
    char outChecksum[80]
) {
    char srcSe[SPM_PATH_BUF];
    if (!joinPath(srcSe, sizeof(srcSe), sourceDir, "se.config.toml")) {
        logOut(LogFatal, "source path exceeds limit");
        return false;
    }
    SeManifest man;
    if (!readSeManifest(srcSe, &man)) {
        logOut(LogFatal, "no se.config.toml found at '%s'", sourceDir);
        return false;
    }

    const char *finalName = (pkgNameHint && pkgNameHint[0]) ? pkgNameHint : man.name;
    if (!isIdentifierChars(finalName)) {
        logOut(LogFatal, "invalid package name '%s'", finalName);
        return false;
    }
    if (expectedVersion && expectedVersion[0] && strcmp(man.version, expectedVersion) != 0) {
        logOut(LogFatal, "requested version %s of '%s', local path has %s",
               expectedVersion, finalName, man.version);
        return false;
    }

    if (!ensureDirRecursive(installRoot)) return false;
    char finalDir[SPM_PATH_BUF];
    if (!joinPath(finalDir, sizeof(finalDir), installRoot, finalName)) return false;

    if (!forceReinstall) {
        char existingSe[SPM_PATH_BUF];
        if (joinPath(existingSe, sizeof(existingSe), finalDir, "se.config.toml")) {
            SeManifest existing;
            if (readSeManifest(existingSe, &existing) && strcmp(existing.version, man.version) == 0) {
                copyStr(outPkgName, outPkgNameCap, finalName);
                copyStr(outVersion, outVersionCap, existing.version);
                computeDirSha256(finalDir, outChecksum);
                return true;
            }
        }
    }

    removeDirRecursive(finalDir);
    if (!copyDirRecursive(sourceDir, finalDir)) {
        logOut(LogFatal, "failed copying local package from '%s'", sourceDir);
        return false;
    }
    copyStr(outPkgName, outPkgNameCap, finalName);
    copyStr(outVersion, outVersionCap, man.version);
    computeDirSha256(finalDir, outChecksum);
    return true;
}

static bool buildSpiUrl(const char *registryBase, const char *pkgName, const char *version, char *outUrl, size_t maxLen) {
    size_t blen = strlen(registryBase);
    const char *slash = (blen > 0 && registryBase[blen - 1] == '/') ? "" : "/";
    int written;
    if (version && version[0] && strcmp(version, "*") != 0 && isdigit((unsigned char)version[0])) {
        written = snprintf(outUrl, maxLen, "%s%s%s?version=%s", registryBase, slash, pkgName, version);
    } else {
        written = snprintf(outUrl, maxLen, "%s%s%s", registryBase, slash, pkgName);
    }
    return written >= 0 && (size_t)written < maxLen;
}

int cmdInstall(SpmConfig *cfg, int argc, char **argv) {
    const char *exactVersion = NULL;
    const char *localPath = NULL;
    const char *targetArg = NULL;
    bool isGlobal = false;
    bool forceReinstall = false;
    bool isDev = false;
    bool enforceLock = false;

    for (int i = 2; i < argc; i++) {
        if (strcmp(argv[i], "-g") == 0 || strcmp(argv[i], "--global") == 0) {
            isGlobal = true;
        } else if (strcmp(argv[i], "-f") == 0 || strcmp(argv[i], "--force") == 0) {
            forceReinstall = true;
        } else if (strcmp(argv[i], "-D") == 0 || strcmp(argv[i], "--dev") == 0) {
            isDev = true;
        } else if (strcmp(argv[i], "--lock") == 0) {
            enforceLock = true;
        } else if (strcmp(argv[i], "-V") == 0 || strcmp(argv[i], "--version") == 0) {
            if (i + 1 >= argc) {
                logOut(LogFatal, "missing value for %s", argv[i]);
                return 1;
            }
            exactVersion = argv[++i];
            if (!isSafeVersionStr(exactVersion)) {
                logOut(LogFatal, "invalid version '%s'", exactVersion);
                return 1;
            }
        } else if (strcmp(argv[i], "-p") == 0 || strcmp(argv[i], "--path") == 0) {
            if (i + 1 >= argc) {
                logOut(LogFatal, "missing directory for %s", argv[i]);
                return 1;
            }
            localPath = argv[++i];
        } else if (strcmp(argv[i], "--verbose") == 0 || strcmp(argv[i], "--quiet") == 0) {
            continue;
        } else if (argv[i][0] == '-' && (argv[i][1] == 'v' || argv[i][1] == 'q')) {
            continue;
        } else if (argv[i][0] == '-') {
            logOut(LogFatal, "unknown install flag '%s'", argv[i]);
            return 1;
        } else {
            targetArg = argv[i];
        }
    }

    char installRoot[SPM_PATH_BUF];
    if (isGlobal) {
        getGlobalModulesDir(installRoot, sizeof(installRoot));
    } else {
        copyStr(installRoot, sizeof(installRoot), "dependencies");
    }

    LockFile lock;
    bool hasLock = loadLockFile(&lock);
    if (!hasLock) lock.version = 1;

    if (enforceLock && !hasLock) {
        logOut(LogFatal, "--lock specified but spm.lock does not exist");
        return 1;
    }
    if (enforceLock && !verifyLockSync(cfg, &lock)) {
        logOut(LogFatal, "spm.lock is out of sync with spm.config.toml");
        return 1;
    }

    if (targetArg || localPath) {
        char pkgName[128] = "";
        char resolvedVer[64] = "";
        char checksum[80] = "";
        LockPackage lockEntry;
        memset(&lockEntry, 0, sizeof(lockEntry));

        if (localPath) {
            if (!installLocalDiskPackage(targetArg, localPath, installRoot, exactVersion,
                                         forceReinstall, pkgName, sizeof(pkgName),
                                         resolvedVer, sizeof(resolvedVer), checksum)) {
                return 1;
            }
            copyStr(lockEntry.type, sizeof(lockEntry.type), "local");
            copyStr(lockEntry.source, sizeof(lockEntry.source), localPath);
            if (!isGlobal) {
                upsertConfigSectionKey(isDev ? "dev-dependencies" : "dependencies", pkgName, resolvedVer);
            }
        } else if (isUrlSpec(targetArg)) {
            const char *rawUrl = stripUrlPrefix(targetArg);
            char hintName[128];
            extractNameFromUrl(rawUrl, hintName, sizeof(hintName));
            if (!installArchivePackage(hintName[0] ? hintName : NULL, rawUrl, installRoot,
                                       exactVersion, NULL, forceReinstall,
                                       pkgName, sizeof(pkgName), resolvedVer, sizeof(resolvedVer), checksum)) {
                return 1;
            }
            copyStr(lockEntry.type, sizeof(lockEntry.type), "url");
            copyStr(lockEntry.source, sizeof(lockEntry.source), rawUrl);
            if (!isGlobal) {
                char specBuf[600];
                snprintf(specBuf, sizeof(specBuf), "url:%s", rawUrl);
                upsertConfigSectionKey(isDev ? "dev-dependencies" : "dependencies", pkgName, specBuf);
            }
        } else {
            if (!isIdentifierChars(targetArg)) {
                logOut(LogFatal, "invalid package name '%s'", targetArg);
                return 1;
            }
            char stdSePath[SPM_PATH_BUF];
            char stdVer[64];
            if (!isGlobal && resolveStdPackagePath(targetArg, stdSePath, sizeof(stdSePath), stdVer, sizeof(stdVer))) {
                if (exactVersion && strcmp(stdVer, exactVersion) != 0) {
                    logOut(LogFatal, "std package '%s' is version %s, requested %s",
                           targetArg, stdVer, exactVersion);
                    return 1;
                }
                copyStr(pkgName, sizeof(pkgName), targetArg);
                copyStr(resolvedVer, sizeof(resolvedVer), stdVer);
                copyStr(lockEntry.type, sizeof(lockEntry.type), "std");
                copyStr(lockEntry.source, sizeof(lockEntry.source), stdSePath);
                upsertConfigSectionKey(isDev ? "dev-dependencies" : "dependencies", pkgName, resolvedVer);
            } else {
                char spiUrl[1024];
                if (!buildSpiUrl(cfg->registryUrl, targetArg, exactVersion, spiUrl, sizeof(spiUrl))) {
                    logOut(LogFatal, "registry url exceeds limit");
                    return 1;
                }
                if (!installArchivePackage(targetArg, spiUrl, installRoot, exactVersion, NULL,
                                           forceReinstall, pkgName, sizeof(pkgName),
                                           resolvedVer, sizeof(resolvedVer), checksum)) {
                    return 1;
                }
                copyStr(lockEntry.type, sizeof(lockEntry.type), "spi");
                buildSpiUrl(cfg->registryUrl, pkgName, resolvedVer, lockEntry.source, sizeof(lockEntry.source));
                if (!isGlobal) {
                    upsertConfigSectionKey(isDev ? "dev-dependencies" : "dependencies", pkgName, resolvedVer);
                }
            }
        }

        if (!isGlobal) {
            copyStr(lockEntry.name, sizeof(lockEntry.name), pkgName);
            copyStr(lockEntry.version, sizeof(lockEntry.version), resolvedVer);
            copyStr(lockEntry.checksum, sizeof(lockEntry.checksum), checksum);
            upsertLockPackage(&lock, &lockEntry);
            writeLockFile(&lock);
            logOut(LogInfo, "installed '%s' (%s) to dependencies/%s", pkgName, resolvedVer, pkgName);
        } else {
            logOut(LogInfo, "installed '%s' (%s) globally to %s/%s", pkgName, resolvedVer, installRoot, pkgName);
        }
        return 0;
    }

    LockFile nextLock;
    memset(&nextLock, 0, sizeof(nextLock));
    nextLock.version = 1;

    const ConfigPair *groups[2] = { cfg->deps, cfg->devDeps };
    int counts[2] = { cfg->depCount, cfg->devDepCount };

    for (int g = 0; g < 2; g++) {
        for (int i = 0; i < counts[g]; i++) {
            const char *depName = groups[g][i].key;
            const char *spec = groups[g][i].value;
            if (!isIdentifierChars(depName)) {
                logOut(LogFatal, "invalid dependency name '%s'", depName);
                return 1;
            }
            const LockPackage *locked = hasLock ? findLockPackage(&lock, depName) : NULL;
            const char *expectedVer = (enforceLock && locked) ? locked->version : NULL;
            const char *expectedSum = (enforceLock && locked) ? locked->checksum : NULL;

            LockPackage entry;
            memset(&entry, 0, sizeof(entry));
            copyStr(entry.name, sizeof(entry.name), depName);

            if (isUrlSpec(spec)) {
                const char *rawUrl = stripUrlPrefix(spec);
                char outName[128];
                char outVer[64];
                char outSum[80];
                if (!installArchivePackage(depName, rawUrl, installRoot, expectedVer, expectedSum,
                                           forceReinstall, outName, sizeof(outName),
                                           outVer, sizeof(outVer), outSum)) {
                    return 1;
                }
                copyStr(entry.type, sizeof(entry.type), "url");
                copyStr(entry.version, sizeof(entry.version), outVer);
                copyStr(entry.source, sizeof(entry.source), rawUrl);
                copyStr(entry.checksum, sizeof(entry.checksum), outSum[0] ? outSum : (locked ? locked->checksum : ""));
            } else {
                char stdSePath[SPM_PATH_BUF];
                char stdVer[64];
                if (resolveStdPackagePath(depName, stdSePath, sizeof(stdSePath), stdVer, sizeof(stdVer))) {
                    if (!matchesConstraint(stdVer, spec)) {
                        logOut(LogFatal, "version mismatch for '%s': installed %s, required %s",
                               depName, stdVer, spec);
                        return 1;
                    }
                    copyStr(entry.type, sizeof(entry.type), "std");
                    copyStr(entry.version, sizeof(entry.version), stdVer);
                    copyStr(entry.source, sizeof(entry.source), stdSePath);
                    logOut(LogInfo, "resolved std '%s' (%s)", depName, stdVer);
                } else {
                    const char *reqVer = expectedVer ? expectedVer : spec;
                    char spiUrl[1024];
                    if (!buildSpiUrl(cfg->registryUrl, depName, reqVer, spiUrl, sizeof(spiUrl))) {
                        logOut(LogFatal, "registry url exceeds limit");
                        return 1;
                    }
                    char outName[128];
                    char outVer[64];
                    char outSum[80];
                    if (!installArchivePackage(depName, spiUrl, installRoot, expectedVer, expectedSum,
                                               forceReinstall, outName, sizeof(outName),
                                               outVer, sizeof(outVer), outSum)) {
                        return 1;
                    }
                    if (!matchesConstraint(outVer, spec)) {
                        logOut(LogFatal, "version mismatch for '%s': got %s, required %s",
                               depName, outVer, spec);
                        return 1;
                    }
                    copyStr(entry.type, sizeof(entry.type), "spi");
                    copyStr(entry.version, sizeof(entry.version), outVer);
                    buildSpiUrl(cfg->registryUrl, depName, outVer, entry.source, sizeof(entry.source));
                    copyStr(entry.checksum, sizeof(entry.checksum), outSum[0] ? outSum : (locked ? locked->checksum : ""));
                    logOut(LogInfo, "installed '%s' (%s)", depName, outVer);
                }
            }
            upsertLockPackage(&nextLock, &entry);
        }
    }

    if (!enforceLock) {
        if (!writeLockFile(&nextLock)) {
            logOut(LogFatal, "failed writing spm.lock");
            return 1;
        }
        logOut(LogInfo, "wrote spm.lock");
    }
    return 0;
}

int cmdUpdate(SpmConfig *cfg) {
    char arg0[] = "spm";
    char arg1[] = "install";
    char arg2[] = "--force";
    char *fakeArgv[] = { arg0, arg1, arg2, NULL };
    return cmdInstall(cfg, 3, fakeArgv);
}

static void getCredentialsPath(char *outPath, size_t maxLen) {
#ifdef _WIN32
    const char *localApp = getenv("LOCALAPPDATA");
    if (!joinPath3(outPath, maxLen, localApp ? localApp : ".", "spp", "credentials")) {
        copyStr(outPath, maxLen, "credentials");
    }
#else
    const char *home = getenv("HOME");
    if (!joinPath3(outPath, maxLen, home ? home : ".", ".spp", "credentials")) {
        copyStr(outPath, maxLen, "credentials");
    }
#endif
}

static bool loadSavedToken(char *outToken, size_t maxLen) {
    outToken[0] = '\0';
    char credPath[SPM_PATH_BUF];
    getCredentialsPath(credPath, sizeof(credPath));
    FILE *f = fopen(credPath, "r");
    if (!f) return false;
    char line[1024];
    long long expiresAt = 0;
    while (fgets(line, sizeof(line), f)) {
        trimNewline(line);
        if (strncmp(line, "token=", 6) == 0) {
            copyStr(outToken, maxLen, line + 6);
        } else if (strncmp(line, "expiresAt=", 10) == 0) {
            expiresAt = atoll(line + 10);
        }
    }
    fclose(f);
    if (outToken[0] == '\0') return false;
    if (expiresAt > 0 && (long long)time(NULL) >= expiresAt) {
        outToken[0] = '\0';
        return false;
    }
    return true;
}

static bool saveToken(const char *token, long long expiresAt) {
    char credPath[SPM_PATH_BUF];
    getCredentialsPath(credPath, sizeof(credPath));
    char dirCopy[SPM_PATH_BUF];
    copyStr(dirCopy, sizeof(dirCopy), credPath);
    char *sep = strrchr(dirCopy, '/');
    char *bsep = strrchr(dirCopy, '\\');
    if (bsep && (!sep || bsep > sep)) sep = bsep;
    if (sep) {
        *sep = '\0';
        ensureDirRecursive(dirCopy);
    }
    FILE *f = fopen(credPath, "w");
    if (!f) return false;
    fprintf(f, "token=%s\nexpiresAt=%lld\n", token, expiresAt);
    fclose(f);
#ifndef _WIN32
    if (chmod(credPath, 0600) != 0) {
        logOut(LogWarn, "could not restrict permissions on '%s'", credPath);
    }
#endif
    return true;
}

static void readSecretPrompt(const char *prompt, char *outBuf, size_t maxLen) {
    printf("%s", prompt);
    fflush(stdout);
#ifdef _WIN32
    HANDLE hIn = GetStdHandle(STD_INPUT_HANDLE);
    DWORD mode = 0;
    bool hasConsole = GetConsoleMode(hIn, &mode) != 0;
    if (hasConsole) SetConsoleMode(hIn, mode & ~ENABLE_ECHO_INPUT);
    if (!fgets(outBuf, (int)maxLen, stdin)) outBuf[0] = '\0';
    if (hasConsole) {
        SetConsoleMode(hIn, mode);
        printf("\n");
    }
#else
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
#endif
    trimNewline(outBuf);
}

static bool extractJsonStringField(const char *json, const char *field, char *outVal, size_t maxLen) {
    char pattern[128];
    snprintf(pattern, sizeof(pattern), "\"%s\"", field);
    const char *p = strstr(json, pattern);
    if (!p) return false;
    p += strlen(pattern);
    while (*p == ' ' || *p == '\t' || *p == ':') p++;
    if (*p != '"') return false;
    p++;
    size_t idx = 0;
    while (*p && *p != '"' && idx + 1 < maxLen) {
        outVal[idx++] = *p++;
    }
    outVal[idx] = '\0';
    return idx > 0;
}

static long long extractJsonLongField(const char *json, const char *field) {
    char pattern[128];
    snprintf(pattern, sizeof(pattern), "\"%s\"", field);
    const char *p = strstr(json, pattern);
    if (!p) return 0;
    p += strlen(pattern);
    while (*p == ' ' || *p == '\t' || *p == ':') p++;
    return atoll(p);
}

static void getPushSiteBase(const SpmConfig *cfg, char *outBase, size_t maxLen) {
    const char *envUrl = getenv("SPI_PUSH_URL");
    if (envUrl && isSafeHttpUrl(envUrl)) {
        copyStr(outBase, maxLen, envUrl);
        return;
    }
    if (strcmp(cfg->registryUrl, "https://get.spp.fdsworks.dpdns.org") != 0 &&
        isSafeHttpUrl(cfg->registryUrl)) {
        copyStr(outBase, maxLen, cfg->registryUrl);
        return;
    }
    copyStr(outBase, maxLen, "https://spp.fdsworks.dpdns.org");
}

static bool performLogin(const char *siteBase, char *outToken, size_t tokenMax) {
    char password[256] = "";
    const char *envPass = getenv("SPI_ADMIN_PASSWORD");
    if (envPass && envPass[0]) {
        copyStr(password, sizeof(password), envPass);
    } else {
        readSecretPrompt("spi admin password: ", password, sizeof(password));
    }
    if (password[0] == '\0') {
        logOut(LogFatal, "empty password");
        return false;
    }

    char loginUrl[768];
    size_t blen = strlen(siteBase);
    snprintf(loginUrl, sizeof(loginUrl), "%s%slogin", siteBase, (blen > 0 && siteBase[blen - 1] == '/') ? "" : "/");

    char bodyFile[] = ".spm_login_req.tmp";
    char respFile[] = ".spm_login_res.tmp";

    FILE *bf = fopen(bodyFile, "w");
    if (!bf) return false;
    fputs("{\"password\":\"", bf);
    for (size_t i = 0; password[i]; i++) {
        if (password[i] == '"' || password[i] == '\\') fputc('\\', bf);
        fputc(password[i], bf);
    }
    fputs("\"}", bf);
    fclose(bf);
    memset(password, 0, sizeof(password));

    char dataArg[64];
    snprintf(dataArg, sizeof(dataArg), "@%s", bodyFile);

    char *curlArgs[] = {
        "curl",
        "-f",
        "-sS",
        "-X",
        "POST",
        "-H",
        "Content-Type: application/json",
        "--data-binary",
        dataArg,
        "-o",
        respFile,
        loginUrl,
        NULL
    };
    int rc = runSubprocess(curlArgs, !shouldShowSubprocessOutput());
    remove(bodyFile);
    if (rc != 0) {
        remove(respFile);
        logOut(LogFatal, "login failed");
        return false;
    }

    FILE *rf = fopen(respFile, "r");
    char respBuf[2048] = "";
    if (rf) {
        size_t nr = fread(respBuf, 1, sizeof(respBuf) - 1, rf);
        respBuf[nr] = '\0';
        fclose(rf);
    }
    remove(respFile);

    if (!extractJsonStringField(respBuf, "token", outToken, tokenMax)) {
        logOut(LogFatal, "invalid login response from registry");
        return false;
    }
    long long exp = extractJsonLongField(respBuf, "expiresAt");
    if (!saveToken(outToken, exp)) {
        logOut(LogWarn, "could not persist credentials to disk");
    }
    logOut(LogInfo, "logged in to %s", siteBase);
    return true;
}

int cmdLogin(SpmConfig *cfg) {
    char siteBase[512];
    getPushSiteBase(cfg, siteBase, sizeof(siteBase));
    char token[1024];
    return performLogin(siteBase, token, sizeof(token)) ? 0 : 1;
}

int cmdPack(void) {
    SeManifest man;
    if (!readSeManifest("se.config.toml", &man)) {
        logOut(LogFatal, "se.config.toml required in current directory to pack");
        return 1;
    }
    if (!isIdentifierChars(man.name) || !isSafeVersionStr(man.version) ||
        !isSafeRelativeFile(man.header) || man.sourceCount == 0) {
        logOut(LogFatal, "invalid package metadata in se.config.toml");
        return 1;
    }
    for (int i = 0; i < man.sourceCount; i++) {
        if (!isSafeRelativeFile(man.sources[i])) {
            logOut(LogFatal, "unsafe source path '%s' in se.config.toml", man.sources[i]);
            return 1;
        }
    }

    char archiveName[256];
    snprintf(archiveName, sizeof(archiveName), "%s-%s.tar.gz", man.name, man.version);
    ArgList tarArgs = { NULL, 0, 0 };
    argListPush(&tarArgs, "tar");
    argListPush(&tarArgs, "-czf");
    argListPush(&tarArgs, archiveName);
    argListPush(&tarArgs, "se.config.toml");
    argListPush(&tarArgs, man.header);
    for (int i = 0; i < man.sourceCount; i++) {
        argListPush(&tarArgs, man.sources[i]);
    }
    int rc = runSubprocess(tarArgs.items, !shouldShowSubprocessOutput());
    argListFree(&tarArgs);
    if (rc != 0) {
        logOut(LogFatal, "failed creating archive '%s'", archiveName);
        return 1;
    }
    logOut(LogInfo, "packed '%s'", archiveName);
    return 0;
}

int cmdPush(SpmConfig *cfg) {
    SeManifest man;
    if (!readSeManifest("se.config.toml", &man)) {
        logOut(LogFatal, "se.config.toml required in current directory to push");
        return 1;
    }
    if (cfg->devDepCount > 0) {
        logOut(LogDebug, "excluding [dev-dependencies] from push");
    }
    if (cmdPack() != 0) return 1;

    char archiveName[256];
    snprintf(archiveName, sizeof(archiveName), "%s-%s.tar.gz", man.name, man.version);

    char checksum[80];
    if (!computeFileSha256(archiveName, checksum)) {
        remove(archiveName);
        logOut(LogFatal, "failed hashing '%s'", archiveName);
        return 1;
    }

    char siteBase[512];
    getPushSiteBase(cfg, siteBase, sizeof(siteBase));
    char token[1024] = "";
    if (!loadSavedToken(token, sizeof(token))) {
        if (!performLogin(siteBase, token, sizeof(token))) {
            remove(archiveName);
            return 1;
        }
    }

    char pushUrl[1024];
    size_t blen = strlen(siteBase);
    snprintf(pushUrl, sizeof(pushUrl), "%s%spush?name=%s&version=%s",
             siteBase, (blen > 0 && siteBase[blen - 1] == '/') ? "" : "/",
             man.name, man.version);

    for (int attempt = 0; attempt < 2; attempt++) {
        char authHeader[1100];
        char sumHeader[128];
        char fileArg[300];
        char codeOut[64] = "";
        snprintf(authHeader, sizeof(authHeader), "Authorization: Bearer %s", token);
        snprintf(sumHeader, sizeof(sumHeader), "X-Checksum-Sha256: %s", checksum + 7);
        snprintf(fileArg, sizeof(fileArg), "@%s", archiveName);

        char *curlArgs[] = {
            "curl",
            "-sS",
            "-X",
            "POST",
            "-H",
            authHeader,
            "-H",
            sumHeader,
            "-H",
            "Content-Type: application/gzip",
            "--data-binary",
            fileArg,
            "-w",
            "%{http_code}",
            "-o",
            ".spm_push_res.tmp",
            pushUrl,
            NULL
        };

        int rc = runSubprocessCapture(curlArgs, codeOut, sizeof(codeOut));
        trimNewline(codeOut);
        int httpCode = atoi(codeOut);

        if (rc == 0 && (httpCode == 200 || httpCode == 201)) {
            remove(".spm_push_res.tmp");
            remove(archiveName);
            logOut(LogInfo, "pushed '%s' (%s) %s", man.name, man.version, checksum);
            return 0;
        }
        if (httpCode == 401 && attempt == 0) {
            remove(".spm_push_res.tmp");
            logOut(LogWarn, "saved session expired, re-authenticating");
            if (!performLogin(siteBase, token, sizeof(token))) {
                remove(archiveName);
                return 1;
            }
            continue;
        }
        remove(".spm_push_res.tmp");
        remove(archiveName);
        logOut(LogFatal, "push failed with http status %d", httpCode);
        return 1;
    }
    remove(archiveName);
    return 1;
}