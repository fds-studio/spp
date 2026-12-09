#include "spm.h"

typedef struct {
    int major;
    int minor;
    int patch;
} SemVer;

static SemVer parseSemVer(const char *verStr) {
    SemVer v = { 0, 0, 0 };
    sscanf(verStr, "%d.%d.%d", &v.major, &v.minor, &v.patch);
    return v;
}

static int compareSemVer(SemVer a, SemVer b) {
    if (a.major != b.major) return a.major > b.major ? 1 : -1;
    if (a.minor != b.minor) return a.minor > b.minor ? 1 : -1;
    if (a.patch != b.patch) return a.patch > b.patch ? 1 : -1;
    return 0;
}

bool matchesConstraint(const char *actualStr, const char *constraint) {
    if (!constraint || constraint[0] == '\0' || strcmp(constraint, "*") == 0) return true;
    SemVer actual = parseSemVer(actualStr);
    if (strncmp(constraint, ">=", 2) == 0) return compareSemVer(actual, parseSemVer(constraint + 2)) >= 0;
    if (strncmp(constraint, "<=", 2) == 0) return compareSemVer(actual, parseSemVer(constraint + 2)) <= 0;
    if (strncmp(constraint, "==", 2) == 0) return compareSemVer(actual, parseSemVer(constraint + 2)) == 0;
    if (constraint[0] == '>') return compareSemVer(actual, parseSemVer(constraint + 1)) > 0;
    if (constraint[0] == '<') return compareSemVer(actual, parseSemVer(constraint + 1)) < 0;
    return compareSemVer(actual, parseSemVer(constraint)) == 0;
}

void stripQuotes(const char *src, char *dest, size_t maxLen) {
    const char *q1 = strchr(src, '"');
    const char *q2 = q1 ? strchr(q1 + 1, '"') : NULL;
    if (q1 && q2) {
        size_t len = (size_t)(q2 - q1 - 1);
        if (len >= maxLen) len = maxLen - 1;
        memcpy(dest, q1 + 1, len);
        dest[len] = '\0';
    } else {
        dest[0] = '\0';
    }
}

