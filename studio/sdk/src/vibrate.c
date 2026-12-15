// vibrate.c - the R36's vibration motor, and what stands in for it elsewhere.
//
// Console: the gamepad driver offers Linux force feedback (a rumble effect) on its input device, which the dev user
// can open. The motor is simply on or off. Browser: phones vibrate (navigator.vibrate) and so do gamepads with
// rumble. Laptop and browser: the drawn console shakes (skin.c reads R36InternalVibrating()).
#include "r36_internal.h"

#if defined(R36_TARGET_CONSOLE)
#include <dirent.h>
#include <fcntl.h>
#include <linux/input.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>
#endif
#if defined(R36_TARGET_WEB)
#include <emscripten/emscripten.h>
#endif

static double until;     // GetTime() when the current vibration ends
static long count;       // how many times R36Vibrate started one (shown in the status file)

#if defined(R36_TARGET_CONSOLE)
static int fd = -2;      // -2: not looked for yet, -1: no device with rumble
static int effectId = -1;

static int OpenRumble(void) {
    DIR *d = opendir("/dev/input");
    if (!d) return -1;
    struct dirent *e;
    int found = -1;
    while (found < 0 && (e = readdir(d))) {
        if (strncmp(e->d_name, "event", 5) != 0) continue;
        char path[300];
        snprintf(path, sizeof path, "/dev/input/%s", e->d_name);
        int f = open(path, O_RDWR | O_NONBLOCK | O_CLOEXEC);
        if (f < 0) continue;
        unsigned long ff[(FF_MAX / (8 * sizeof(long))) + 1] = {0};
        int bits = 8 * sizeof(long);
        if (ioctl(f, EVIOCGBIT(EV_FF, sizeof ff), ff) >= 0 && ((ff[FF_RUMBLE / bits] >> (FF_RUMBLE % bits)) & 1)) {
            found = f;
            R36Log("vibration: %s", path);
        } else {
            close(f);
        }
    }
    closedir(d);
    if (found < 0) R36Log("vibration: no gamepad with a motor found");
    return found;
}

static void Play(int ms) {
    if (fd == -2) fd = OpenRumble();
    if (fd < 0) return;
    if (ms > 0) {
        struct ff_effect fx = {0};
        fx.type = FF_RUMBLE;
        fx.id = (short)effectId;   // -1 the first time: the driver gives it an id, later calls update it
        fx.replay.length = (unsigned short)ms;
        fx.u.rumble.strong_magnitude = 0xFFFF;
        fx.u.rumble.weak_magnitude = 0xFFFF;
        if (ioctl(fd, EVIOCSFF, &fx) < 0) return;
        effectId = fx.id;
    }
    if (effectId < 0) return;
    struct input_event ev = {0};
    ev.type = EV_FF;
    ev.code = (unsigned short)effectId;
    ev.value = ms > 0 ? 1 : 0;
    if (write(fd, &ev, sizeof ev) < 0) R36Log("vibration: could not start the motor");
}
#endif

void R36Vibrate(float seconds) {
    if (seconds > 5) seconds = 5;
    if (seconds < 0) seconds = 0;
    int ms = (int)(seconds * 1000);
    until = ms > 0 ? GetTime() + seconds : 0;
    if (ms > 0) count++;
#if defined(R36_TARGET_CONSOLE)
    Play(ms);
#elif defined(R36_TARGET_WEB)
    EM_ASM({
        var ms = $0;
        try { if (navigator.vibrate) navigator.vibrate(ms); } catch (e) {}
        try {
            var pads = navigator.getGamepads ? navigator.getGamepads() : [];
            for (var i = 0; i < pads.length; i++) {
                var a = pads[i] && pads[i].vibrationActuator;
                if (a && a.playEffect) a.playEffect('dual-rumble', {duration: ms, strongMagnitude: 1, weakMagnitude: 1});
                else if (a && a.reset && ms == 0) a.reset();
            }
        } catch (e) {}
    }, ms);
#endif
}

bool R36InternalVibrating(void) { return until > 0 && GetTime() < until; }
long R36InternalVibrationCount(void) { return count; }

void R36VibrateClose(void) {
#if defined(R36_TARGET_CONSOLE)
    if (fd >= 0) {
        if (R36InternalVibrating()) Play(0);
        if (effectId >= 0) ioctl(fd, EVIOCRMFF, effectId);
        close(fd);
        fd = -2;
        effectId = -1;
    }
#endif
}
