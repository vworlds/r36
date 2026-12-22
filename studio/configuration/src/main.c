// Configuration: the console's settings. Airplane mode (every radio off, to save battery), Wi-Fi (scan, pick a
// network, type its password with the on-screen keyboard), and the two USB modes, each for one boot: USB link (SSH
// over a cable, `r36 --usb`) and USB disk mode (the card appears as a USB drive, to write a new image); the
// launcher's music; Keep logs;
// Restart and Turn off. Always the last entry in the launcher.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "net.h"
#include "r36.h"
#include "usbdisk.h"

static const Color BG = {18, 20, 30, 255}, ROW = {30, 32, 46, 255}, ROW_SEL = {48, 52, 72, 255},
                   GOLD_LINE = {255, 214, 90, 255}, INK = {236, 238, 246, 255}, DIM = {150, 155, 178, 255},
                   GOOD = {120, 220, 140, 255}, BAD = {255, 120, 110, 255}, OFF = {70, 74, 96, 255};

typedef enum Screen { MAIN, WIFI, USB } Screen;
static Screen screen = MAIN;
enum { ROW_AIRPLANE, ROW_WIFI, ROW_USB_LINK, ROW_USB_DISK, ROW_MUSIC, ROW_LOGS, ROW_RESTART, ROW_OFF, MAIN_ROWS };
static int armed = -1;            // ROW_RESTART or ROW_OFF after one A: a second A does it
static int mainSel;
static int usbMode;              // ROW_USB_LINK or ROW_USB_DISK: the USB screen asking to restart in that mode
static bool usbLinkNow;          // this boot is in USB link mode
static char logsFlag[256];       // its presence keeps the system log across boots (the image's r36-keep-logs)
static bool keepLogs, keepLogsAtBoot;
static char noMusicFlag[256];    // its presence turns the launcher's music off (launcher/src/main.c reads it)
static bool music;
static bool restarting;
static char bootmode[64];        // r36-bootmode's path ("" on the laptop)
static int wifiSel, wifiScroll;
static char password[128];
static int connecting = -1;      // the network being joined (its index when the job started)
static char connectingName[64];
static char message[160];
static Color messageColor;
static float messageFor;

#define WIFI_ROWS 7
#define HEADER_ROW -1

// The Wi-Fi list as drawn: the nearby networks, then a heading and the saved ones out of range. Returns the rows
// (a network's index, or HEADER_ROW).
static int ListRows(const Network *list, int count, int *rows) {
    int n = 0;
    for (int i = 0; i < count; i++) {
        if (!list[i].nearby && (i == 0 || list[i - 1].nearby)) rows[n++] = HEADER_ROW;
        rows[n++] = i;
    }
    return n;
}

static void Say(Color c, const char *text) {
    snprintf(message, sizeof message, "%s", text);
    messageColor = c;
    messageFor = 5;
}

static bool diskMode;   // the USB disk boot: only that screen (usbdisk.c)

static void Init(void) {
    R36SetPower(R36_POWER_LOW);
    if ((diskMode = UsbDiskMode())) {
        UsbDiskInit();
        return;
    }
    NetInit(GetApplicationDirectory());
    NetRefresh();
    // the system's copy, the one sudo allows (not a newer one in /storage/r36 from r36 console-install)
    snprintf(bootmode, sizeof bootmode, "/usr/lib/r36/bin/r36-bootmode");
    if (access(bootmode, X_OK) != 0) bootmode[0] = 0;
    // On the laptop the flags only live in the run folder, so the rows can be tried
    const char *run = getenv("R36_RUN");
    const char *settings = R36GetPlatform() == R36_PLATFORM_CONSOLE ? "/storage/r36" : run && *run ? run : "/tmp/r36";
    snprintf(logsFlag, sizeof logsFlag, "%s/keep-logs", settings);
    snprintf(noMusicFlag, sizeof noMusicFlag, "%s/no-launcher-music", settings);
    music = access(noMusicFlag, F_OK) != 0;
    keepLogs = keepLogsAtBoot = access(logsFlag, F_OK) == 0;
    FILE *f = fopen("/proc/device-tree/usb@ff300000/dr_mode", "r");   // "otg" only in the USB link boot
    char mode[8] = "";
    if (f) {
        if (!fgets(mode, sizeof mode, f)) mode[0] = 0;
        fclose(f);
    }
    usbLinkNow = strcmp(mode, "otg") == 0;
}