bool loadSpmConfig(SpmConfig *cfg, bool required) {
    memset(cfg, 0, sizeof(SpmConfig));
    copyStr(cfg->name, sizeof(cfg->name), "app");
    copyStr(cfg->version, sizeof(cfg->version), "0.1.0");
    copyStr(cfg->registryUrl, sizeof(cfg->registryUrl), "https://get.spp.fdsworks.dpdns.org");
    copyStr(cfg->libs[0], sizeof(cfg->libs[0]), "m");
    cfg->libCount = 1;

    FILE *f = fopen("spm.config.toml", "r");
    if (!f) {
        if (required) {
            logOut(LogFatal, "spm.config.toml not found in current directory");
            return false;
        }
        return true;
    }
    cfg->libCount = 0;

    char section[64] = "";
    char line[512];
    while (fgets(line, sizeof(line), f)) {
        char *hash = strchr(line, '#');
        if (hash) *hash = '\0';
        trimNewline(line);

        char *trim = line;
        while (*trim == ' ' || *trim == '\t') trim++;
        if (*trim == '\0') continue;

        if (trim[0] == '[') {
            char *end = strchr(trim, ']');
            if (end) {
                size_t slen = (size_t)(end - trim - 1);
                if (slen >= sizeof(section)) slen = sizeof(section) - 1;
                memcpy(section, trim + 1, slen);
                section[slen] = '\0';
            }
            continue;
        }

        char *eq = strchr(trim, '=');
        if (!eq) continue;
        *eq = '\0';
        char *key = trim;
        char *val = eq + 1;

        char *kend = key + strlen(key) - 1;
        while (kend > key && (*kend == ' ' || *kend == '\t')) *kend-- = '\0';

        if (strcmp(section, "init") == 0) {
            if (strcmp(key, "name") == 0) stripQuotes(val, cfg->name, sizeof(cfg->name));
            else if (strcmp(key, "version") == 0) stripQuotes(val, cfg->version, sizeof(cfg->version));
            else if (strcmp(key, "libs") == 0) {
                char *cursor = val;
                while ((cursor = strchr(cursor, '"')) != NULL) {
                    char *endQ = strchr(cursor + 1, '"');
                    if (!endQ) break;
                    size_t len = (size_t)(endQ - cursor - 1);
                    if (cfg->libCount < SPM_MAX_ENTRIES && len < sizeof(cfg->libs[0])) {
                        memcpy(cfg->libs[cfg->libCount], cursor + 1, len);
                        cfg->libs[cfg->libCount][len] = '\0';
                        cfg->libCount++;
                    }
                    cursor = endQ + 1;
                }
            }
        } else if (strcmp(section, "registry") == 0) {
            if (strcmp(key, "url") == 0) stripQuotes(val, cfg->registryUrl, sizeof(cfg->registryUrl));
        } else if (strcmp(section, "scripts") == 0 && cfg->scriptCount < SPM_MAX_ENTRIES) {
            copyStr(cfg->scripts[cfg->scriptCount].key, sizeof(cfg->scripts[0].key), key);
            stripQuotes(val, cfg->scripts[cfg->scriptCount].value, sizeof(cfg->scripts[0].value));
            cfg->scriptCount++;
        } else if (strcmp(section, "dependencies") == 0 && cfg->depCount < SPM_MAX_ENTRIES) {
            copyStr(cfg->deps[cfg->depCount].key, sizeof(cfg->deps[0].key), key);
            stripQuotes(val, cfg->deps[cfg->depCount].value, sizeof(cfg->deps[0].value));
            cfg->depCount++;
        } else if (strcmp(section, "dev-dependencies") == 0 && cfg->devDepCount < SPM_MAX_ENTRIES) {
            copyStr(cfg->devDeps[cfg->devDepCount].key, sizeof(cfg->devDeps[0].key), key);
            stripQuotes(val, cfg->devDeps[cfg->devDepCount].value, sizeof(cfg->devDeps[0].value));
            cfg->devDepCount++;
        } else if (strcmp(section, "local") == 0 && cfg->localCount < SPM_MAX_ENTRIES) {
            copyStr(cfg->locals[cfg->localCount].key, sizeof(cfg->locals[0].key), key);
            stripQuotes(val, cfg->locals[cfg->localCount].value, sizeof(cfg->locals[0].value));
            cfg->localCount++;
        }
    }

    fclose(f);
    return true;
}

bool upsertConfigSectionKey(const char *sectionName, const char *key, const char *value) {
    FILE *in = fopen("spm.config.toml", "r");
    if (!in) return false;

    size_t cap = 4096;
    size_t count = 0;
    char **lines = malloc(cap * sizeof(char*));
    if (!lines) {
        fclose(in);
        return false;
    }

    char lineBuf[1024];
    while (fgets(lineBuf, sizeof(lineBuf), in)) {
        if (count >= cap) {
            cap *= 2;
            char **grown = realloc(lines, cap * sizeof(char*));
            if (!grown) {
                for (size_t i = 0; i < count; i++) free(lines[i]);
                free(lines);
                fclose(in);
                return false;
            }
            lines = grown;
        }
        lines[count++] = strdup(lineBuf);
    }
    fclose(in);

    size_t sectionLine = count;
    size_t nextSectionLine = count;
    size_t existingKeyLine = count;
    bool foundSection = false;
    bool inTarget = false;
    size_t targetNameLen = strlen(sectionName);

    for (size_t i = 0; i < count; i++) {
        char copy[1024];
        copyStr(copy, sizeof(copy), lines[i]);
        char *hash = strchr(copy, '#');
        if (hash) *hash = '\0';
        trimNewline(copy);
        char *trim = copy;
        while (*trim == ' ' || *trim == '\t') trim++;
        if (trim[0] == '[') {
            if (inTarget) {
                nextSectionLine = i;
                break;
            }
            if (strncmp(trim + 1, sectionName, targetNameLen) == 0 && trim[1 + targetNameLen] == ']') {
                inTarget = true;
                foundSection = true;
                sectionLine = i;
            }
            continue;
        }
        if (inTarget && *trim != '\0') {
            char *eq = strchr(trim, '=');
            if (eq) {
                *eq = '\0';
                char *k = trim;
                char *kend = k + strlen(k) - 1;
                while (kend > k && (*kend == ' ' || *kend == '\t')) *kend-- = '\0';
                if (strcmp(k, key) == 0) {
                    existingKeyLine = i;
                    break;
                }
            }
        }
    }

    FILE *out = fopen("spm.config.toml", "w");
    if (!out) {
        for (size_t i = 0; i < count; i++) free(lines[i]);
        free(lines);
        return false;
    }

    if (existingKeyLine < count) {
        for (size_t i = 0; i < count; i++) {
            if (i == existingKeyLine) fprintf(out, "%s = \"%s\"\n", key, value);
            else fputs(lines[i], out);
        }
    } else if (foundSection) {
        size_t insertAt = nextSectionLine;
        while (insertAt > sectionLine + 1 && lines[insertAt - 1][0] == '\n') insertAt--;
        for (size_t i = 0; i < count; i++) {
            if (i == insertAt) fprintf(out, "%s = \"%s\"\n", key, value);
            fputs(lines[i], out);
        }
        if (insertAt == count) fprintf(out, "%s = \"%s\"\n", key, value);
    } else {
        for (size_t i = 0; i < count; i++) fputs(lines[i], out);
        fprintf(out, "\n[%s]\n%s = \"%s\"\n", sectionName, key, value);
    }

    fclose(out);
    for (size_t i = 0; i < count; i++) free(lines[i]);
    free(lines);
    return true;
}

