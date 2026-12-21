// animations.c - what characters can do (r36_character.h): the animations of the skeleton, by name. Three kinds live side
// by side: SPUM's (tables in character_motion.h), the studio's (sdk/characters/animations.json) and the game's own
// (R36LoadAnimations). The last two are the same JSON, poses of named joints, turned into the same tables when loaded.
#include "character.h"
#include "cJSON.h"
#include "r36_animations_json.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "character_nodes.h"
#include "character_motion.h"

#define MAX_CLIPS 128
#define MAX_POSES 64
#define FPS 30   // the poses are turned into this many steps a second; character.c interpolates

static Clip clips[MAX_CLIPS];   // an animation keeps its number, also when a game replaces it
static int count;

static int Find(const char *name) {
    for (int i = 0; name && i < count; i++)
        if (strcmp(clips[i].name, name) == 0) return i;
    return -1;
}

// ------------------------------------------------------------------------------------------------- poses -> tables

typedef struct Key { float time, value; } Key;

// A smooth curve through the keys that does not go past them: it stops where it turns back, and flows through the others.
static float Slope(const Key *k, int n, int i, bool loop, float seconds) {
    if (!loop && (i == 0 || i == n - 1)) return 0;
    Key before = i > 0 ? k[i - 1] : (Key){k[n - 1].time - seconds, k[n - 1].value};
    Key after = i < n - 1 ? k[i + 1] : (Key){k[0].time + seconds, k[0].value};
    float a = (k[i].value - before.value) / fmaxf(k[i].time - before.time, 1e-3f);
    float b = (after.value - k[i].value) / fmaxf(after.time - k[i].time, 1e-3f);
    return a * b <= 0 ? 0 : 2 * a * b / (a + b);
}

static float ValueAt(const Key *k, int n, bool loop, float seconds, float t) {
    if (n == 1) return k[0].value;
    int i = 0;
    while (i < n && k[i].time <= t) i++;   // between i - 1 and i
    if (!loop && i == 0) return k[0].value;
    if (!loop && i == n) return k[n - 1].value;
    int from = (i + n - 1) % n, to = i % n;
    float t0 = k[from].time - (i == 0 ? seconds : 0), t1 = k[to].time + (i == n ? seconds : 0), d = fmaxf(t1 - t0, 1e-3f);
    float u = (t - t0) / d, u2 = u * u, u3 = u2 * u;
    return (2 * u3 - 3 * u2 + 1) * k[from].value + (u3 - 2 * u2 + u) * d * Slope(k, n, from, loop, seconds) +
           (3 * u2 - 2 * u3) * k[to].value + (u3 - u2) * d * Slope(k, n, to, loop, seconds);
}

static bool KnownWord(const char *word) {
    if (strcmp(word, "at") == 0) return true;
    for (int j = 0; j < JOINT_COUNT; j++)
        if (strcmp(JOINTS[j].name, word) == 0) return true;
    return false;
}

static float Number(const cJSON *from, const char *name, float otherwise) {
    const cJSON *n = cJSON_GetObjectItem(from, name);
    return cJSON_IsNumber(n) ? (float)n->valuedouble : otherwise;
}