// Restarts the console in a USB mode (r36-bootmode, as root). Its first line is "ok" or "error<TAB>why".
static void RestartIn(const char *mode) {
    if (!bootmode[0]) {
        Say(DIM, "On the console, this restarts it in that mode.");
        return;
    }
    char line[256] = "";
    FILE *p = popen(TextFormat("sudo -n '%s' %s 2>&1", bootmode, mode), "r");
    if (p) {
        if (!fgets(line, sizeof line, p)) line[0] = 0;
        pclose(p);
    }
    line[strcspn(line, "\n")] = 0;
    if (strcmp(line, "ok") == 0) {
        restarting = true;
        Say(GOOD, strcmp(mode, "off") == 0 ? "Turning off..." : "Restarting...");
        messageFor = 1e9f;
    } else if (strncmp(line, "usage:", 6) == 0) {   // the card's helper predates this (restart, off)
        Say(BAD, strcmp(mode, "off") == 0 ? "This card's system is too old: hold the power button"
                                          : "This card's system is too old: turn it off and on");
    } else {
        const char *why = strchr(line, '\t');
        Say(BAD, why ? why + 1 : line[0] ? line : "could not restart");
    }
}

// --- updating

static void OpenWifi(void) {
    screen = WIFI;
    wifiSel = wifiScroll = 0;
    message[0] = 0;
    if (!NetGetStatus().offline) NetScan();
}

static void Join(const Network *n) {
    connecting = 1;
    snprintf(connectingName, sizeof connectingName, "%s", n->name);
    NetConnect(n, password);
    memset(password, 0, sizeof password);
    Say(DIM, TextFormat("Connecting to %s...", n->name));
    messageFor = 1e9f;   // until it finishes
}

static void JobFinished(NetJob done) {
    if (done == NET_CONNECT) {
        connecting = -1;
        if (NetError()[0]) Say(BAD, TextFormat("Could not connect: %s", NetError()));
        else Say(GOOD, TextFormat("Connected to %s", connectingName));
        NetScan();   // the list shows the new connection
    } else if (done == NET_FORGET) {
        if (NetError()[0]) Say(BAD, NetError());
        else Say(DIM, TextFormat("Forgot %s", connectingName));
        NetScan();
    } else if (done == NET_OFFLINE) {
        if (NetError()[0]) Say(BAD, NetError());
        else if (screen == WIFI && !NetGetStatus().offline) NetScan();
    } else if (NetError()[0]) {
        Say(BAD, NetError());
    }
}

// Settings are files that exist or not. Returns whether the file exists afterwards.
static bool SetFlag(const char *path, bool exists) {
    if (exists) {
        FILE *f = fopen(path, "w");
        if (f) fclose(f);
    } else {
        unlink(path);
    }
    return access(path, F_OK) == 0;
}

static void SetMusic(bool on) {   // the launcher reads it when it starts: on the way back from here
    music = !SetFlag(noMusicFlag, !on);
    if (music != on) Say(BAD, "Could not change the setting");
}

// The flag file is read at boot (r36-keep-logs), so a change counts from the next start
static void SetKeepLogs(bool on) {
    keepLogs = SetFlag(logsFlag, on);
    if (keepLogs != on) Say(BAD, "Could not change the setting");
    else Say(GOOD, keepLogs == keepLogsAtBoot ? "As it is now" : "From the next time the console starts");
}

static void UpdateMain(void) {
    if (restarting) return;
    int before = mainSel;
    if (R36ButtonPressed(R36_DOWN)) mainSel = (mainSel + 1) % MAIN_ROWS;
    if (R36ButtonPressed(R36_UP)) mainSel = (mainSel + MAIN_ROWS - 1) % MAIN_ROWS;
    if (mainSel != before && armed >= 0) {
        armed = -1;
        message[0] = 0;
    }
    if (R36ButtonPressed(R36_B)) R36Quit();   // back to the launcher
    if (!R36ButtonPressed(R36_A)) return;
    if (mainSel == ROW_RESTART || mainSel == ROW_OFF) {   // A twice, so a stray press does not do it
        if (armed == mainSel) {
            RestartIn(mainSel == ROW_OFF ? "off" : "restart");
        } else {
            armed = mainSel;
            Say(GOLD_LINE, mainSel == ROW_OFF ? "Press A again to turn the console off" : "Press A again to restart the console");
        }
    } else if (mainSel == ROW_AIRPLANE) {
        if (!NetBusy()) NetSetOffline(!NetGetStatus().offline);
    } else if (mainSel == ROW_WIFI) {
        OpenWifi();
    } else if (mainSel == ROW_MUSIC) {
        SetMusic(!music);
    } else if (mainSel == ROW_LOGS) {
        SetKeepLogs(!keepLogs);
    } else {
        screen = USB;
        usbMode = mainSel;
        message[0] = 0;
    }
}