bool loadLockFile(LockFile *lock) {
    memset(lock, 0, sizeof(LockFile));
    FILE *f = fopen("spm.lock", "r");
    if (!f) return false;
    char line[512];
    int activeIdx = -1;
    while (fgets(line, sizeof(line), f)) {
        char *hash = strchr(line, '#');
        if (hash) *hash = '\0';
        trimNewline(line);
        char *trim = line;
        while (*trim == ' ' || *trim == '\t') trim++;
        if (*trim == '\0') continue;
        if (strncmp(trim, "[package.", 9) == 0) {
            char *end = strchr(trim, ']');
            if (end && lock->packageCount < SPM_MAX_ENTRIES * 2) {
                activeIdx = lock->packageCount++;
                size_t nlen = (size_t)(end - (trim + 9));
                if (nlen >= sizeof(lock->packages[activeIdx].name)) {
                    nlen = sizeof(lock->packages[activeIdx].name) - 1;
                }
                memcpy(lock->packages[activeIdx].name, trim + 9, nlen);
                lock->packages[activeIdx].name[nlen] = '\0';
            }
            continue;
        }
        char *eq = strchr(trim, '=');
        if (!eq) continue;
        *eq = '\0';
        char *key = trim;
        char *val = eq + 1;
        char *kend = key + strlen(key) - 1;
        while (kend > key && (*kend == ' ' || *kend == '\t')) *kend-- = '\0';
        if (activeIdx < 0) {
            if (strcmp(key, "version") == 0) lock->version = atoi(val);
        } else {
            LockPackage *pkg = &lock->packages[activeIdx];
            if (strcmp(key, "type") == 0) stripQuotes(val, pkg->type, sizeof(pkg->type));
            else if (strcmp(key, "version") == 0) stripQuotes(val, pkg->version, sizeof(pkg->version));
            else if (strcmp(key, "source") == 0) stripQuotes(val, pkg->source, sizeof(pkg->source));
            else if (strcmp(key, "checksum") == 0) stripQuotes(val, pkg->checksum, sizeof(pkg->checksum));
        }
    }
    fclose(f);
    return true;
}

bool writeLockFile(const LockFile *lock) {
    FILE *f = fopen("spm.lock", "w");
    if (!f) return false;
    fprintf(f, "# This file is automatically generated by spm. Do not edit manually.\n");
    fprintf(f, "version = 1\n\n");
    for (int i = 0; i < lock->packageCount; i++) {
        const LockPackage *pkg = &lock->packages[i];
        fprintf(f, "[package.%s]\n", pkg->name);
        fprintf(f, "type = \"%s\"\n", pkg->type);
        fprintf(f, "version = \"%s\"\n", pkg->version);
        fprintf(f, "source = \"%s\"\n", pkg->source);
        if (pkg->checksum[0]) fprintf(f, "checksum = \"%s\"\n", pkg->checksum);
        fprintf(f, "\n");
    }
    fclose(f);
    return true;
}