static bool Build(const cJSON *json, Clip *out) {
    const char *name = json->string;
    const cJSON *poses = cJSON_GetObjectItem(json, "poses"), *pose;
    int n = cJSON_GetArraySize(poses);
    float seconds = Number(json, "seconds", 0), last = -1;
    if (!cJSON_IsArray(poses) || n < 1 || n > MAX_POSES || seconds < 0.05f || seconds > 30) {
        R36Log("animation '%s': needs \"seconds\" (0.05 to 30) and 1 to %d \"poses\"", name, MAX_POSES);
        return false;
    }
    cJSON_ArrayForEach(pose, poses) {
        float at = Number(pose, "at", 0);
        if (at <= last || at > seconds + 1e-3f) {
            R36Log("animation '%s': the poses' \"at\" must grow, from 0 to its seconds (%g after %g)", name, at, last);
            return false;
        }
        last = at;
        for (const cJSON *w = pose->child; w; w = w->next)
            if (!KnownWord(w->string)) R36Log("animation '%s': there is no joint '%s' (r36 docs characters lists them)", name, w->string);
    }
    Clip c = {.seconds = seconds, .loop = cJSON_IsTrue(cJSON_GetObjectItem(json, "repeat")),
              .stays = cJSON_IsTrue(cJSON_GetObjectItem(json, "stay")), .steps = (int)fmaxf(1, roundf(seconds * FPS))};
    const char *gait = cJSON_GetStringValue(cJSON_GetObjectItem(json, "horse"));
    const Clip *horse = &clips[Find(gait && strcmp(gait, "run") == 0 ? "run" : "idle")];
    int room = JOINT_COUNT + horse->trackCount;
    Track *tracks = malloc(sizeof(Track) * (size_t)room);
    float *values = malloc(sizeof(float) * (size_t)(room * (c.steps + 1)));
    int used = 0;
    for (int j = 0; j < JOINT_COUNT; j++) {
        Key keys[MAX_POSES + 1];
        int k = 0;
        cJSON_ArrayForEach(pose, poses) {
            const cJSON *v = cJSON_GetObjectItem(pose, JOINTS[j].name);
            if (cJSON_IsNumber(v)) {
                // what the first pose does not say is as when standing
                if (k == 0 && Number(pose, "at", 0) > 0) keys[k++] = (Key){0, JOINTS[j].rest};
                keys[k++] = (Key){Number(pose, "at", 0), JOINTS[j].rest + JOINTS[j].sign * ((float)v->valuedouble - JOINTS[j].standing)};
            }
        }
        if (k == 0) continue;
        if (c.loop && k > 1 && keys[k - 1].time > seconds - 1e-3f) k--;   // the end is the beginning
        tracks[c.trackCount++] = (Track){JOINTS[j].node, JOINTS[j].channel, (short)used};
        for (int i = 0; i <= c.steps; i++) values[used++] = ValueAt(keys, k, c.loop, seconds, seconds * (float)i / (float)c.steps);
    }
    for (int t = 0; t < horse->trackCount; t++) {   // the horse under a rider, at this animation's pace
        const Track *from = &horse->tracks[t];
        if (from->node < CHAR_MOUNT_NODE && from->node != 0) continue;
        tracks[c.trackCount++] = (Track){from->node, from->channel, (short)used};
        for (int i = 0; i <= c.steps; i++) {
            float at = (float)i / (float)c.steps * (float)horse->steps;
            int step = at >= (float)horse->steps ? horse->steps - 1 : (int)at;
            const float *v = horse->values + from->first + step;
            values[used++] = v[0] + (v[1] - v[0]) * (at - (float)step);
        }
    }
    c.tracks = tracks;
    c.values = values;
    c.owned = true;
    *out = c;
    return true;
}

static int Add(const char *text, const char *where) {   // how many animations there were, or -1
    cJSON *root = text ? cJSON_Parse(text) : NULL;
    const char *type = cJSON_GetStringValue(cJSON_GetObjectItem(root, "type"));
    if (!type || strcmp(type, "r36-animations") != 0) {
        R36Log("animations: %s %s", where, text ? "is not an animation file (JSON, \"type\": \"r36-animations\")" : "is not there");
        cJSON_Delete(root);
        return -1;
    }
    int added = 0;
    const cJSON *a;
    cJSON_ArrayForEach(a, cJSON_GetObjectItem(root, "animations")) {
        Clip c;
        int i = Find(a->string);
        if (i < 0 && count == MAX_CLIPS) R36Log("animations: there is no room for '%s' (%d at most)", a->string, MAX_CLIPS);
        if ((i < 0 && count == MAX_CLIPS) || !Build(a, &c)) continue;
        if (i < 0) {
            size_t size = strlen(a->string) + 1;
            c.name = memcpy(malloc(size), a->string, size);
            i = count++;
        } else {
            c.name = clips[i].name;
            if (clips[i].owned) free((void *)clips[i].tracks), free((void *)clips[i].values);
        }
        clips[i] = c;
        added++;
    }
    cJSON_Delete(root);
    return added;
}

static void Ready(void) {
    if (count) return;
    for (int i = 0; i < SPUM_CLIPS; i++)
        clips[count++] = (Clip){.name = CLIPS[i].name, .seconds = CLIPS[i].seconds, .steps = CLIPS[i].steps, .loop = CLIPS[i].loop,
                                .stays = strcmp(CLIPS[i].name, "death") == 0, .tracks = TRACKS + CLIPS[i].firstTrack,
                                .trackCount = CLIPS[i].tracks, .values = VALUES};
    char *text = malloc(sizeof R36_ANIMATIONS_JSON + 1);
    memcpy(text, R36_ANIMATIONS_JSON, sizeof R36_ANIMATIONS_JSON);
    text[sizeof R36_ANIMATIONS_JSON] = 0;
    Add(text, "sdk/characters/animations.json");
    free(text);
}

bool R36LoadAnimations(const char *path) {
    Ready();
    char *text = R36InternalLoadText(path);
    int added = Add(text, path ? path : "(null)");
    free(text);
    return added > 0;
}

int R36InternalClip(const char *name) {
    Ready();
    return Find(name);
}

const Clip *R36InternalClipData(int clip) {
    Ready();
    return &clips[clip];
}

int R36AnimationCount(void) {
    Ready();
    return count;
}

const char *R36AnimationName(int index) {
    Ready();
    return index >= 0 && index < count ? clips[index].name : NULL;
}

float R36CharacterAnimSeconds(const char *animation) {
    int i = R36InternalClip(animation);
    return i < 0 ? 0 : clips[i].seconds;
}
