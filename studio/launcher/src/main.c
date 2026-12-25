// The R36 launcher: the menu the console starts with. Pick a game with the d-pad and press A.
//
// The launcher does not run games itself. It writes the chosen folder to $R36_RUN/launch and quits;
// r36-session (console/r36-session) then runs the game and starts the launcher again when the game ends.
#include "battery.h"
#include "games.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if !defined(R36_TARGET_WEB)
#include <arpa/inet.h>
#include <ifaddrs.h>
#include <netinet/in.h>
#endif

#define CARD 260.0f       // size of the selected game's icon
#define SPACING 330.0f    // distance between icons

static GameInfo games[MAX_GAMES];
static int gameCount;
static int selected;
static float scroll;          // follows `selected` smoothly
static float launching = -1;  // seconds left before quitting to start the game
static char banner[200];
static float bannerTime;
static char address[64];
static const char *runDir;
static Vector2 dust[90];

// ---------------------------------------------------------------------------------------------------------- setup

static void FindAddress(void) {
#if !defined(R36_TARGET_WEB)
    struct ifaddrs *list;
    if (getifaddrs(&list) != 0) return;
    for (struct ifaddrs *a = list; a; a = a->ifa_next) {
        if (!a->ifa_addr || a->ifa_addr->sa_family != AF_INET || strcmp(a->ifa_name, "lo") == 0) continue;
        if (strncmp(a->ifa_name, "docker", 6) == 0 || strncmp(a->ifa_name, "br-", 3) == 0) continue;
        inet_ntop(AF_INET, &((struct sockaddr_in *)a->ifa_addr)->sin_addr, address, sizeof address);
        break;
    }
    freeifaddrs(list);
#endif
}

// The session writes "<id> <exit code>" after each game. A non-zero code means the game crashed.
static void ReadLastExit(void) {
    FILE *f = fopen(TextFormat("%s/last-exit", runDir), "r");
    if (!f) return;
    char id[64] = {0};
    int code = 0;
    if (fscanf(f, "%63s %d", id, &code) == 2) {
        int i = FindGame(games, gameCount, id);
        if (i >= 0) selected = i;   // come back to the game that was just played
        if (code != 0) {
            snprintf(banner, sizeof banner, "Oops! %s crashed. Your coding buddy can find out why.",
                     i >= 0 ? games[i].title : id);
            bannerTime = 1e9f;   // stays until a button is pressed
            R36FlashStickLights(RED, 0.25f, 3);
            R36Log("%s exited with code %d", id, code);
        }
    }
    fclose(f);
    remove(TextFormat("%s/last-exit", runDir));
}

// Music plays unless Configuration > Launcher music turned it off: then this file exists (configuration/src/main.c
// writes it; the same path there).
static bool MusicOn(void) {
#if defined(R36_TARGET_CONSOLE)
    return !FileExists("/storage/r36/no-launcher-music");
#else
    return !FileExists(TextFormat("%s/no-launcher-music", runDir));
#endif
}

static void Init(void) {
    runDir = getenv("R36_RUN");
    if (!runDir || !*runDir) runDir = "/tmp/r36";
    const char *gamesDir = getenv("R36_GAMES");
    if (!gamesDir || !*gamesDir) gamesDir = "/storage/games";
    gameCount = LoadGames(gamesDir, games, MAX_GAMES);
#if defined(R36_TARGET_CONSOLE)
    OrderGames(games, gameCount, "/storage/r36/order.txt");
#else
    OrderGames(games, gameCount, TextFormat("%s/order.txt", runDir));
#endif
    // after the games: the console's own entries (Terminal), from $R36_SYSTEM (set by r36-session)
    const char *systemDir = getenv("R36_SYSTEM");
    if (systemDir && *systemDir && DirectoryExists(systemDir))
        gameCount += LoadGames(systemDir, games + gameCount, MAX_GAMES - gameCount);
    MoveLastToEnd(games, gameCount);   // Configuration is always the last entry
    // The stick lights: a slow, dim rainbow (a crash below flashes red over it)
    R36SetStickLightBrightness(0.35f);
    R36StickLightEffect(R36_LIGHTS_RAINBOW, WHITE, 0.15f);
    if (MusicOn()) R36PlayMusic("assets/music/vflower", 0);
    ReadLastExit();
    scroll = (float)selected;
    FindAddress();
    for (int i = 0; i < 90; i++) {
        dust[i] = (Vector2){(float)GetRandomValue(0, R36_SCREEN_WIDTH), (float)GetRandomValue(0, R36_SCREEN_HEIGHT)};
    }
}