const LockPackage* findLockPackage(const LockFile *lock, const char *name) {
    for (int i = 0; i < lock->packageCount; i++) {
        if (strcmp(lock->packages[i].name, name) == 0) return &lock->packages[i];
    }
    return NULL;
}

void upsertLockPackage(LockFile *lock, const LockPackage *entry) {
    for (int i = 0; i < lock->packageCount; i++) {
        if (strcmp(lock->packages[i].name, entry->name) == 0) {
            lock->packages[i] = *entry;
            return;
        }
    }
    if (lock->packageCount < SPM_MAX_ENTRIES * 2) {
        lock->packages[lock->packageCount++] = *entry;
    }
}

bool verifyLockSync(const SpmConfig *cfg, const LockFile *lock) {
    if (lock->version != 1) return false;
    int totalCfgDeps = 0;
    const ConfigPair *groups[2] = { cfg->deps, cfg->devDeps };
    int counts[2] = { cfg->depCount, cfg->devDepCount };
    for (int g = 0; g < 2; g++) {
        for (int i = 0; i < counts[g]; i++) {
            totalCfgDeps++;
            const LockPackage *lp = findLockPackage(lock, groups[g][i].key);
            if (!lp) {
                logOut(LogError, "lock mismatch: '%s' missing from spm.lock", groups[g][i].key);
                return false;
            }
            if (isUrlSpec(groups[g][i].value)) {
                const char *expectedUrl = stripUrlPrefix(groups[g][i].value);
                if (strcmp(lp->type, "url") != 0 || strcmp(lp->source, expectedUrl) != 0) {
                    logOut(LogError, "lock mismatch: url changed for '%s'", groups[g][i].key);
                    return false;
                }
            } else if (!matchesConstraint(lp->version, groups[g][i].value)) {
                logOut(LogError, "lock mismatch: '%s' locked at %s, config requires %s",
                       groups[g][i].key, lp->version, groups[g][i].value);
                return false;
            }
        }
    }
    if (lock->packageCount != totalCfgDeps) {
        logOut(LogError, "lock mismatch: spm.lock has %d entries, spm.config.toml has %d",
               lock->packageCount, totalCfgDeps);
        return false;
    }
    return true;
}

bool readSeManifest(const char *seConfigPath, SeManifest *out) {
    memset(out, 0, sizeof(SeManifest));
    copyStr(out->version, sizeof(out->version), "0.0.0");
    FILE *f = fopen(seConfigPath, "r");
    if (!f) return false;
    char section[64] = "";
    char line[512];
    while (fgets(line, sizeof(line), f)) {
        char *hash = strchr(line, '#');
        if (hash) *hash = '\0';
        trimNewline(line);
        char *trim = line;
        while (*trim == ' ' || *trim == '\t') trim++;
        if (*trim == '\0') continue;
        if (trim[0] == '[') {
            char *end = strchr(trim, ']');
            if (end) {
                size_t slen = (size_t)(end - trim - 1);
                if (slen >= sizeof(section)) slen = sizeof(section) - 1;
                memcpy(section, trim + 1, slen);
                section[slen] = '\0';
            }
            continue;
        }
        char *eq = strchr(trim, '=');
        if (!eq) continue;
        *eq = '\0';
        char *key = trim;
        char *val = eq + 1;
        char *kend = key + strlen(key) - 1;
        while (kend > key && (*kend == ' ' || *kend == '\t')) *kend-- = '\0';

        if (section[0] == '\0' || strcmp(section, "init") == 0) {
            if (strcmp(key, "name") == 0) stripQuotes(val, out->name, sizeof(out->name));
            else if (strcmp(key, "version") == 0) stripQuotes(val, out->version, sizeof(out->version));
            else if (strcmp(key, "header") == 0) stripQuotes(val, out->header, sizeof(out->header));
            else if (strcmp(key, "sources") == 0) {
                char *cursor = val;
                while ((cursor = strchr(cursor, '"')) != NULL) {
                    char *endQ = strchr(cursor + 1, '"');
                    if (!endQ) break;
                    size_t len = (size_t)(endQ - cursor - 1);
                    if (out->sourceCount < 32 && len < sizeof(out->sources[0])) {
                        memcpy(out->sources[out->sourceCount], cursor + 1, len);
                        out->sources[out->sourceCount][len] = '\0';
                        out->sourceCount++;
                    }
                    cursor = endQ + 1;
                }
            } else if (strcmp(key, "libs") == 0) {
                char *cursor = val;
                while ((cursor = strchr(cursor, '"')) != NULL) {
                    char *endQ = strchr(cursor + 1, '"');
                    if (!endQ) break;
                    size_t len = (size_t)(endQ - cursor - 1);
                    if (out->libCount < 32 && len < sizeof(out->libs[0])) {
                        memcpy(out->libs[out->libCount], cursor + 1, len);
                        out->libs[out->libCount][len] = '\0';
                        out->libCount++;
                    }
                    cursor = endQ + 1;
                }
            }
        } else if (strcmp(section, "dependencies") == 0 && out->depCount < SPM_MAX_ENTRIES) {
            copyStr(out->deps[out->depCount].key, sizeof(out->deps[0].key), key);
            stripQuotes(val, out->deps[out->depCount].value, sizeof(out->deps[0].value));
            out->depCount++;
        }
    }
    fclose(f);
    return true;
}

