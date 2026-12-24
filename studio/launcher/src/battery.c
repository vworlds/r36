#include "battery.h"

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define READ_EVERY 2.0f   // seconds: soon enough to see the charger being connected
#define LOW 20            // red from here down
#define HALF 50           // yellow from here down
#define EMPTY 10          // blinks from here down
#define WIDTH 58.0f
#define HEIGHT 28.0f
#define TIP 5.0f          // the bump at the right end
#define NUMBER 16         // size of the "85%"

static int percent = -1;   // -1: no battery found
static bool plugged;
static float nextRead;

// First line of <dir>/<supply>/<file>, "" when there is none.
static const char *Value(const char *dir, const char *supply, const char *file) {
    static char line[64];
    line[0] = 0;
    char path[320];
    if (snprintf(path, sizeof path, "%s/%s/%s", dir, supply, file) >= (int)sizeof path) return line;
    FILE *f = fopen(path, "r");
    if (!f) return line;
    if (!fgets(line, sizeof line, f)) line[0] = 0;
    fclose(f);
    line[strcspn(line, "\n")] = 0;
    return line;
}

// Linux lists the battery and the chargers as folders of small files.
static void Read(void) {
    const char *dir = getenv("R36_POWER_SUPPLY");   // (tests: a folder with made-up values)
    if (!dir || !*dir) dir = "/sys/class/power_supply";
    percent = -1;
    plugged = false;
    DIR *d = opendir(dir);
    if (!d) return;
    for (struct dirent *e; (e = readdir(d));) {
        if (e->d_name[0] == '.') continue;
        if (strcmp(Value(dir, e->d_name, "type"), "Battery") != 0) {
            if (atoi(Value(dir, e->d_name, "online")) > 0) plugged = true;
        } else if (strcmp(Value(dir, e->d_name, "scope"), "Device") != 0) {   // (Device: a wireless mouse's)
            const char *v = Value(dir, e->d_name, "capacity");
            if (*v) percent = atoi(v) < 0 ? 0 : atoi(v) > 100 ? 100 : atoi(v);
        }
    }
    closedir(d);
}

void BatteryUpdate(float dt) {
    nextRead -= dt;
    if (nextRead > 0) return;
    nextRead = READ_EVERY;
    Read();
}

void BatteryDraw(float right, float y) {
    if (percent < 0) return;
    Color color = percent <= LOW ? (Color){240, 70, 70, 255} : percent <= HALF ? (Color){250, 200, 60, 255} : (Color){80, 210, 100, 255};
    Color frame = Fade(RAYWHITE, 0.9f);
    Rectangle body = {right - TIP - WIDTH, y, WIDTH, HEIGHT};
    DrawRectangleRounded((Rectangle){body.x + WIDTH + 1, y + HEIGHT * 0.3f, TIP - 1, HEIGHT * 0.4f}, 0.5f, 4, frame);
    DrawRectangleRounded(body, 0.3f, 8, Fade(BLACK, 0.4f));
    DrawRectangleRoundedLinesEx((Rectangle){body.x + 3, body.y + 3, body.width - 6, body.height - 6}, 0.25f, 8, 3, frame);

    Rectangle inside = {body.x + 6, body.y + 6, body.width - 12, body.height - 12};
    bool show = plugged || percent > EMPTY || fmodf((float)GetTime(), 1) < 0.6f;
    if (show) DrawRectangleRec((Rectangle){inside.x, inside.y, fmaxf(3, inside.width * percent / 100), inside.height}, color);
    if (plugged) {   // a lightning bolt, with a dark edge to stand out on the colour
        static const char *const BOLT[] = {"....##", "...##.", "..##..", ".#####", "...##.", "..##..", ".##...", ".#...."};
        float px = 2, x0 = body.x + WIDTH / 2 - 7, y0 = body.y + HEIGHT / 2 - 8;
        for (int pass = 0; pass < 2; pass++)
            for (int r = 0; r < 8; r++)
                for (int c = 0; c < 6; c++) {
                    if (BOLT[r][c] != '#') continue;
                    float x = x0 + c * px, by = y0 + r * px, edge = pass ? 0 : 2;
                    DrawRectangleRec((Rectangle){x - edge, by - edge, px + 2 * edge, px + 2 * edge}, pass ? WHITE : (Color){20, 22, 56, 255});
                }
    }
    const char *text = TextFormat("%d%%", percent);
    DrawText(text, (int)(body.x - 10 - MeasureText(text, NUMBER)), (int)(y + (HEIGHT - NUMBER) / 2), NUMBER, percent <= LOW ? color : frame);
}