static void Close(void) { UnloadGames(games, gameCount); }

// ---------------------------------------------------------------------------------------------------------- update

static void Launch(void) {
    FILE *f = fopen(TextFormat("%s/launch", runDir), "w");
    if (!f) {
        snprintf(banner, sizeof banner, "Cannot start games: %s is not writable", runDir);
        bannerTime = 1e9f;
        return;
    }
    fprintf(f, "%s\n", games[selected].dir);
    fclose(f);
    R36Log("launching %s", games[selected].dir);
    R36PlaySfx(R36_SFX_COIN);
    R36StopMusic(0.3f);
    R36SetStickLightBrightness(1);
    R36FlashStickLights(WHITE, 0.1f, 1);
    launching = 0.35f;   // show "Starting..." for a moment, then quit
}

static void Update(float dt) {
    BatteryUpdate(dt);
    for (int b = 0; b < R36_BUTTON_COUNT; b++) {
        if (R36ButtonPressed((R36Button)b) && bannerTime > 1) bannerTime = 1;   // fade out
    }
    if (bannerTime <= 1) bannerTime = fmaxf(0, bannerTime - dt);
    if (launching >= 0) {
        launching -= dt;
        if (launching < 0) R36Quit();
        return;
    }
    if (gameCount == 0) return;
    int before = selected;
    if (R36ButtonPressed(R36_RIGHT) || R36ButtonPressed(R36_R1)) selected = (selected + 1) % gameCount;
    if (R36ButtonPressed(R36_LEFT) || R36ButtonPressed(R36_L1)) selected = (selected + gameCount - 1) % gameCount;
    if (selected != before) R36PlaySfx(R36_SFX_BLIP);
    if (R36ButtonPressed(R36_A) || R36ButtonPressed(R36_START)) Launch();
    scroll += (selected - scroll) * fminf(1, dt * 12);
}

// ---------------------------------------------------------------------------------------------------------- draw

static void DrawCentered(const char *text, float cx, float y, int size, Color color) {
    DrawText(text, (int)(cx - MeasureText(text, size) / 2.0f), (int)y, size, color);
}

// Word-wraps `text` into lines no wider than `width`, centred on cx.
static void DrawWrapped(const char *text, float cx, float y, float width, int size, Color color) {
    char line[200] = {0};
    const char *p = text;
    int lines = 0;
    while (*p && lines < 3) {
        int len = 0, lastSpace = -1;
        while (p[len] && len < (int)sizeof line - 1) {
            memcpy(line, p, len + 1);
            line[len + 1] = 0;
            if (MeasureText(line, size) > width) break;
            if (p[len] == ' ') lastSpace = len;
            len++;
        }
        if (p[len] && lastSpace > 0) len = lastSpace;
        memcpy(line, p, len);
        line[len] = 0;
        DrawCentered(line, cx, y + lines * (size + 8), size, color);
        p += len;
        while (*p == ' ') p++;
        lines++;
    }
}

static void DrawIcon(const GameInfo *g, Rectangle r, float alpha) {
    DrawRectangleRounded((Rectangle){r.x + 6, r.y + 10, r.width, r.height}, 0.18f, 12, Fade(BLACK, 0.35f * alpha));
    if (g->icon.id) {
        DrawTexturePro(g->icon, (Rectangle){0, 0, (float)g->icon.width, (float)g->icon.height}, r, (Vector2){0, 0}, 0,
                       Fade(WHITE, alpha));
        DrawRectangleRoundedLinesEx(r, 0.05f, 8, 4, Fade(WHITE, 0.25f * alpha));
        return;
    }
    // No icon.png: a coloured tile with the first letter of the title.
    DrawRectangleRounded(r, 0.18f, 12, Fade(g->color, alpha));
    DrawRectangleRounded((Rectangle){r.x, r.y, r.width, r.height * 0.5f}, 0.3f, 12, Fade(WHITE, 0.12f * alpha));
    char letter[2] = {g->title[0] ? g->title[0] : '?', 0};
    if (letter[0] >= 'a' && letter[0] <= 'z') letter[0] -= 32;
    int size = (int)(r.height * 0.6f);
    DrawCentered(letter, r.x + r.width / 2, r.y + r.height / 2 - size / 2.0f + size * 0.05f, size, Fade(WHITE, alpha));
}

