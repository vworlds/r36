// music.c - R36PlayMusic: an intro once, then its loop for ever, from QOA files (see r36.h and docs/music.md).
// raylib's audio callback pulls the sound, on its own thread on the console and the laptop, so music goes on, and
// fades, while the game loads a level. (In the browser the callback runs on the page's only thread.)
// First written for vGolf.
#include "music.h"
#include "../third_party/raylib/src/external/qoa.h"   // declarations: raylib compiles the decoder (raudio.c). By its
   // path: the folder is no include path, because its dirent.h (for Windows) would hide the system's
#include "r36_internal.h"

#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// --- A QOA file

typedef struct QoaSource {
    MusicSource s;
    unsigned char *bytes;
    unsigned size, first, at;       // where the first QOA frame starts, where the next one starts
    int have, used;                 // stereo frames decoded into pcm, and already read from it
    short pcm[QOA_FRAME_LEN * 2];
} QoaSource;

static int QoaRead(MusicSource *s, short *out, int frames) {
    QoaSource *q = (QoaSource *)s;
    int done = 0;
    while (done < frames) {
        if (q->used == q->have) {
            if (q->at >= q->size) break;
            qoa_desc desc = {.channels = 2, .samplerate = MUSIC_RATE};   // the decoder checks each frame against it
            unsigned len = 0, bytes = qoa_decode_frame(q->bytes + q->at, q->size - q->at, &desc, q->pcm, &len);
            if (bytes == 0 || len == 0) break;   // a damaged file ends here
            q->at += bytes;
            q->have = (int)len;
            q->used = 0;
        }
        int n = q->have - q->used < frames - done ? q->have - q->used : frames - done;
        memcpy(out + done * 2, q->pcm + q->used * 2, (size_t)n * 2 * sizeof(short));
        q->used += n;
        done += n;
    }
    return done;
}

static void QoaRewind(MusicSource *s) {
    QoaSource *q = (QoaSource *)s;
    q->at = q->first;
    q->have = q->used = 0;
}

static void QoaClose(MusicSource *s) {
    free(((QoaSource *)s)->bytes);
    free(s);
}

MusicSource *MusicQoa(const unsigned char *bytes, int size, const char **why) {
    qoa_desc desc = {0};
    unsigned first = bytes && size > 0 ? qoa_decode_header(bytes, size, &desc) : 0;
    *why = first == 0 ? "is not a QOA file" : desc.channels != 2 ? "is not stereo"
         : desc.samplerate != MUSIC_RATE ? "is not at 48000 Hz" : NULL;
    if (*why) return NULL;
    QoaSource *q = calloc(1, sizeof *q);
    q->s = (MusicSource){QoaRead, QoaRewind, QoaClose};
    q->bytes = malloc((size_t)size);
    memcpy(q->bytes, bytes, (size_t)size);
    q->size = (unsigned)size;
    q->first = q->at = first;
    return &q->s;
}

// --- A tune

MusicTune *MusicTuneNew(MusicSource *intro, MusicSource *loop) {
    MusicTune *t = calloc(1, sizeof *t);
    t->intro = intro;
    t->loop = loop;
    t->looping = !intro;
    return t;
}

void MusicTuneFree(MusicTune *t) {
    if (!t) return;
    if (t->intro) t->intro->close(t->intro);
    if (t->loop) t->loop->close(t->loop);
    free(t);
}

int MusicTuneFill(MusicTune *t, short *out, int frames) {
    int done = 0;
    bool rewound = false;   // twice in a row with nothing read: an empty loop
    while (done < frames) {
        MusicSource *from = t->looping ? t->loop : t->intro;
        int n = from ? from->read(from, out + done * 2, frames - done) : 0;
        done += n;
        if (done == frames) break;
        if (n > 0) rewound = false;
        if (!t->loop || rewound) {
            t->looping = true;
            break;
        }
        if (t->looping) {   // the loop's end: its first sample comes next
            t->loop->rewind(t->loop);
            rewound = true;
        }
        t->looping = true;
    }
    memset(out + done * 2, 0, (size_t)(frames - done) * 2 * sizeof(short));
    return done;
}

// --- The mixer

static void Retire(MusicMixer *m) {
    if (!m->now) return;
    m->now->next = m->done;
    m->done = m->now;
    m->now = NULL;
}

MusicTune *MusicMixerPlay(MusicMixer *m, MusicTune *t, int fadeFrames) {
    MusicTune *old = m->next;
    m->next = t;
    if (!m->changing) m->fade = m->left = fadeFrames > 0 ? fadeFrames : 0;
    m->changing = true;
    if (m->paused && m->gain <= 0) m->left = 0;   // silent already: no fade to hear
    return old;
}

void MusicMixerFill(MusicMixer *m, short *out, int frames) {
    const float step = 1.0f / MUSIC_RAMP;
    while (frames > 0) {
        if (m->paused && (m->gain <= 0 || !m->now)) {   // the tune waits where it is
            m->gain = 0;
            memset(out, 0, (size_t)frames * 2 * sizeof(short));
            return;
        }
        if (m->changing && (!m->now || m->left == 0)) {
            Retire(m);
            m->now = m->next;
            m->next = NULL;
            m->changing = false;
            m->gain = m->volume;   // a tune starts at its volume
        }
        int n = frames;
        if (m->changing && m->left < n) n = m->left;
        if (m->paused && (int)(m->gain / step) + 1 < n) n = (int)(m->gain / step) + 1;
        bool over = m->now && MusicTuneFill(m->now, out, n) < n;
        if (!m->now) memset(out, 0, (size_t)n * 2 * sizeof(short));
        else {
            float target = m->paused ? 0 : m->volume;
            for (int i = 0; i < n; i++) {
                float g = m->gain;
                if (m->changing) g *= (float)m->left-- / (float)m->fade;
                if (g != 1) {
                    out[i * 2] = (short)((float)out[i * 2] * g);
                    out[i * 2 + 1] = (short)((float)out[i * 2 + 1] * g);
                }
                if (m->gain < target) m->gain = m->gain + step < target ? m->gain + step : target;
                else if (m->gain > target) m->gain = m->gain - step > target ? m->gain - step : target;
            }
        }
        if (over) Retire(m);
        out += n * 2;
        frames -= n;
    }
}

