/*
(C) 2026 github.com/fds-studio @ FDS
This program is licensed under AGPLv3 terms
SPDX-License-Identifier: AGPL-3.0-only
*/

#include "spm.h"

int main(int argc, char **argv) {
    if (argc < 2) {
        fprintf(stderr, "usage: spm <init|install|update|login|push|pack|build|run|test|clean|-v> [args]\n");
        return 1;
    }

    if (argc == 2 && (strcmp(argv[1], "--version") == 0 || strcmp(argv[1], "-v") == 0)) {
        printf("spm v1.0.0\n");
        return 0;
    }

    if (!scanVerbosityFlags(argc, argv)) return 1;

    if (strcmp(argv[1], "init") == 0) return cmdInit();
    if (strcmp(argv[1], "pack") == 0) return cmdPack();
    if (strcmp(argv[1], "clean") == 0) return cmdClean();

    if (strcmp(argv[1], "login") == 0) {
        SpmConfig cfg;
        loadSpmConfig(&cfg, false);
        return cmdLogin(&cfg);
    }

    if (strcmp(argv[1], "push") == 0) {
        SpmConfig cfg;
        loadSpmConfig(&cfg, false);
        return cmdPush(&cfg);
    }

    if (strcmp(argv[1], "test") == 0) {
        SpmConfig cfg;
        loadSpmConfig(&cfg, false);
        return cmdTest(&cfg, argc, argv);
    }

    SpmConfig cfg;
    if (!loadSpmConfig(&cfg, true)) return 1;

    if (strcmp(argv[1], "install") == 0) return cmdInstall(&cfg, argc, argv);
    if (strcmp(argv[1], "update") == 0) return cmdUpdate(&cfg);
    if (strcmp(argv[1], "build") == 0) return cmdBuild(&cfg, argc, argv);
    if (strcmp(argv[1], "run") == 0) return cmdRun(&cfg, argc, argv);

    logOut(LogFatal, "unknown command '%s'", argv[1]);
    return 1;
}