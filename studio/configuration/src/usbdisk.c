// usbdisk.c - Configuration's screen in USB disk mode (the boot with r36.usb=disk, chosen in Configuration > Write a new card
// image). The console's whole card is a USB drive for the computer on the OTG port (r36-usb-link, linux/stage.sh,
// which also starts Configuration in that boot); this shows that, how much the computer has written so far (from the
// card's block statistics), and lets A restart the console when it is done. Restarting is r36-usb-link's job: this
// writes $R36_RUN/usbdisk.restart and quits.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "r36.h"
#include "usbdisk.h"

static const Color BG = {18, 20, 30, 255}, PANEL = {30, 32, 46, 255}, INK = {236, 238, 246, 255},
                   DIM = {150, 155, 178, 255}, GOOD = {120, 220, 140, 255}, AMBER = {255, 214, 90, 255},
                   DRIVE = {90, 160, 255, 255};

static char statPath[128];
static double baseRead, baseWritten;   // MB, when the app started
static double readMB, writtenMB, lastChange;
static bool confirming, restarting;

static bool ReadStat(double *readOut, double *writtenOut) {   // /sys/block/<card>/stat: sectors read (3rd), written (7th)
    FILE *f = fopen(statPath, "r");
    if (!f) return false;
    unsigned long long v[7] = {0};
    int n = fscanf(f, "%llu %llu %llu %llu %llu %llu %llu", &v[0], &v[1], &v[2], &v[3], &v[4], &v[5], &v[6]);
    fclose(f);
    if (n != 7) return false;
    *readOut = v[2] * 512.0 / 1e6;
    *writtenOut = v[6] * 512.0 / 1e6;
    return true;
}

bool UsbDiskMode(void) {
    FILE *f = fopen("/proc/cmdline", "r");
    char line[1024] = "";
    if (f) {
        if (!fgets(line, sizeof line, f)) line[0] = 0;
        fclose(f);
    }
    return strstr(line, "r36.usb=disk") != NULL || getenv("R36_USB_DISK") != NULL;   // the variable: to try it on the laptop
}

void UsbDiskInit(void) {
    const char *card = getenv("R36_CARD");
    snprintf(statPath, sizeof statPath, "/sys/block/%s/stat", card && card[0] ? card : "mmcblk1");
    ReadStat(&baseRead, &baseWritten);
}

void UsbDiskUpdate(float dt) {
    (void)dt;
    double r, w;
    if (ReadStat(&r, &w)) {
        if (r - baseRead != readMB || w - baseWritten != writtenMB) lastChange = GetTime();
        readMB = r - baseRead;
        writtenMB = w - baseWritten;
    }
    if (restarting) return;
    if (!confirming) {
        if (R36ButtonPressed(R36_A)) confirming = true;
    } else if (R36ButtonPressed(R36_B)) {
        confirming = false;
    } else if (R36ButtonPressed(R36_A)) {
        const char *run = getenv("R36_RUN");
        FILE *f = fopen(TextFormat("%s/usbdisk.restart", run && run[0] ? run : "/tmp/r36"), "w");
        if (f) fclose(f);
        restarting = true;
        R36Quit();
    }
}

static void Picture(float cx, float cy) {   // a USB stick plugged into a laptop
    // laptop
    DrawRectangleRounded((Rectangle){cx - 150, cy - 110, 300, 190}, 0.06f, 8, PANEL);
    DrawRectangleRoundedLinesEx((Rectangle){cx - 150, cy - 110, 300, 190}, 0.06f, 8, 4, DIM);
    DrawRectangle((int)cx - 132, (int)cy - 92, 264, 154, (Color){24, 40, 70, 255});
    DrawRectangleRounded((Rectangle){cx - 190, cy + 80, 380, 22}, 0.5f, 8, DIM);
    // the card, as a drive on the laptop's screen
    DrawRectangleRounded((Rectangle){cx - 40, cy - 70, 80, 104}, 0.12f, 6, DRIVE);
    DrawRectangle((int)cx - 24, (int)cy - 58, 48, 30, (Color){200, 220, 255, 255});
    for (int i = 0; i < 4; i++) DrawRectangle((int)cx - 26 + i * 15, (int)cy + 14, 8, 14, (Color){200, 220, 255, 255});
    // the cable to the console
    DrawRectangle((int)cx + 190, (int)cy + 70, 120, 8, DIM);
    DrawRectangleRounded((Rectangle){cx + 300, cy + 56, 40, 36}, 0.3f, 6, INK);
}

void UsbDiskDraw(void) {
    ClearBackground(BG);
    DrawText("USB disk mode", 60, 44, 32, INK);
    DrawText("The computer sees this console's card as a USB drive.", 60, 96, 16, DIM);
    Picture(R36_SCREEN_WIDTH / 2.0f - 60, 300);

    const char *lines[] = {
        "1. Connect the computer to the OTG port",
        "   (the USB-C port a keyboard goes in).",
        "2. On the computer: r36 flash",
        "3. When it has finished, restart the console.",
    };
    for (int i = 0; i < 4; i++) DrawText(lines[i], 60, 440 + i * 32, 16, INK);

    bool busy = GetTime() - lastChange < 2.0;
    const char *activity = writtenMB >= 1 ? TextFormat("Written: %.0f MB%s", writtenMB, busy ? "  (writing...)" : "")
                         : readMB >= 1    ? TextFormat("Read by the computer: %.0f MB%s", readMB, busy ? "  (reading...)" : "")
                                          : "Nothing written yet";
    DrawText(activity, 60, 590, 16, busy ? AMBER : writtenMB >= 1 ? GOOD : DIM);

    DrawRectangle(0, R36_SCREEN_HEIGHT - 64, R36_SCREEN_WIDTH, 64, Fade(BLACK, 0.35f));
    if (restarting) DrawText("Restarting...", 40, R36_SCREEN_HEIGHT - 40, 16, INK);
    else if (confirming)
        R36DrawHint(busy ? "Still writing! {A} restart anyway  {B} wait" : "Restart now?  {A} yes  {B} no", 40,
                    R36_SCREEN_HEIGHT - 40, 16, busy ? AMBER : INK);
    else R36DrawHint("{A} restart the console", 40, R36_SCREEN_HEIGHT - 40, 16, INK);
}