MusicTune *MusicMixerTakeDone(MusicMixer *m) {
    MusicTune *t = m->done;
    m->done = NULL;
    return t;
}

// --- What games call

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;   // the mixer is shared with the audio thread
static MusicMixer mixer = {.volume = 0.6f};
static bool userPaused, suspended;   // R36PauseMusic; the browser tab is hidden
static AudioStream stream;
static char wanted[256];             // the tune asked for last ("": none)
static bool failed;                  // ...whose files could not be used: logged once, not at every call

static void Pull(void *out, unsigned int frames) {
    pthread_mutex_lock(&lock);
    MusicMixerFill(&mixer, out, (int)frames);
    pthread_mutex_unlock(&lock);
}

static void FreeList(MusicTune *t) {
    while (t) {
        MusicTune *next = t->next;
        MusicTuneFree(t);
        t = next;
    }
}

static MusicSource *LoadPart(const char *path) {
    if (!FileExists(path)) return NULL;
    int size = 0;
    unsigned char *data = LoadFileData(path, &size);
    const char *why = NULL;
    MusicSource *s = MusicQoa(data, size, &why);
    if (data) UnloadFileData(data);
    if (!s) R36Log("music: %s %s (make it with: r36 music add)", path, why);
    return s;
}

static MusicTune *LoadTune(const char *name) {
    char path[300];
    snprintf(path, sizeof path, "%s-intro.qoa", name);
    bool found = FileExists(path);
    MusicSource *intro = LoadPart(path);
    snprintf(path, sizeof path, "%s-loop.qoa", name);
    found = found || FileExists(path);
    MusicSource *loop = LoadPart(path);
    if (!found) {   // one file, all of it the loop
        snprintf(path, sizeof path, "%s.qoa", name);
        found = FileExists(path);
        loop = LoadPart(path);
    }
    if (!found) R36Log("music: no %s.qoa, %s-intro.qoa or %s-loop.qoa (make them with: r36 music add)", name, name, name);
    return intro || loop ? MusicTuneNew(intro, loop) : NULL;
}

static void Change(MusicTune *t, float fadeSeconds) {
    pthread_mutex_lock(&lock);
    MusicTune *old = MusicMixerPlay(&mixer, t, (int)(fadeSeconds * MUSIC_RATE));
    userPaused = false;
    mixer.paused = suspended;
    pthread_mutex_unlock(&lock);
    MusicTuneFree(old);
}

void R36PlayMusic(const char *name, float fadeSeconds) {
    if (!name || !name[0]) {
        R36StopMusic(fadeSeconds);
        return;
    }
    if (strcmp(name, wanted) == 0 && (failed || R36MusicPlaying())) {
        R36PauseMusic(false);
        return;
    }
    snprintf(wanted, sizeof wanted, "%s", name);
    failed = false;
    if (!IsAudioDeviceReady()) return;
    if (!IsAudioStreamValid(stream)) {
        stream = LoadAudioStream(MUSIC_RATE, 16, 2);
        SetAudioStreamCallback(stream, Pull);
        PlayAudioStream(stream);
    }
    MusicTune *t = LoadTune(wanted);   // before the lock: reading files must not hold the sound up
    failed = !t;
    Change(t, fadeSeconds);
}

void R36StopMusic(float fadeSeconds) {
    if (!wanted[0]) return;
    wanted[0] = 0;
    failed = false;
    Change(NULL, fadeSeconds);
}

static void SetPaused(void) {
    pthread_mutex_lock(&lock);
    mixer.paused = userPaused || suspended;
    pthread_mutex_unlock(&lock);
}

void R36PauseMusic(bool paused) {
    userPaused = paused;
    SetPaused();
}

void R36InternalMusicSuspend(bool on) {
    suspended = on;
    SetPaused();
}

void R36SetMusicVolume(float volume) {
    pthread_mutex_lock(&lock);
    mixer.volume = volume < 0 ? 0 : volume > 1 ? 1 : volume;
    pthread_mutex_unlock(&lock);
}

bool R36MusicPlaying(void) {
    if (!wanted[0]) return false;   // stopped (it may still be fading out)
    pthread_mutex_lock(&lock);
    bool playing = mixer.changing ? mixer.next != NULL : mixer.now != NULL;
    pthread_mutex_unlock(&lock);
    return playing;
}

void R36InternalMusicUpdate(void) {   // once a frame: frees the tunes the audio thread is done with
    if (!IsAudioStreamValid(stream)) return;
    pthread_mutex_lock(&lock);
    MusicTune *done = MusicMixerTakeDone(&mixer);
    pthread_mutex_unlock(&lock);
    FreeList(done);
}

void R36InternalMusicClose(void) {
    if (IsAudioStreamValid(stream)) UnloadAudioStream(stream);   // no more callbacks after this
    stream = (AudioStream){0};
    MusicTuneFree(mixer.now);
    MusicTuneFree(mixer.next);
    FreeList(mixer.done);
    mixer = (MusicMixer){.volume = 0.6f};
    wanted[0] = 0;
    userPaused = suspended = failed = false;
}