static void UpdateUsb(void) {
    if (restarting) return;
    if (R36ButtonPressed(R36_B)) {
        screen = MAIN;
        message[0] = 0;
    } else if (R36ButtonPressed(R36_A)) {
        RestartIn(usbMode == ROW_USB_LINK ? "link" : "disk");
    }
}

static void UpdateWifi(void) {
    const Network *list;
    int count = NetGetNetworks(&list);
    NetStatus st = NetGetStatus();

    R36KeyboardState k = R36KeyboardResult();
    if (k == R36_KEYBOARD_DONE && wifiSel < count) Join(&list[wifiSel]);
    if (k == R36_KEYBOARD_CANCELLED) memset(password, 0, sizeof password);
    if (R36KeyboardIsOpen()) return;

    if (R36ButtonPressed(R36_B)) {
        screen = MAIN;
        message[0] = 0;
        return;
    }
    if (st.offline) {   // airplane mode: A turns it off
        if (R36ButtonPressed(R36_A) && !NetBusy()) NetSetOffline(false);
        return;
    }
    if (count > 0) {
        if (R36ButtonPressed(R36_DOWN)) wifiSel = (wifiSel + 1) % count;
        if (R36ButtonPressed(R36_UP)) wifiSel = (wifiSel + count - 1) % count;
        if (wifiSel >= count) wifiSel = count - 1;
        int rows[2 * 32 + 1], n = ListRows(list, count, rows), at = 0;   // scroll (in rows) to keep it in view
        for (int i = 0; i < n; i++) if (rows[i] == wifiSel) at = i;
        if (at > 0 && rows[at - 1] == HEADER_ROW) at--;   // with its heading
        if (at < wifiScroll) wifiScroll = at;
        for (int i = 0; i < n; i++) if (rows[i] == wifiSel) at = i;
        if (at >= wifiScroll + WIFI_ROWS) wifiScroll = at - WIFI_ROWS + 1;
    }
    if (R36ButtonPressed(R36_X) && !NetBusy()) NetScan();
    if (NetBusy() || count == 0) return;
    const Network *n = &list[wifiSel];
    bool connected = strcmp(n->state, "online") == 0 || strcmp(n->state, "ready") == 0;
    if (R36ButtonPressed(R36_A) && !n->nearby) Say(DIM, TextFormat("%s is not nearby", n->name));
    if (R36ButtonPressed(R36_A) && !connected && n->nearby) {
        if (n->secured && !n->saved) {   // the password, on the keyboard at the right of the list
            password[0] = 0;
            R36KeyboardOpen(password, sizeof password, R36_SCREEN_WIDTH - R36KeyboardWidth() - 28, 150, R36_KEYBOARD_PASSWORD);
        } else {
            password[0] = 0;
            Join(n);
        }
    }
    if (R36ButtonPressed(R36_Y) && n->saved) {
        snprintf(connectingName, sizeof connectingName, "%s", n->name);
        NetForget(n);
    }
}

static void Update(float dt) {
    if (diskMode) {
        UsbDiskUpdate(dt);
        return;
    }
    NetJob done = NetFinished();
    if (done != NET_NONE) JobFinished(done);
    if (messageFor < 1e8f && (messageFor -= dt) <= 0) message[0] = 0;
    if (screen == MAIN) UpdateMain();
    else if (screen == WIFI) UpdateWifi();
    else UpdateUsb();
}

// --- drawing

static void Spinner(float x, float y) {   // a turning ring of dots: something is happening
    float t = (float)GetTime() * 8;
    for (int i = 0; i < 8; i++) {
        float a = i * PI / 4;
        DrawCircleV((Vector2){x + cosf(a) * 10, y + sinf(a) * 10}, 3, Fade(INK, 0.2f + 0.8f * (float)((int)(t - i + 64) % 8 == 0)));
    }
}

static void Bars(float x, float y, int strength, bool lit) {   // signal: four bars, 0..100
    int on = strength >= 75 ? 4 : strength >= 50 ? 3 : strength >= 25 ? 2 : 1;
    for (int b = 0; b < 4; b++)
        DrawRectangle((int)x + b * 9, (int)y + 24 - (b + 1) * 6, 6, (b + 1) * 6, b < on && lit ? INK : OFF);
}

