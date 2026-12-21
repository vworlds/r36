// r36music - the laptop side of `r36 music`: turns a WAV, MP3, OGG or FLAC file into the QOA files R36PlayMusic
// plays (48 kHz, stereo), whole or split into an intro and a loop. Uses the decoders and the encoder raylib ships.
//   r36music <song> <out.qoa>
//   r36music <song> <out-intro.qoa> <out-loop.qoa> <loop start, seconds> [<loop end, seconds>]
#define STB_VORBIS_HEADER_ONLY
#include "stb_vorbis.c"
#define MA_NO_DEVICE_IO
#define MA_NO_RUNTIME_LINKING
#define MA_NO_ENGINE
#define MA_NO_GENERATION
#define MINIAUDIO_IMPLEMENTATION
#include "miniaudio.h"
#undef STB_VORBIS_HEADER_ONLY
#include "stb_vorbis.c"
#define QOA_IMPLEMENTATION
#include "qoa.h"

#include <stdio.h>
#include <stdlib.h>

#define RATE 48000

static int Save(const char *path, const short *pcm, long frames) {
    qoa_desc d = {.channels = 2, .samplerate = RATE, .samples = (unsigned)frames};
    int bytes = frames > 0 ? qoa_write(path, pcm, &d) : 0;
    if (!bytes) {
        fprintf(stderr, "cannot write %s\n", path);
        return 0;
    }
    printf("%s: %.2f s, %.1f MB\n", path, (double)frames / RATE, bytes / 1e6);
    return 1;
}

int main(int argc, char **argv) {
    if (argc != 3 && argc != 5 && argc != 6) {
        fprintf(stderr, "usage: r36music <song> <out.qoa> | <song> <intro.qoa> <loop.qoa> <loop start> [<loop end>]\n");
        return 2;
    }
    ma_decoder_config config = ma_decoder_config_init(ma_format_s16, 2, RATE);
    config.resampling.linear.lpfOrder = 8;
    ma_decoder decoder;
    if (ma_decoder_init_file(argv[1], &config, &decoder) != MA_SUCCESS) {
        fprintf(stderr, "cannot read %s (it must be a WAV, MP3, OGG Vorbis or FLAC file)\n", argv[1]);
        return 1;
    }
    short *pcm = NULL;
    long frames = 0, room = 0;
    for (;;) {
        if (frames + RATE > room) {
            room = room ? room * 2 : RATE * 60L;
            pcm = realloc(pcm, (size_t)room * 4);
            if (!pcm) return 1;
        }
        ma_uint64 got = 0;
        ma_decoder_read_pcm_frames(&decoder, pcm + frames * 2, RATE, &got);
        if (got == 0) break;
        frames += (long)got;
    }
    ma_decoder_uninit(&decoder);
    if (frames == 0) {
        fprintf(stderr, "%s has no sound\n", argv[1]);
        return 1;
    }
    if (argc == 3) return Save(argv[2], pcm, frames) ? 0 : 1;
    long from = (long)(atof(argv[4]) * RATE + 0.5), to = argc == 6 ? (long)(atof(argv[5]) * RATE + 0.5) : frames;
    if (from <= 0 || to > frames || from >= to) {
        fprintf(stderr, "the loop must be inside the song (%.2f s) and start after 0\n", (double)frames / RATE);
        return 1;
    }
    return Save(argv[2], pcm, from) && Save(argv[3], pcm + from * 2, to - from) ? 0 : 1;
}
