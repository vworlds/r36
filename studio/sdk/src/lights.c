// lights.c - the light rings around the R36's sticks.
//
// Hardware: 8 WS2812 RGB LEDs on SPI (/dev/spidev1.0). Both rings take the same data line, so each of the 8
// positions shows on both sticks. Position 0 is at about 8 o'clock, then clockwise, 45 degrees apart. At 8 MHz one
// SPI byte lasts 1 us, one WS2812 bit: 0xFC sends a 1, 0xC0 a 0; colours go green, red, blue, most significant bit
// first (as the vendor's ws2812 program sends them). The image's udev rule lets the dev user write the device.
//
// Every frame (R36InternalLightsUpdate, from R36Run's loop) the shown colours are worked out: the game's own
// colours or its effect, a flash on top, the brightness. The console gets them only when they changed. The skin
// (laptop, browser) draws R36InternalStickLights(). No threads: effects are computed from the time each frame.
#include "r36_internal.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#if defined(R36_TARGET_CONSOLE)
#include <fcntl.h>
#include <linux/spi/spidev.h>
#include <sys/ioctl.h>
#include <unistd.h>
#endif

static Color own[R36_STICK_LIGHTS];         // set with R36SetStickLight(s)
static R36LightEffect effect = R36_LIGHTS_OFF;
static Color effectColor;
static float effectSpeed = 1;
static double effectStart;
static Color flashColor;
static float flashSeconds;                  // one flash (on, then off for as long)
static int flashTimes;
static double flashStart = -1;
static float brightness = 1;
static Color shown[R36_STICK_LIGHTS];       // what the rings show now (before gamma)
static bool used;                           // the game used the lights: turn them off at the end
static bool effectPending, flashPending;    // started since the last update: they begin at the next one

static float Clamp01(float v) { return v < 0 ? 0 : v > 1 ? 1 : v; }

// Dimmer by k; the alpha is kept (it is a brightness too: Fade(RED, 0.3f) is red at 30%, applied at the end).
static Color Scale(Color c, float k) {
    k = Clamp01(k);
    return (Color){(unsigned char)(c.r * k + 0.5f), (unsigned char)(c.g * k + 0.5f), (unsigned char)(c.b * k + 0.5f), c.a};
}

void R36SetStickLight(int index, Color color) {
    if (index < 0 || index >= R36_STICK_LIGHTS) return;
    if (effect != R36_LIGHTS_OFF) {   // the game takes over: the effect's look stays as the starting point
        memcpy(own, shown, sizeof own);
        effect = R36_LIGHTS_OFF;
    }
    own[index] = color;
    used = true;
}

void R36SetStickLights(const Color colors[R36_STICK_LIGHTS]) {
    effect = R36_LIGHTS_OFF;
    memcpy(own, colors, sizeof own);
    used = true;
}

void R36SetAllStickLights(Color color) {
    effect = R36_LIGHTS_OFF;
    for (int i = 0; i < R36_STICK_LIGHTS; i++) own[i] = color;
    used = true;
}

// The screen angle of light i, in degrees: 0 is right (3 o'clock), clockwise (y points down), light 0 at 8 o'clock.
static float LightAngle(int i) { return 150.0f + 45.0f * i; }

void R36PointStickLights(Vector2 direction, Color color) {
    effect = R36_LIGHTS_OFF;
    used = true;
    float len = sqrtf(direction.x * direction.x + direction.y * direction.y);
    for (int i = 0; i < R36_STICK_LIGHTS; i++) {
        if (len < 1e-4f) {
            own[i] = BLACK;
            continue;
        }
        float a = LightAngle(i) * DEG2RAD;
        float facing = (cosf(a) * direction.x + sinf(a) * direction.y) / len;   // 1: straight that way
        own[i] = Scale(color, facing > 0 ? powf(facing, 3) : 0);
    }
}

void R36StickLightsOff(void) {
    effect = R36_LIGHTS_OFF;
    memset(own, 0, sizeof own);
    flashStart = -1;
    flashPending = false;
}

void R36StickLightEffect(R36LightEffect fx, Color color, float speed) {
    if (fx != effect || memcmp(&color, &effectColor, sizeof color) != 0) effectPending = true;
    effect = fx;
    effectColor = color;
    effectSpeed = speed > 0 ? speed : 1;
    if (fx == R36_LIGHTS_OFF) memset(own, 0, sizeof own);
    used = true;
}

void R36FlashStickLights(Color color, float seconds, int times) {
    flashColor = color;
    flashSeconds = seconds > 0 ? seconds : 0.1f;
    flashTimes = times > 0 ? times : 1;
    flashPending = true;
    used = true;
}

void R36SetStickLightBrightness(float b) { brightness = Clamp01(b); }