static void Lock(float x, float y, Color c) {   // a padlock
    DrawRing((Vector2){x + 8, y + 8}, 4, 7, 180, 360, 12, c);
    DrawRectangleRounded((Rectangle){x, y + 8, 16, 12}, 0.3f, 4, c);
}

static void Toggle(float x, float y, bool on) {   // a switch: ON green, OFF grey
    Rectangle r = {x, y, 76, 36};
    DrawRectangleRounded(r, 1, 12, on ? (Color){64, 168, 96, 255} : OFF);
    DrawCircleV((Vector2){on ? x + 58 : x + 18, y + 18}, 14, INK);
}

static void Header(const char *title, const char *sub) {
    DrawText(title, 60, 44, 32, INK);
    if (sub) DrawText(sub, 60, 92, R36FitText(sub, 16, 820), DIM);
    if (NetBusy()) Spinner(R36_SCREEN_WIDTH - 70, 60);
}

static void Footer(const char *hint) {
    DrawRectangle(0, R36_SCREEN_HEIGHT - 64, R36_SCREEN_WIDTH, 64, Fade(BLACK, 0.35f));
    R36DrawHint(hint, 40, R36_SCREEN_HEIGHT - 40, 16, INK);
    if (message[0]) DrawText(message, 60, R36_SCREEN_HEIGHT - 110, R36FitText(message, 16, R36_SCREEN_WIDTH - 100), messageColor);
}

static void DrawMain(void) {
    NetStatus st = NetGetStatus();
    Header("Configuration", NetSample() ? "Laptop: sample networks only" : NULL);
    const char *wifiState = !st.known ? "..." : st.offline ? "Off (airplane mode)" : st.connectedName[0] ? st.connectedName : "Not connected";
    static const char *titles[MAIN_ROWS] = {"Airplane mode", "Wi-Fi", "Connect to a computer", "Write a new card image",
                                            "Launcher music", "Keep logs", "Restart", "Turn off"};
    static const char *subs[MAIN_ROWS] = {"Wi-Fi off, to save battery", "Choose a network",
                                          "USB cable instead of Wi-Fi, for making games", "USB disk mode, to update the console",
                                          "A tune while you choose a game",
                                          "For finding problems; writes to the card more", "Start the console again",
                                          "Also: press the power button in any game"};
    for (int i = 0; i < MAIN_ROWS; i++) {
        Rectangle r = {60, 124 + i * 66.0f, R36_SCREEN_WIDTH - 120, 58};
        bool sel = i == mainSel;
        DrawRectangleRounded(r, 0.2f, 8, sel ? ROW_SEL : ROW);
        if (sel) DrawRectangleRoundedLinesEx(r, 0.2f, 8, 3, GOLD_LINE);
        DrawText(titles[i], (int)r.x + 28, (int)r.y + 8, 24, INK);
        DrawText(subs[i], (int)r.x + 28, (int)r.y + 36, 16, DIM);
        if (i == ROW_AIRPLANE || i == ROW_MUSIC || i == ROW_LOGS) {
            Toggle(r.x + r.width - 110, r.y + 11, i == ROW_AIRPLANE ? st.offline : i == ROW_MUSIC ? music : keepLogs);
            continue;
        }
        if (i == ROW_RESTART || i == ROW_OFF) continue;
        const char *state = i == ROW_WIFI ? wifiState : i == ROW_USB_LINK && usbLinkNow ? "On" : "";
        int w = MeasureText(state, 16);
        DrawText(state, (int)(r.x + r.width - 60 - w), (int)r.y + 21, 16,
                 (i == ROW_WIFI && st.connectedName[0] && !st.offline) || i == ROW_USB_LINK ? GOOD : DIM);
        R36DrawButtonGlyph(R36_RIGHT, r.x + r.width - 48, r.y + 15, 16);
    }
    Footer("{UP}{DOWN} choose  {A} change  {B} back to the menu");
}

