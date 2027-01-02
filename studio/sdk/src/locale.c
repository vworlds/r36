// locale.c - the studio's own screens in the player's language (R36SetLanguage): the texts of sdk/locales/<code>.txt,
// built into the library. A new language: its file there, an _r36_embed line in cmake/r36.cmake and a line in LOCALES.
// Only the character editor has texts so far, so only games with the editor carry them.
#include "character.h"

#include "r36_locale_es.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const struct { const char *code; const unsigned char *data; size_t size; } LOCALES[] = {
    {"es", R36_LOCALE_ES, sizeof R36_LOCALE_ES},
};

typedef struct Pair { const char *key, *text; } Pair;
static Pair *pairs;
static int pairCount, pairRoom;
static char **kept;          // the files' texts, which the pairs point into
static int keptCount;
static char built[16] = "?";
static int builtFiles = -1;

// "key = text" lines of a file (kept: the pairs point into it). prefix: put before every key, or NULL.
static void Add(char *file, const char *prefix) {
    kept = realloc(kept, sizeof *kept * (size_t)(keptCount + 1));
    kept[keptCount++] = file;
    for (char *line = file, *next; line; line = next) {
        next = strchr(line, '\n');
        if (next) *next++ = 0;
        line += strspn(line, " \t\r");
        char *eq = strstr(line, " = ");
        if (*line == '#' || !eq) continue;
        *eq = 0;
        char *text = eq + 3;
        text += strspn(text, " \t");
        for (char *end = text + strlen(text); end > text && strchr(" \t\r", end[-1]);) *--end = 0;
        for (char *end = eq; end > line && strchr(" \t", end[-1]);) *--end = 0;
        const char *key = line;
        if (prefix) {
            size_t n = strlen(prefix) + strlen(line) + 1;
            char *with = malloc(n);
            snprintf(with, n, "%s%s", prefix, line);
            kept = realloc(kept, sizeof *kept * (size_t)(keptCount + 1));
            key = kept[keptCount++] = with;
        }
        if (pairCount == pairRoom) pairs = realloc(pairs, sizeof *pairs * (size_t)(pairRoom = pairRoom ? pairRoom * 2 : 256));
        pairs[pairCount++] = (Pair){key, text};
    }
}

static void Build(void) {
    int files = 0;
    while (R36InternalPartsFile(files)) files++;
    const char *code = R36Language();
    if (strcmp(built, code) == 0 && builtFiles == files) return;
    for (int i = 0; i < keptCount; i++) free(kept[i]);
    keptCount = pairCount = 0;
    snprintf(built, sizeof built, "%s", code);
    builtFiles = files;
    for (int f = 0; f < files; f++) {   // the game's own first: they win. parts.txt -> parts.es.txt
        char path[512];
        const char *parts = R36InternalPartsFile(f), *dot = strrchr(parts, '.');
        snprintf(path, sizeof path, "%.*s.%s.txt", (int)(dot ? dot - parts : (long)strlen(parts)), parts, code);
        char *text = R36InternalLoadText(path);
        if (text) Add(text, "part.");
    }
    for (size_t i = 0; i < sizeof LOCALES / sizeof *LOCALES; i++) {
        if (strcmp(LOCALES[i].code, code) != 0) continue;
        char *text = malloc(LOCALES[i].size + 1);
        memcpy(text, LOCALES[i].data, LOCALES[i].size);
        text[LOCALES[i].size] = 0;
        Add(text, NULL);
    }
}

static const char *Find(const char *key) {
    for (int i = 0; i < pairCount; i++)
        if (strcmp(pairs[i].key, key) == 0) return pairs[i].text;
    return NULL;
}

const char *R36InternalText(const char *english) {
    Build();
    const char *text = english ? Find(english) : NULL;
    return text ? text : english;
}

void R36InternalNameText(const char *kind, const char *id, char *out, size_t size) {
    char key[96];
    Build();
    snprintf(key, sizeof key, "%s.%s", kind, id);
    const char *text = Find(key);
    size_t n = strlen(key), digits = 0;
    while (digits < n && key[n - 1 - digits] >= '0' && key[n - 1 - digits] <= '9') digits++;
    if (!text && digits > 0 && digits < n) {   // hair_12 -> "part.hair_#", and its # is 12
        char number[16], family[96];
        snprintf(number, sizeof number, "%s", key + n - digits);
        snprintf(family, sizeof family, "%.*s#", (int)(n - digits), key);
        const char *t = Find(family), *at = t ? strchr(t, '#') : NULL;
        if (t) {
            if (at) snprintf(out, size, "%.*s%s%s", (int)(at - t), t, number, at + 1);
            else snprintf(out, size, "%s", t);
            return;
        }
    }
    if (text) {
        snprintf(out, size, "%s", text);
        return;
    }
    snprintf(out, size, "%s", id);   // "fire_sword" -> "Fire sword"
    for (char *p = out; *p; p++) if (*p == '_') *p = ' ';
    if (out[0] >= 'a' && out[0] <= 'z') out[0] = (char)(out[0] - 32);
}