// The colours at time t (seconds), before the brightness. Effects repeat `speed` times a second.
static void Compose(double t, Color out[R36_STICK_LIGHTS]) {
    float e = (float)(t - effectStart) * effectSpeed;   // turns (spins) or cycles (breathe, blink)
    float turn = e - floorf(e);
    for (int i = 0; i < R36_STICK_LIGHTS; i++) {
        float pos = (float)i / R36_STICK_LIGHTS;          // 0..1 around the ring, clockwise
        switch (effect) {
        case R36_LIGHTS_OFF: out[i] = own[i]; break;
        case R36_LIGHTS_SOLID: out[i] = effectColor; break;
        case R36_LIGHTS_SPIN: {   // a bright light going round clockwise, with a fading tail
            float behind = turn - pos;
            behind -= floorf(behind);                     // 0: the head is here, up to 1: a full turn behind
            out[i] = Scale(effectColor, powf(1 - behind, 3));
            break;
        }
        case R36_LIGHTS_BREATHE: out[i] = Scale(effectColor, 0.08f + 0.92f * (0.5f - 0.5f * cosf(turn * 2 * PI))); break;
        case R36_LIGHTS_RAINBOW: out[i] = ColorFromHSV(fmodf((pos - turn + 1) * 360, 360), 1, 1); break;
        case R36_LIGHTS_BLINK: out[i] = turn < 0.5f ? effectColor : BLACK; break;
        }
    }
    if (flashStart >= 0) {
        double since = t - flashStart;
        if (since >= 2.0 * flashSeconds * flashTimes) {
            flashStart = -1;
        } else if (fmod(since, 2.0 * flashSeconds) < flashSeconds) {
            for (int i = 0; i < R36_STICK_LIGHTS; i++) out[i] = flashColor;
        }
    }
}

#if defined(R36_TARGET_CONSOLE)
static int spi = -2;   // -2: not opened yet, -1: not available
static unsigned char sent[R36_STICK_LIGHTS * 3];
static bool sentOnce;

static void Send(const Color c[R36_STICK_LIGHTS]) {
    if (spi == -2) {
        spi = open("/dev/spidev1.0", O_WRONLY | O_CLOEXEC);
        unsigned char mode = 0, bits = 8;
        unsigned speed = 8000000;
        if (spi < 0 || ioctl(spi, SPI_IOC_WR_MODE, &mode) < 0 || ioctl(spi, SPI_IOC_WR_BITS_PER_WORD, &bits) < 0 ||
            ioctl(spi, SPI_IOC_WR_MAX_SPEED_HZ, &speed) < 0) {
            R36Log("stick lights: cannot use /dev/spidev1.0 (the image's udev rule gives the dev user access)");
            if (spi >= 0) close(spi);
            spi = -1;
        }
    }
    if (spi < 0) return;
    unsigned char grb[R36_STICK_LIGHTS * 3];
    for (int i = 0; i < R36_STICK_LIGHTS; i++) {
        grb[i * 3] = R36InternalLightGamma(c[i].g);
        grb[i * 3 + 1] = R36InternalLightGamma(c[i].r);
        grb[i * 3 + 2] = R36InternalLightGamma(c[i].b);
    }
    if (sentOnce && memcmp(grb, sent, sizeof grb) == 0) return;
    unsigned char bytes[sizeof grb * 8];
    for (size_t k = 0; k < sizeof grb; k++)
        for (int b = 0; b < 8; b++) bytes[k * 8 + b] = (grb[k] >> (7 - b)) & 1 ? 0xFC : 0xC0;
    if (write(spi, bytes, sizeof bytes) != (ssize_t)sizeof bytes) return;   // (the line idles low: the LEDs latch)
    memcpy(sent, grb, sizeof sent);
    sentOnce = true;
}
#endif

// LEDs look far brighter than linear at low values: 50% should look like half. A 2.2 gamma, keeping any colour
// that is on visibly on (at least 1).
unsigned char R36InternalLightGamma(unsigned char v) {
    if (v == 0) return 0;
    float g = powf(v / 255.0f, 2.2f) * 255.0f;
    return (unsigned char)(g < 1 ? 1 : g + 0.5f);
}

void R36InternalLightsUpdate(void) { R36InternalLightsUpdateAt(GetTime()); }

void R36InternalLightsUpdateAt(double t) {
    if (effectPending) effectStart = t;
    if (flashPending) flashStart = t;
    effectPending = flashPending = false;
    Color c[R36_STICK_LIGHTS];
    Compose(t, c);
    for (int i = 0; i < R36_STICK_LIGHTS; i++) {
        shown[i] = Scale(c[i], brightness * c[i].a / 255.0f);
        shown[i].a = 255;
    }
#if defined(R36_TARGET_CONSOLE)
    if (used || sentOnce) Send(shown);
#endif
}

const Color *R36InternalStickLights(void) { return shown; }

void R36LightsClose(void) {   // the game ends: the next one (or the launcher) starts dark
    if (!used) return;
    R36StickLightsOff();
    brightness = 1;
    R36InternalLightsUpdateAt(0);
}
