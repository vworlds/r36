// games.c - reads the game folders and their game.toml files.
#include "games.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

static char *Trim(char *s) {
    while (isspace((unsigned char)*s)) s++;
    char *end = s + strlen(s);
    while (end > s && isspace((unsigned char)end[-1])) *--end = 0;
    return s;
}

// Reads the value of `key = "value"` (or key = value) lines. Only the simple subset of TOML we use.
static void ReadToml(const char *path, GameInfo *g) {
    FILE *f = fopen(path, "r");
    if (!f) return;
    char line[600];
    while (fgets(line, sizeof line, f)) {
        char *s = Trim(line);
        if (*s == '#' || *s == '[' || *s == 0) continue;
        char *eq = strchr(s, '=');
        if (!eq) continue;
        *eq = 0;
        char *key = Trim(s), *value = Trim(eq + 1);
        if (*value == '"') {
            value++;
            char *close = strrchr(value, '"');
            if (close) *close = 0;
        } else {
            char *comment = strchr(value, '#');
            if (comment) *comment = 0;
            value = Trim(value);
        }
        if (strcmp(key, "title") == 0) snprintf(g->title, sizeof g->title, "%s", value);
        else if (strcmp(key, "author") == 0) snprintf(g->author, sizeof g->author, "%s", value);
        else if (strcmp(key, "description") == 0) snprintf(g->description, sizeof g->description, "%s", value);
        else if (strcmp(key, "exec") == 0) snprintf(g->exec, sizeof g->exec, "%s", value);
        else if (strcmp(key, "last") == 0) g->last = strcmp(value, "true") == 0;
    }
    fclose(f);
}

static Color ColorForName(const char *name) {
    unsigned h = 5381;
    for (const char *p = name; *p; p++) h = h * 33 + (unsigned char)*p;
    return ColorFromHSV((float)(h % 360), 0.55f, 0.85f);
}

static int ByTitle(const void *a, const void *b) {   // `last` entries after the others
    const GameInfo *x = a, *y = b;
    if (x->last != y->last) return x->last ? 1 : -1;
    return strcasecmp(x->title, y->title);
}

void OrderGames(GameInfo *games, int count, const char *path) {
    FILE *f = fopen(path, "r");
    if (!f) return;
    char line[256], id[64];
    int placed = 0;
    while (placed < count && fgets(line, sizeof line, f)) {
        if (sscanf(line, " %63[^# \t\r\n]", id) != 1) continue;
        for (int i = placed; i < count; i++) {
            if (strcmp(games[i].id, id) != 0) continue;
            GameInfo g = games[i];
            memmove(&games[placed + 1], &games[placed], (size_t)(i - placed) * sizeof *games);
            games[placed++] = g;
            break;
        }
    }
    fclose(f);
}

void MoveLastToEnd(GameInfo *games, int count) {   // stable: the others keep their order
    GameInfo tmp;
    for (int pass = 0, i = 0; pass < count && i < count; pass++) {
        if (games[i].last) {
            tmp = games[i];
            memmove(&games[i], &games[i + 1], sizeof(GameInfo) * (size_t)(count - i - 1));
            games[count - 1] = tmp;
        } else {
            i++;
        }
    }
}

int LoadGames(const char *gamesDir, GameInfo *games, int max) {
    if (!DirectoryExists(gamesDir)) {
        R36Log("games folder %s does not exist", gamesDir);
        return 0;
    }
    FilePathList entries = LoadDirectoryFiles(gamesDir);
    int count = 0;
    for (unsigned i = 0; i < entries.count && count < max; i++) {
        const char *dir = entries.paths[i];
        if (!DirectoryExists(dir) || !FileExists(TextFormat("%s/game.toml", dir))) continue;
        GameInfo *g = &games[count];
        memset(g, 0, sizeof *g);
        snprintf(g->dir, sizeof g->dir, "%s", dir);
        snprintf(g->id, sizeof g->id, "%s", GetFileName(dir));
        snprintf(g->title, sizeof g->title, "%s", g->id);
        snprintf(g->exec, sizeof g->exec, "game");
        ReadToml(TextFormat("%s/game.toml", dir), g);
        if (!FileExists(TextFormat("%s/%s", dir, g->exec))) {
            R36Log("skipping %s: no program '%s' (build it for this machine first)", g->id, g->exec);
            continue;
        }
        const char *icon = TextFormat("%s/icon.png", dir);
        if (FileExists(icon)) {
            g->icon = LoadTexture(icon);
            SetTextureFilter(g->icon, TEXTURE_FILTER_BILINEAR);
        }
        g->color = ColorForName(g->id);
        count++;
    }
    UnloadDirectoryFiles(entries);
    qsort(games, count, sizeof(GameInfo), ByTitle);
    R36Log("found %d games in %s", count, gamesDir);
    return count;
}

void UnloadGames(GameInfo *games, int count) {
    for (int i = 0; i < count; i++) {
        if (games[i].icon.id) UnloadTexture(games[i].icon);
    }
}

int FindGame(const GameInfo *games, int count, const char *id) {
    for (int i = 0; i < count; i++) {
        if (strcmp(games[i].id, id) == 0) return i;
    }
    return -1;
}
