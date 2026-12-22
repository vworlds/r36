// power.c - how fast the console's CPU must run at least (R36SetPower).
//
// The kernel lowers the CPU's clock when it is not fully busy. A 60 fps game waits for the screen part of every frame,
// so it never looks fully busy: the clock falls to 408 MHz and frames come late. A lowest speed (scaling_min_freq,
// one for the four cores) prevents that. The kernel still goes above it when there is work, and below it when the chip
// is too hot. The console's r36-session.service lets the dev user write that file, and r36-session (console/r36-power)
// sets it before every program and after it, however it ends.
#include "r36_internal.h"

#if defined(R36_TARGET_CONSOLE)
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

// (the same speeds as console/r36-power)
static const char *const KHZ[] = {[R36_POWER_LOW] = "408000", [R36_POWER_NORMAL] = "1008000", [R36_POWER_HIGH] = "1512000"};

static void Apply(R36Power power) {
    int f = open("/sys/devices/system/cpu/cpufreq/policy0/scaling_min_freq", O_WRONLY | O_CLOEXEC);
    ssize_t n = f < 0 ? -1 : write(f, KHZ[power], strlen(KHZ[power]));
    static bool logged;
    if (n < 0 && !logged) {
        R36Log("power: cannot set the CPU's speed (%s): run `r36 console-setup` once", strerror(errno));
        logged = true;
    }
    if (f >= 0) close(f);
}
#else
static void Apply(R36Power power) { (void)power; }
#endif

static R36Power current = R36_POWER_NORMAL;   // what r36-session starts games with

void R36SetPower(R36Power power) {
    if ((int)power < R36_POWER_LOW || (int)power > R36_POWER_HIGH || power == current) return;
    current = power;
    Apply(power);
}

const char *R36InternalPowerName(void) {
    static const char *const NAMES[] = {"low", "normal", "high"};
    return NAMES[current];
}
