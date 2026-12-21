// r36-volumed: turns the console's volume keys (the "adc-keys" input device) into volume changes, and tells games
// about the power button. Started by r36-session. Sets the ALSA "Master" control with amixer and writes the level
// to $R36_RUN/volume ("<percent>" or "muted"), which the r36 library shows on screen in every game. A short press
// of the power button (the PMIC's "rk8xx_pwrkey" device; the system itself ignores it) rewrites $R36_RUN/power,
// and the r36 library opens its power menu (Restart, Turn off). Holding the button turns the console off in
// hardware, as always.
//
// The level is kept across restarts in $R36_HOME/volume-level (default /storage/r36; written only when a key
// changes it). "Master" is not a hardware control: the image's ALSA setup (softvol) creates it, at 100%, the first
// time a program plays sound. So at startup this plays a moment of silence to create it and sets the saved level
// before anything else plays; r36-session waits for $R36_RUN/volume before it starts the launcher.
#include <dirent.h>
#include <fcntl.h>
#include <linux/input.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/wait.h>
#include <unistd.h>

#define STEP 5
#define MAX_DEVICES 8

static char runDir[256], levelPath[300];
static int volume = 60;
static int muted;

static void Amixer(const char *arg1, const char *arg2) {
    pid_t pid = fork();
    if (pid == 0) {
        execlp("amixer", "amixer", "-q", "sset", "Master", arg1, arg2, (char *)NULL);
        _exit(127);
    }
    if (pid > 0) waitpid(pid, NULL, 0);
}

static void Publish(void) {
    char path[300], tmp[310];
    snprintf(path, sizeof path, "%s/volume", runDir);
    snprintf(tmp, sizeof tmp, "%s.tmp", path);
    FILE *f = fopen(tmp, "w");
    if (!f) return;
    if (muted) fprintf(f, "muted\n");
    else fprintf(f, "%d\n", volume);
    fclose(f);
    rename(tmp, path);
}

// The R36's Master control has no on/off switch, so "muted" means the level is 0 and `volume` is kept.
static void Apply(void) {
    char pct[16];
    snprintf(pct, sizeof pct, "%d%%", muted ? 0 : volume);
    Amixer(pct, NULL);
    Publish();
}

static void SaveLevel(void) {
    char tmp[310];
    snprintf(tmp, sizeof tmp, "%s.tmp", levelPath);
    FILE *f = fopen(tmp, "w");
    if (!f) return;
    fprintf(f, "%d%s\n", volume, muted ? " muted" : "");
    fclose(f);
    rename(tmp, levelPath);
}

// The saved level, or -1 when there is none.
static int LoadLevel(void) {
    FILE *f = fopen(levelPath, "r");
    if (!f) return -1;
    char word[16] = "";
    int v = -1;
    if (fscanf(f, "%d %15s", &v, word) >= 1) muted = strcmp(word, "muted") == 0;
    fclose(f);
    return v < 0 || v > 100 ? -1 : v;
}

static int HasMaster(void) {
    FILE *p = popen("amixer sget Master 2>/dev/null", "r");
    if (!p) return 0;
    char line[256];
    int found = 0;
    while (fgets(line, sizeof line, p)) found |= strchr(line, '%') != NULL;
    return pclose(p) == 0 && found;
}

// Waits (up to 10 s) for the sound card, then plays 20 ms of silence through the default device so the softvol
// "Master" control exists before the first game opens the sound.
static void CreateMaster(void) {
    for (int i = 0; i < 100 && access("/dev/snd/controlC0", F_OK) != 0; i++) usleep(100000);
    for (int i = 0; i < 5 && !HasMaster(); i++) {
        int rc = system("head -c 3840 /dev/zero | aplay -q -t raw -f S16_LE -r 48000 -c 2 >/dev/null 2>&1");
        if (rc != 0) usleep(300000);
    }
    if (!HasMaster()) printf("r36-volumed: no Master control (no sound yet?)\n");
}

static void SetVolume(int v) {
    volume = v < 0 ? 0 : (v > 100 ? 100 : v);
    muted = 0;
    Apply();
    SaveLevel();
}

