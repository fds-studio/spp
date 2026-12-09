/*
(C) 2026 github.com/fds-studio @ FDS
This program is licensed under AGPLv3 terms
SPDX-License-Identifier: AGPL-3.0-only
*/

#include "sppc.h"

static void appendStr(CharBuffer *buf, const char *str) {
    for (int i = 0; str[i]; i++) {
        charBufferPush(buf, str[i]);
    }
}

static void trimTrailingSpaces(CharBuffer *buf) {
    while (buf->length > 0 && (buf->data[buf->length - 1] == ' ' || buf->data[buf->length - 1] == '\t')) {
        buf->data[--buf->length] = '\0';
    }
}

static void appendIndentSpaces(CharBuffer *buf, int depth) {
    for (int i = 0; i < depth * 4; i++) {
        charBufferPush(buf, ' ');
    }
}

static char* formatSppSource(const char *source) {
    CharBuffer out;
    charBufferInit(&out);

    int braceDepth = 0;
    bool inBlockComment = false;
    int blankRun = 0;
    const char *cursor = source;

    while (*cursor) {
        const char *lineEnd = cursor;
        while (*lineEnd && *lineEnd != '\n') lineEnd++;

        int rawLen = (int)(lineEnd - cursor);
        char *rawLine = malloc((size_t)rawLen + 1);
        if (!rawLine) {
            free(out.data);
            return NULL;
        }
        memcpy(rawLine, cursor, (size_t)rawLen);
        rawLine[rawLen] = '\0';

        int startIdx = 0;
        while (rawLine[startIdx] == ' ' || rawLine[startIdx] == '\t' || rawLine[startIdx] == '\r') {
            startIdx++;
        }
        int endIdx = rawLen - 1;
        while (endIdx >= startIdx && (rawLine[endIdx] == ' ' || rawLine[endIdx] == '\t' || rawLine[endIdx] == '\r')) {
            endIdx--;
        }

        if (startIdx > endIdx) {
            if (out.length > 0 && blankRun == 0) {
                charBufferPush(&out, '\n');
                blankRun = 1;
            }
            free(rawLine);
            if (*lineEnd == '\n') cursor = lineEnd + 1;
            else break;
            continue;
        }
        blankRun = 0;

        if (inBlockComment) {
            appendIndentSpaces(&out, braceDepth);
            for (int i = startIdx; i <= endIdx; i++) {
                charBufferPush(&out, rawLine[i]);
                if (rawLine[i] == '*' && i + 1 <= endIdx && rawLine[i + 1] == '/') {
                    charBufferPush(&out, '/');
                    i++;
                    inBlockComment = false;
                }
            }
            charBufferPush(&out, '\n');
            free(rawLine);
            if (*lineEnd == '\n') cursor = lineEnd + 1;
            else break;
            continue;
        }

        int lineIndent = braceDepth;
        if (rawLine[startIdx] == '}') {
            lineIndent = braceDepth > 0 ? braceDepth - 1 : 0;
        }
        appendIndentSpaces(&out, lineIndent);

        bool inString = false;
        bool inLineComment = false;
        bool lastWasSpace = true;

        for (int i = startIdx; i <= endIdx; i++) {
            char ch = rawLine[i];
            char nextCh = (i + 1 <= endIdx) ? rawLine[i + 1] : '\0';

            if (inLineComment) {
                charBufferPush(&out, ch);
                continue;
            }

            if (inBlockComment) {
                charBufferPush(&out, ch);
                if (ch == '*' && nextCh == '/') {
                    charBufferPush(&out, '/');
                    i++;
                    inBlockComment = false;
                    lastWasSpace = false;
                }
                continue;
            }

            if (inString) {
                charBufferPush(&out, ch);
                if (ch == '\\' && i + 1 <= endIdx) {
                    charBufferPush(&out, rawLine[++i]);
                } else if (ch == '"') {
                    inString = false;
                }
                lastWasSpace = false;
                continue;
            }

            if (ch == '/' && nextCh == '/') {
                if (!lastWasSpace && out.length > 0) charBufferPush(&out, ' ');
                appendStr(&out, "//");
                i++;
                inLineComment = true;
                continue;
            }

            if (ch == '/' && nextCh == '*') {
                if (!lastWasSpace && out.length > 0) charBufferPush(&out, ' ');
                appendStr(&out, "/*");
                i++;
                inBlockComment = true;
                continue;
            }

            if (ch == 'r' && nextCh == '"') {
                appendStr(&out, "r\"");
                i++;
                inString = true;
                lastWasSpace = false;
                continue;
            }

            if (ch == '"') {
                charBufferPush(&out, '"');
                inString = true;
                lastWasSpace = false;
                continue;
            }

            if (ch == ' ' || ch == '\t') {
                if (!lastWasSpace) {
                    charBufferPush(&out, ' ');
                    lastWasSpace = true;
                }
                continue;
            }

            if (ch == '{') {
                if (!lastWasSpace && out.length > 0 && out.data[out.length - 1] != '(') {
                    charBufferPush(&out, ' ');
                }
                charBufferPush(&out, '{');
                braceDepth++;
                if (nextCh != '\0' && nextCh != '}' && nextCh != ')' && nextCh != ';') {
                    charBufferPush(&out, ' ');
                    lastWasSpace = true;
                } else {
                    lastWasSpace = false;
                }
                continue;
            }

            if (ch == '}') {
                if (braceDepth > 0) braceDepth--;
                trimTrailingSpaces(&out);
                if (out.length > 0 && out.data[out.length - 1] != '\n' && out.data[out.length - 1] != '{') {
                    charBufferPush(&out, ' ');
                }
                charBufferPush(&out, '}');
                if (nextCh != '\0' && nextCh != ';' && nextCh != ',' && nextCh != ')') {
                    charBufferPush(&out, ' ');
                    lastWasSpace = true;
                } else {
                    lastWasSpace = false;
                }
                continue;
            }

            if (ch == ',' || ch == ';') {
                trimTrailingSpaces(&out);
                charBufferPush(&out, ch);
                if (nextCh != '\0' && nextCh != ')' && nextCh != '}') {
                    charBufferPush(&out, ' ');
                    lastWasSpace = true;
                } else {
                    lastWasSpace = false;
                }
                continue;
            }

            if (ch == ')' || ch == ']') {
                trimTrailingSpaces(&out);
                charBufferPush(&out, ch);
                lastWasSpace = false;
                continue;
            }

            if (ch == '(' || ch == '[') {
                charBufferPush(&out, ch);
                lastWasSpace = true;
                continue;
            }

            charBufferPush(&out, ch);
            lastWasSpace = false;
        }

        trimTrailingSpaces(&out);
        charBufferPush(&out, '\n');
        free(rawLine);

        if (*lineEnd == '\n') cursor = lineEnd + 1;
        else break;
    }

    while (out.length > 1 && out.data[out.length - 1] == '\n' && out.data[out.length - 2] == '\n') {
        out.data[--out.length] = '\0';
    }

    return out.data;
}

