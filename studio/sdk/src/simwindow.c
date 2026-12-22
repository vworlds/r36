// simwindow.c - where the simulator's window opens on the laptop. Several run at once, each with a name (R36_SIM, from
// `r36 run --sim=<name>`; none: the unnamed one).
//
// Each name has its own place, saved when a person moves or resizes the window (~/.config/r36/window, window.<name>:
// "x y width height"). last-window is the place of the one moved last, whichever it was: names without a place open
// there. If a running simulator is in the way, the window opens beside it, on the same monitor if there is room.
// R36_APP=1 is for a tool that a person opened (`r36 characters`): it takes the keyboard, as any program does.
// Running windows are listed in /tmp/r36-windows-<user id>/<process id>.
#include "r36_internal.h"

#if defined(R36_TARGET_DESKTOP)
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

enum { GAP = 16, TITLE_BAR = 40, MAX_MONITORS = 8, MAX_OTHERS = 32 };

void R36InternalNoFocus(unsigned long window);   // simwindow_x11.c

// ------------------------------------------------------------------------------------------------ choosing a place

static bool Hits(Rectangle a, Rectangle b) {
    return a.x < b.x + b.width && b.x < a.x + a.width && a.y < b.y + b.height && b.y < a.y + a.height;
}

static bool Free(Rectangle r, const Rectangle *others, int count) {
    for (int i = 0; i < count; i++)
        if (Hits(r, others[i])) return false;
    return true;
}

// The monitor with the middle of the title bar (so the window can always be grabbed and moved), or -1
static int MonitorOf(Rectangle r, const Rectangle *monitors, int count) {
    Vector2 grab = {r.x + r.width / 2, r.y + 10};
    for (int i = 0; i < count; i++)
        if (CheckCollisionPointRec(grab, monitors[i])) return i;
    return -1;
}

// `want`, or the nearest free place beside the others: to the right first, on the same monitor first. With no room
// anywhere, a bit down and to the right of `want`.
Rectangle R36InternalPlaceWindow(Rectangle want, const Rectangle *monitors, int monitorCount, const Rectangle *others, int count) {
    int home = MonitorOf(want, monitors, monitorCount);
    if (monitorCount == 0 || (home >= 0 && Free(want, others, count))) return want;
    for (int n = 0; n < monitorCount; n++) {
        int at = home < 0 ? n : n == 0 ? home : n <= home ? n - 1 : n;   // home first, then the rest
        Rectangle m = monitors[at], r = want, best = {0};
        float bestScore = 1e9f;
        if (at != home) r.x = m.x + GAP, r.y = m.y + TITLE_BAR;
        r.y = fmaxf(m.y, fminf(r.y, m.y + m.height - r.height - TITLE_BAR));
        for (int i = -1; i < 2 * count; i++) {   // -1: in place; then right and left of each of the others
            Rectangle c = r;
            if (i >= 0) c.x = i % 2 == 0 ? others[i / 2].x + others[i / 2].width + GAP : others[i / 2].x - r.width - GAP;
            if (c.x < m.x || c.x + c.width > m.x + m.width || !Free(c, others, count)) continue;
            float score = c.x >= r.x ? c.x - r.x : 1e6f + r.x - c.x;
            if (score < bestScore) bestScore = score, best = c;
        }
        if (bestScore < 1e9f) return best;
    }
    if (home < 0) want.x = monitors[0].x + GAP, want.y = monitors[0].y + TITLE_BAR;
    for (int i = 0; i < count; i++)
        if (fabsf(want.x - others[i].x) < 8 && fabsf(want.y - others[i].y) < 8) want.x += 40, want.y += 40, i = -1;
    return want;
}

// ------------------------------------------------------------------------------------------------ files

static bool ReadPlace(const char *path, Rectangle *r) {
    FILE *f = fopen(path, "r");
    if (!f) return false;
    int n = fscanf(f, "%f %f %f %f", &r->x, &r->y, &r->width, &r->height);
    fclose(f);
    return n == 4 && r->width >= 100 && r->height >= 100;
}

static void WritePlace(const char *path, Rectangle r) {
    char tmp[340];
    snprintf(tmp, sizeof tmp, "%s.%d", path, (int)getpid());
    FILE *f = fopen(tmp, "w");
    if (!f) return;
    fprintf(f, "%d %d %d %d\n", (int)r.x, (int)r.y, (int)r.width, (int)r.height);
    fclose(f);
    rename(tmp, path);
}

static bool IsApp(void) { return getenv("R36_APP") != NULL; }

static const char *SimName(void) {
    const char *name = getenv("R36_SIM");
    return name && *name && !strchr(name, '/') ? name : NULL;
}

// ~/.config/r36/<file>; makes the folder
static bool ConfigFile(char *path, size_t size, const char *file) {
    const char *config = getenv("XDG_CONFIG_HOME"), *home = getenv("HOME");
    char dir[256];
    if (config && *config) snprintf(dir, sizeof dir, "%s", config);
    else if (home && *home) snprintf(dir, sizeof dir, "%s/.config", home);
    else return false;
    mkdir(dir, 0755);
    snprintf(path, size, "%s/r36", dir);
    mkdir(path, 0755);
    snprintf(path, size, "%s/r36/%s", dir, file);
    return true;
}

static bool OwnFile(char *path, size_t size) {
    const char *name = SimName();
    return ConfigFile(path, size, name ? TextFormat("window.%s", name) : "window");
}