static void PowerPressed(void) {
    static int presses;
    char path[300], tmp[310];
    snprintf(path, sizeof path, "%s/power", runDir);
    snprintf(tmp, sizeof tmp, "%s.tmp", path);
    FILE *f = fopen(tmp, "w");
    if (!f) return;
    fprintf(f, "%d\n", ++presses);
    fclose(f);
    rename(tmp, path);
}

static int HasKey(const unsigned long *keys, int key) {
    int bits = 8 * sizeof(long);
    return (keys[key / bits] >> (key % bits)) & 1;
}

// Opens every input device that has volume keys or the power key.
static int OpenDevices(int *fds) {
    int n = 0;
    DIR *d = opendir("/dev/input");
    if (!d) return 0;
    struct dirent *e;
    while ((e = readdir(d)) && n < MAX_DEVICES) {
        if (strncmp(e->d_name, "event", 5) != 0) continue;
        char path[300];
        snprintf(path, sizeof path, "/dev/input/%s", e->d_name);
        int fd = open(path, O_RDONLY | O_NONBLOCK);
        if (fd < 0) continue;
        unsigned long keys[KEY_MAX / (8 * sizeof(long)) + 1] = {0};
        ioctl(fd, EVIOCGBIT(EV_KEY, sizeof keys), keys);
        if (!HasKey(keys, KEY_VOLUMEUP) && !HasKey(keys, KEY_POWER)) {
            close(fd);
            continue;
        }
        char name[64] = "?";
        ioctl(fd, EVIOCGNAME(sizeof name), name);
        printf("r36-volumed: listening to %s (%s)\n", path, name);
        fds[n++] = fd;
    }
    closedir(d);
    return n;
}

int main(void) {
    const char *run = getenv("R36_RUN");
    snprintf(runDir, sizeof runDir, "%s", run && *run ? run : "/tmp/r36");
    setvbuf(stdout, NULL, _IOLBF, 0);
    int fds[MAX_DEVICES];
    int n = OpenDevices(fds);
    if (n == 0) {
        fprintf(stderr, "r36-volumed: no input device with volume or power keys\n");
        return 1;
    }
    const char *home = getenv("R36_HOME");
    snprintf(levelPath, sizeof levelPath, "%s/volume-level", home && *home ? home : "/storage/r36");
    CreateMaster();
    int saved = LoadLevel();
    volume = saved >= 0 ? saved : 60;
    if (volume == 0) volume = 60;   // saved at 0: the keys go up from a sensible level
    if (saved == 0) muted = 1;
    Apply();                        // also tells r36-session it may start the launcher ($R36_RUN/volume)
    printf("r36-volumed: volume %d%%%s (%s)\n", volume, muted ? " (muted)" : "", saved >= 0 ? "saved" : "default");
    struct pollfd pfd[MAX_DEVICES];
    for (int i = 0; i < n; i++) pfd[i] = (struct pollfd){.fd = fds[i], .events = POLLIN};
    for (;;) {
        if (poll(pfd, n, -1) < 0) continue;
        for (int i = 0; i < n; i++) {
            struct input_event ev;
            while (read(pfd[i].fd, &ev, sizeof ev) == (ssize_t)sizeof ev) {
                if (ev.type != EV_KEY || ev.value == 0) continue;   // 1 = pressed, 2 = held (repeats)
                if (ev.code == KEY_POWER) {
                    if (ev.value == 1) {
                        PowerPressed();
                        printf("r36-volumed: power key\n");
                    }
                    continue;
                }
                if (ev.code == KEY_VOLUMEUP) SetVolume(volume + STEP);
                else if (ev.code == KEY_VOLUMEDOWN) SetVolume(volume - STEP);
                else if (ev.code == KEY_MUTE && ev.value == 1) {
                    muted = !muted;
                    Apply();
                    SaveLevel();
                } else continue;
                printf("r36-volumed: key %d -> %s%d%%\n", ev.code, muted ? "muted, " : "", volume);
            }
        }
    }
}