bool formatSppFile(const char *filePath, bool checkOnly) {
    char *original = readRegularFile(filePath, NULL);
    if (!original) {
        logMessage(LogLevelFatal, "cannot open '%s' for formatting", filePath);
        return false;
    }

    char *formatted = formatSppSource(original);
    if (!formatted) {
        free(original);
        logMessage(LogLevelFatal, "out of memory formatting '%s'", filePath);
        return false;
    }

    bool identical = (strcmp(original, formatted) == 0);

    if (checkOnly) {
        free(original);
        free(formatted);
        if (!identical) {
            logMessage(LogLevelWarn, "'%s' is not formatted", filePath);
            return false;
        }
        logMessage(LogLevelInfo, "'%s' is formatted", filePath);
        return true;
    }

    if (identical) {
        logMessage(LogLevelDebug, "'%s' unchanged", filePath);
        free(original);
        free(formatted);
        return true;
    }

    FILE *outFile = fopen(filePath, "wb");
    if (!outFile) {
        logMessage(LogLevelFatal, "cannot write formatted output to '%s'", filePath);
        free(original);
        free(formatted);
        return false;
    }
    fwrite(formatted, 1, strlen(formatted), outFile);
    fclose(outFile);

    free(original);
    free(formatted);
    logMessage(LogLevelInfo, "formatted '%s'", filePath);
    return true;
}