static void RunningFile(char *path, size_t size, const char *file) {
    snprintf(path, size, "/tmp/r36-windows-%d", (int)getuid());
    mkdir(path, 0700);
    snprintf(path, size, "/tmp/r36-windows-%d/%s", (int)getuid(), file);
}

static void WriteRunning(Rectangle r) {
    char path[300];
    RunningFile(path, sizeof path, TextFormat("%d", (int)getpid()));
    WritePlace(path, r);
}

static int ReadRunning(Rectangle *out, int max) {   // the other simulators' windows
    char path[300];
    RunningFile(path, sizeof path, "");
    DIR *d = opendir(path);
    if (!d) return 0;
    struct dirent *e;
    int count = 0;
    while (count < max && (e = readdir(d))) {
        char *end;
        long pid = strtol(e->d_name, &end, 10);
        if (pid <= 0 || *end || pid == getpid()) continue;
        RunningFile(path, sizeof path, e->d_name);
        if (kill((pid_t)pid, 0) != 0 && errno == ESRCH) unlink(path);   // it crashed or was killed
        else if (ReadPlace(path, &out[count])) count++;
    }
    closedir(d);
    return count;
}

// ------------------------------------------------------------------------------------------------ the window

static Rectangle place;      // where it is: as asked for, without the desktop's shift
static Vector2 shift;        // how far the desktop moves a window from where it is asked to be (its title bar)
static bool measured;

void R36InternalSimWindowOpen(const char *title) {   // while the window is hidden: puts it in its place and shows it
    if (SimName() && !IsApp()) SetWindowTitle(TextFormat("%s [%s]", title, SimName()));
    place = (Rectangle){0, 0, (float)GetScreenWidth(), (float)GetScreenHeight()};
    Rectangle monitors[MAX_MONITORS], others[MAX_OTHERS], saved;
    int monitorCount = GetMonitorCount();
    if (monitorCount > MAX_MONITORS) monitorCount = MAX_MONITORS;
    for (int i = 0; i < monitorCount; i++) {
        Vector2 at = GetMonitorPosition(i);
        monitors[i] = (Rectangle){at.x, at.y, (float)GetMonitorWidth(i), (float)GetMonitorHeight(i)};
    }
    char own[300] = "", last[300] = "", first[300] = "", lock[300];
    OwnFile(own, sizeof own);
    ConfigFile(last, sizeof last, "last-window");
    ConfigFile(first, sizeof first, "window");
    bool known = false;   // a place on a monitor that is connected
    const char *files[] = {own, last, first};
    for (int i = 0; i < 3 && !known; i++)
        if (ReadPlace(files[i], &saved) && MonitorOf(saved, monitors, monitorCount) >= 0) {
            if (!R36InternalSkinEnabled() && !(IsApp() && i == 0)) saved.width = place.width, saved.height = place.height;   // (the game's screen alone)
            place = saved;
            known = true;
        }
    if (!known && monitorCount > 0) {
        place.x = monitors[0].x + (monitors[0].width - place.width) / 2;
        place.y = monitors[0].y + TITLE_BAR;
    }
    int m = MonitorOf(place, monitors, monitorCount);
    if (m >= 0) {   // not bigger than its monitor
        float k = fminf(1, fminf(monitors[m].width / place.width, monitors[m].height / place.height));
        place.width = floorf(place.width * k);
        place.height = floorf(place.height * k);
    }
    // one at a time, so two that start together do not choose the same place
    RunningFile(lock, sizeof lock, "lock");
    int f = open(lock, O_CREAT | O_RDWR | O_CLOEXEC, 0600);
    if (f >= 0) flock(f, LOCK_EX);
    place = R36InternalPlaceWindow(place, monitors, monitorCount, others, ReadRunning(others, MAX_OTHERS));
    WriteRunning(place);
    if (f >= 0) close(f);

    SetWindowSize((int)place.width, (int)place.height);
    SetWindowPosition((int)place.x, (int)place.y);
    if (!IsApp()) R36InternalNoFocus(*(unsigned long *)GetWindowHandle());
    ClearWindowState(FLAG_WINDOW_HIDDEN);
}

void R36InternalSimWindowFrame(long frame) {   // saves the place when a person moved or resized the window
    if (frame < 60 || frame % 30 != 0 || IsWindowMinimized() || IsWindowFullscreen()) return;
    Vector2 at = GetWindowPosition();
    if (!measured) {   // a second after it opened
        measured = true;
        Vector2 s = {at.x - place.x, at.y - place.y};
        if (fabsf(s.x) < 64 && fabsf(s.y) < 64) shift = s;
    }
    Rectangle now = {at.x - shift.x, at.y - shift.y, (float)GetScreenWidth(), (float)GetScreenHeight()};
    if (fabsf(now.x - place.x) < 2 && fabsf(now.y - place.y) < 2 && fabsf(now.width - place.width) < 2 &&
        fabsf(now.height - place.height) < 2)
        return;
    place = now;
    WriteRunning(place);
    if (!R36InternalSkinEnabled() && !IsApp()) return;
    char path[300];
    if (OwnFile(path, sizeof path)) WritePlace(path, place);
    if (!IsApp() && ConfigFile(path, sizeof path, "last-window")) WritePlace(path, place);
}

void R36InternalSimWindowClose(void) {
    R36InternalSimWindowFrame(60);   // moved in the last moments
    char path[300];
    RunningFile(path, sizeof path, TextFormat("%d", (int)getpid()));
    unlink(path);
}
#endif