static void DrawWifi(void) {
    NetStatus st = NetGetStatus();
    const Network *list;
    int count = NetGetNetworks(&list);
    char sub[96];
    snprintf(sub, sizeof sub, st.offline ? "Airplane mode is on" : st.connectedName[0] ? "Connected to %s" : "Not connected",
             st.connectedName);
    Header("Wi-Fi", sub);
    bool kb = R36KeyboardIsOpen();
    float listW = kb ? R36_SCREEN_WIDTH - R36KeyboardWidth() - 28 - 60 - 24 : R36_SCREEN_WIDTH - 120;

    if (st.offline) {
        DrawText("Wi-Fi is off.", 60, 170, 24, INK);
        R36DrawHint("{A} turn it on", 60, 220, 16, DIM);
        Footer("{A} turn Wi-Fi on  {B} back");
        return;
    }
    if (count == 0) {
        DrawText(NetBusy() ? "Looking for networks..." : "No networks found.", 60, 170, 16, DIM);
    }
    int rows[2 * 32 + 1], rowCount = ListRows(list, count, rows);
    for (int i = 0; i < WIFI_ROWS && wifiScroll + i < rowCount; i++) {
        int idx = rows[wifiScroll + i];
        if (idx == HEADER_ROW) {
            DrawText("Saved, not nearby", 64, (int)(140 + i * 62.0f) + 26, 16, DIM);
            continue;
        }
        const Network *n = &list[idx];
        Rectangle r = {60, 140 + i * 62.0f, listW, 54};
        bool sel = idx == wifiSel;
        bool connected = strcmp(n->state, "online") == 0 || strcmp(n->state, "ready") == 0;
        DrawRectangleRounded(r, 0.25f, 8, sel ? ROW_SEL : ROW);
        if (sel) DrawRectangleRoundedLinesEx(r, 0.25f, 8, 3, GOLD_LINE);
        float right = r.x + r.width - 52;
        if (n->nearby) Bars(right, r.y + 13, n->strength, true);
        if (n->secured) Lock(right - 34, r.y + 15, DIM);
        const char *tag = connected ? "connected" : n->saved ? "saved" : "";
        int tagW = tag[0] ? MeasureText(tag, 16) + 16 : 0;
        if (tag[0]) DrawText(tag, (int)(right - 40 - tagW), (int)r.y + 19, 16, connected ? GOOD : DIM);
        DrawText(n->name, (int)r.x + 20, (int)r.y + 19, R36FitText(n->name, 16, (int)(right - 60 - tagW - r.x - 20)), n->nearby ? INK : DIM);
    }
    if (wifiScroll > 0) R36DrawButtonGlyph(R36_UP, 60 + listW / 2 - 10, 112, 8);
    if (wifiScroll + WIFI_ROWS < rowCount) R36DrawButtonGlyph(R36_DOWN, 60 + listW / 2 - 10, 140 + WIFI_ROWS * 62 - 2, 8);
    Footer(kb ? "" : "{A} connect  {X} look again  {Y} forget  {B} back");
}

static void DrawUsb(void) {
    bool link = usbMode == ROW_USB_LINK;
    Header(link ? "Connect to a computer" : "Write a new card image", link ? "USB link" : "USB disk mode");
    static const char *linkText[] = {
        "The console restarts with its OTG port as a USB link:",
        "the USB-C port a keyboard goes in, not the charging one.",
        "",
        "1. Press A.",
        "2. Connect the computer to that port.",
        "3. On the computer: r36 --usb push (or ssh, logs...)",
        "",
        "Wi-Fi keeps working. The next restart is a normal one.",
    };
    static const char *diskText[] = {
        "The console restarts as a USB drive: the computer sees",
        "its whole card, and can write a new image to it.",
        "",
        "1. Press A, and connect the computer to the OTG port",
        "   (the USB-C port a keyboard goes in).",
        "2. On the computer: r36 flash",
        "3. Hold the power button to turn the console off,",
        "   then turn it on.",
        "",
        "Turning it off without writing anything is fine too.",
    };
    const char **text = link ? linkText : diskText;
    int lines = link ? 8 : 10;
    for (int i = 0; i < lines; i++) DrawText(text[i], 60, 160 + i * 36, 16, i == 0 ? INK : DIM);
    if (link && usbLinkNow) DrawText("USB link is on now.", 60, 160 + lines * 36 + 12, 16, GOOD);
    Footer(restarting ? "" : "{A} restart now  {B} back");
}

static void Draw(void) {
    if (diskMode) {
        UsbDiskDraw();
        return;
    }
    ClearBackground(BG);
    if (screen == MAIN) DrawMain();
    else if (screen == WIFI) DrawWifi();
    else DrawUsb();
}

int main(void) { return R36Run((R36Game){.title = "Configuration", .init = Init, .update = Update, .draw = Draw}); }