static bool findInPath(const char *binName, char *outPath, size_t maxLen) {
    const char *pathEnv = getenv("PATH");
    if (!pathEnv) return false;
    char *copy = strdup(pathEnv);
    if (!copy) return false;
#ifdef _WIN32
    const char *delim = ";";
#else
    const char *delim = ":";
#endif
    char *tok = strtok(copy, delim);
    while (tok) {
        char candidate[SPM_PATH_BUF];
        if (joinPath(candidate, sizeof(candidate), tok, binName)) {
#ifdef _WIN32
            if (_access(candidate, 0) == 0) {
#else
            if (access(candidate, X_OK) == 0) {
#endif
                copyStr(outPath, maxLen, candidate);
                free(copy);
                return true;
            }
        }
        tok = strtok(NULL, delim);
    }
    free(copy);
    return false;
}

void resolveCompilerPrefix(char *outPrefix, size_t maxLen) {
    char binPath[SPM_PATH_BUF] = "";
#ifdef _WIN32
    if (!findInPath("sppc.exe", binPath, sizeof(binPath)) &&
        !findInPath("spm.exe", binPath, sizeof(binPath))) {
        GetModuleFileNameA(NULL, binPath, sizeof(binPath));
    }
#elif defined(__APPLE__)
    if (!findInPath("sppc", binPath, sizeof(binPath))) {
        uint32_t sz = sizeof(binPath);
        if (_NSGetExecutablePath(binPath, &sz) != 0) binPath[0] = '\0';
    }
#else
    if (!findInPath("sppc", binPath, sizeof(binPath))) {
        ssize_t n = readlink("/proc/self/exe", binPath, sizeof(binPath) - 1);
        if (n > 0) binPath[n] = '\0';
    }
#endif
    if (binPath[0]) {
        char resolved[SPM_PATH_BUF];
#ifdef _WIN32
        if (_fullpath(resolved, binPath, sizeof(resolved))) {
#else
        if (realpath(binPath, resolved)) {
#endif
            char *lastSep = strrchr(resolved, '/');
            char *lastBsep = strrchr(resolved, '\\');
            if (lastBsep && (!lastSep || lastBsep > lastSep)) lastSep = lastBsep;
            if (lastSep) *lastSep = '\0';
            lastSep = strrchr(resolved, '/');
            lastBsep = strrchr(resolved, '\\');
            if (lastBsep && (!lastSep || lastBsep > lastSep)) lastSep = lastBsep;
            if (lastSep && strcmp(lastSep + 1, "bin") == 0) {
                *lastSep = '\0';
                copyStr(outPrefix, maxLen, resolved);
                return;
            }
        }
    }
#ifdef _WIN32
    const char *localApp = getenv("LOCALAPPDATA");
    if (!joinPath(outPrefix, maxLen, localApp ? localApp : ".", "spp")) {
        copyStr(outPrefix, maxLen, ".");
    }
#else
    const char *home = getenv("HOME");
    if (!joinPath(outPrefix, maxLen, home ? home : "/usr/local", ".local")) {
        copyStr(outPrefix, maxLen, "/usr/local");
    }
#endif
}

void getGlobalModulesDir(char *outDir, size_t maxLen) {
    char prefix[SPM_PATH_BUF];
    resolveCompilerPrefix(prefix, sizeof(prefix));
    char libSpp[SPM_PATH_BUF];
    if (!joinPath3(libSpp, sizeof(libSpp), prefix, "lib", "spp") ||
        !joinPath(outDir, maxLen, libSpp, "modules")) {
        copyStr(outDir, maxLen, "dependencies");
    }
}

bool resolveStdPackagePath(const char *pkgName, char *outSePath, size_t maxLen, char *outVersion, size_t verMax) {
    char candidates[4][SPM_PATH_BUF];
    int count = 0;

    if (joinPath3(candidates[count], SPM_PATH_BUF, "lib", pkgName, "se.config.toml")) count++;

    const char *sppHome = getenv("SPP_HOME");
    if (sppHome && sppHome[0]) {
        char libDir[SPM_PATH_BUF];
        if (joinPath(libDir, sizeof(libDir), sppHome, "lib") &&
            joinPath3(candidates[count], SPM_PATH_BUF, libDir, pkgName, "se.config.toml")) {
            count++;
        }
    }

    char prefix[SPM_PATH_BUF];
    resolveCompilerPrefix(prefix, sizeof(prefix));
    char prefixLib[SPM_PATH_BUF];
    if (joinPath3(prefixLib, sizeof(prefixLib), prefix, "lib", "spp")) {
        char pkgRoot[SPM_PATH_BUF];
        if (joinPath(pkgRoot, sizeof(pkgRoot), prefixLib, "lib") &&
            joinPath3(candidates[count], SPM_PATH_BUF, pkgRoot, pkgName, "se.config.toml")) {
            count++;
        }
    }

    if (joinPath3(candidates[count], SPM_PATH_BUF, "/usr/local/lib/spp/lib", pkgName, "se.config.toml")) {
        count++;
    }

    for (int i = 0; i < count; i++) {
        SeManifest man;
        if (readSeManifest(candidates[i], &man)) {
            copyStr(outSePath, maxLen, candidates[i]);
            if (outVersion && verMax > 0) copyStr(outVersion, verMax, man.version);
            return true;
        }
    }
    return false;
}

bool resolveInstalledModulePath(const char *pkgName, char *outSePath, size_t maxLen, char *outVersion, size_t verMax) {
    char candidates[5][SPM_PATH_BUF];
    int count = 0;

    if (joinPath3(candidates[count], SPM_PATH_BUF, "dependencies", pkgName, "se.config.toml")) {
        count++;
    }

    char globalDir[SPM_PATH_BUF];
    getGlobalModulesDir(globalDir, sizeof(globalDir));
    if (joinPath3(candidates[count], SPM_PATH_BUF, globalDir, pkgName, "se.config.toml")) {
        count++;
    }

#ifndef _WIN32
    const char *home = getenv("HOME");
    if (home && home[0]) {
        char localMods[SPM_PATH_BUF];
        if (joinPath(localMods, sizeof(localMods), home, ".local/lib/spp/modules") &&
            joinPath3(candidates[count], SPM_PATH_BUF, localMods, pkgName, "se.config.toml")) {
            count++;
        }
    }
    if (joinPath3(candidates[count], SPM_PATH_BUF, "/usr/local/lib/spp/modules", pkgName, "se.config.toml")) {
        count++;
    }
    if (joinPath3(candidates[count], SPM_PATH_BUF, "/usr/lib/spp/modules", pkgName, "se.config.toml")) {
        count++;
    }
#endif

    for (int i = 0; i < count; i++) {
        SeManifest man;
        if (readSeManifest(candidates[i], &man)) {
            copyStr(outSePath, maxLen, candidates[i]);
            if (outVersion && verMax > 0) copyStr(outVersion, verMax, man.version);
            return true;
        }
    }
    return false;
}