static void DrawBackground(void) {
    float t = (float)GetTime();
    DrawRectangleGradientV(0, 0, R36_SCREEN_WIDTH, R36_SCREEN_HEIGHT, (Color){20, 22, 56, 255}, (Color){58, 30, 86, 255});
    for (int i = 0; i < 90; i++) {
        float y = fmodf(dust[i].y + t * (8 + i % 5 * 4), R36_SCREEN_HEIGHT);
        DrawCircleV((Vector2){dust[i].x, y}, 1 + i % 3, Fade(WHITE, 0.25f + 0.25f * sinf(t * 2 + i)));
    }
}

static void Draw(void) {
    DrawBackground();
    DrawText("My Games", 40, 32, 48, RAYWHITE);
    BatteryDraw(R36_SCREEN_WIDTH - 24, 28);
    if (address[0]) {
        const char *a = TextFormat("%s", address);
        DrawText(a, R36_SCREEN_WIDTH - MeasureText(a, 16) - 24, 68, 16, Fade(RAYWHITE, 0.45f));
    }

    if (gameCount == 0) {
        DrawCentered("No games yet!", 512, 300, 48, GOLD);
        DrawCentered("Make one with your coding buddy", 512, 380, 24, RAYWHITE);
        DrawCentered("and send it here with:", 512, 416, 24, RAYWHITE);
        DrawCentered("r36 push", 512, 470, 32, (Color){150, 220, 255, 255});
    } else {
        float cy = 290;
        for (int i = 0; i < gameCount; i++) {
            float d = i - scroll;
            if (fabsf(d) > 2.5f) continue;
            float k = fmaxf(0.6f, 1.0f - fabsf(d) * 0.35f);   // smaller further from the middle
            float size = CARD * k;
            float cx = 512 + d * SPACING;
            float alpha = fmaxf(0.25f, 1.0f - fabsf(d) * 0.45f);
            DrawIcon(&games[i], (Rectangle){cx - size / 2, cy - size / 2, size, size}, alpha);
        }
        Rectangle sel = {512 - CARD / 2 - 10, cy - CARD / 2 - 10, CARD + 20, CARD + 20};
        float pulse = 0.5f + 0.5f * sinf((float)GetTime() * 4);
        DrawRectangleRoundedLinesEx(sel, 0.18f, 12, 5, Fade(GOLD, 0.6f + 0.4f * pulse));

        const GameInfo *g = &games[selected];
        DrawCentered(g->title, 512, 452, R36FitText(g->title, 40, 960), RAYWHITE);
        if (g->author[0]) {
            const char *by = TextFormat("by %s", g->author);
            DrawCentered(by, 512, 508, R36FitText(by, 16, 960), (Color){190, 190, 230, 255});
        }
        DrawWrapped(g->description, 512, 550, 880, 16, Fade(RAYWHITE, 0.85f));
    }

    // Help bar
    DrawRectangle(0, R36_SCREEN_HEIGHT - 64, R36_SCREEN_WIDTH, 64, Fade(BLACK, 0.35f));
    if (gameCount > 0) {
        const char *play = "{A} Play  {LEFT}{RIGHT} Choose";
        R36DrawHint(play, 28, R36_SCREEN_HEIGHT - 40, 16, RAYWHITE);
        DrawText(TextFormat("%d/%d", selected + 1, gameCount), 44 + R36MeasureHint(play, 16), R36_SCREEN_HEIGHT - 40, 16,
                 Fade(RAYWHITE, 0.5f));
    }
    const char *hint = "Hold {START}+{SELECT}: back here";
    R36DrawHint(hint, R36_SCREEN_WIDTH - R36MeasureHint(hint, 16) - 28, R36_SCREEN_HEIGHT - 40, 16, Fade(RAYWHITE, 0.7f));

    if (bannerTime > 0) {
        float a = fminf(1, bannerTime);
        float y = R36_SCREEN_HEIGHT - 140;
        DrawRectangleRounded((Rectangle){60, y, R36_SCREEN_WIDTH - 120, 60}, 0.4f, 8, Fade((Color){190, 50, 60, 255}, 0.92f * a));
        DrawCentered(banner, 512, y + 22, R36FitText(banner, 16, R36_SCREEN_WIDTH - 160), Fade(WHITE, a));
    }
    if (launching >= 0) {
        DrawRectangle(0, 0, R36_SCREEN_WIDTH, R36_SCREEN_HEIGHT, Fade(BLACK, 0.6f));
        const char *starting = TextFormat("Starting %s...", games[selected].title);
        DrawCentered(starting, 512, 360, R36FitText(starting, 32, 960), GOLD);
    }
}

int main(void) {
    return R36Run((R36Game){.title = "R36", .init = Init, .update = Update, .draw = Draw, .close = Close});
}
