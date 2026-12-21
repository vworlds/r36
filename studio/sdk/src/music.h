// The music engine behind R36PlayMusic (music.c), apart from the sound device so the tests can run it. Not public.
//   MusicSource  samples read in order (a QOA file; made-up ones in the tests)
//   MusicTune    an intro once, then a loop for ever, joined to the sample
//   MusicMixer   one tune at a time; another one fades the first out. Volume and pause change without clicks
// Nothing here locks: music.c holds its mutex around the mixer, which raylib's audio thread fills the sound from.
#ifndef R36_MUSIC_H
#define R36_MUSIC_H

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

#define MUSIC_RATE 48000       // the console's audio rate; tunes are stereo, 16 bits
#define MUSIC_RAMP 960         // frames (20 ms) for the volume to go from 0 to 1, so changes do not click

typedef struct MusicSource MusicSource;
struct MusicSource {
    int (*read)(MusicSource *s, short *out, int frames);   // fills up to `frames` stereo frames; 0 at the end
    void (*rewind)(MusicSource *s);
    void (*close)(MusicSource *s);                         // frees it
};

// A QOA file in memory, decoded a piece (5120 frames) at a time. It copies `bytes`. NULL when it is not a stereo
// 48 kHz QOA; *why then says what is wrong.
MusicSource *MusicQoa(const unsigned char *bytes, int size, const char **why);

typedef struct MusicTune {
    MusicSource *intro, *loop;   // either may be NULL. No loop: the intro plays once and the tune is over
    bool looping;                // the intro is over
    struct MusicTune *next;      // in the mixer's `done` list
} MusicTune;

MusicTune *MusicTuneNew(MusicSource *intro, MusicSource *loop);
void MusicTuneFree(MusicTune *t);                            // NULL is fine
int MusicTuneFill(MusicTune *t, short *out, int frames);     // fewer than `frames`: it is over (the rest is silence)

typedef struct MusicMixer {
    MusicTune *now, *next;
    bool changing;               // `now` fades out, then `next` (NULL: silence) starts
    int fade, left;              // the fade-out's length and what is left of it, in frames
    float volume, gain;          // the volume asked for, and the one used now (it follows)
    bool paused;
    MusicTune *done;             // finished tunes, for the main thread to free (never on the audio thread)
} MusicMixer;

// Starts `t` at once if nothing plays, else after fading the current tune out. NULL: fade out to silence. During a
// fade, `t` takes the waiting tune's place and the fade goes on. Returns the tune it replaced, for the caller to free.
MusicTune *MusicMixerPlay(MusicMixer *m, MusicTune *t, int fadeFrames);
void MusicMixerFill(MusicMixer *m, short *out, int frames);  // always all of `frames`
MusicTune *MusicMixerTakeDone(MusicMixer *m);                // the finished tunes (a list), now the caller's

#ifdef __cplusplus
}
#endif

#endif
