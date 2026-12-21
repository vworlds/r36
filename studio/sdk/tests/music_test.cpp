// The music engine (src/music.h) without a sound device. Most of these tests come from vGolf, where it was born.
#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <vector>

#include "../src/music.h"
#include "../third_party/raylib/src/external/qoa.h"

namespace {

int closed;   // sources freed

// Samples count up from `first` (both channels the same), `length` frames; step 0: the same sample.
struct Counting {
    MusicSource s;
    int first, length, step, at;
};

MusicSource *Count(int first, int length, int step = 1) {
    auto read = [](MusicSource *s, short *out, int frames) {
        auto *c = (Counting *)s;
        int n = 0;
        for (; n < frames && c->at < c->length; n++, c->at++) out[2 * n] = out[2 * n + 1] = (short)(c->first + c->at * c->step);
        return n;
    };
    auto rewind = [](MusicSource *s) { ((Counting *)s)->at = 0; };
    auto close = [](MusicSource *s) { closed++; delete (Counting *)s; };
    return &(new Counting{{read, rewind, close}, first, length, step, 0})->s;
}
MusicTune *Steady(int level) { return MusicTuneNew(nullptr, Count(level, 1000, 0)); }

using Samples = std::vector<short>;

Samples Left(const Samples &stereo) {
    Samples left;
    for (size_t i = 0; i < stereo.size(); i += 2) left.push_back(stereo[i]);
    return left;
}

Samples Play(MusicTune *tune, int frames, int chunk) {   // frees the tune
    Samples all;
    for (int done = 0; done < frames; done += chunk) {
        Samples buf(2 * chunk, 77);
        MusicTuneFill(tune, buf.data(), chunk);
        for (short v : Left(buf)) all.push_back(v);
    }
    MusicTuneFree(tune);
    return all;
}

struct Mixer {   // volume 1
    MusicMixer m{};
    Mixer() { m.volume = 1; }
    ~Mixer() {
        MusicTuneFree(m.now);
        MusicTuneFree(m.next);
        FreeDone();
    }
    void FreeDone() {
        for (MusicTune *t = MusicMixerTakeDone(&m); t;) {
            MusicTune *next = t->next;
            MusicTuneFree(t);
            t = next;
        }
    }
    void Play(MusicTune *t, int fade = 4) { MusicTuneFree(MusicMixerPlay(&m, t, fade)); }
    Samples Mix(int frames) {
        Samples buf(2 * frames, 77);
        MusicMixerFill(&m, buf.data(), frames);
        return Left(buf);
    }
};

std::vector<unsigned char> Encode(const Samples &pcm, unsigned rate = MUSIC_RATE, unsigned channels = 2) {
    qoa_desc desc{};
    desc.channels = channels, desc.samplerate = rate, desc.samples = (unsigned)pcm.size() / channels;
    unsigned size = 0;
    auto *bytes = (unsigned char *)qoa_encode(pcm.data(), &desc, &size);
    std::vector<unsigned char> out(bytes, bytes + size);
    free(bytes);
    return out;
}

}  // namespace

TEST(Music, IntroOnceThenTheLoopAgainAndAgain) {   // read in chunks that line up with neither
    EXPECT_EQ(Play(MusicTuneNew(Count(0, 10), Count(100, 4)), 21, 7),
              (Samples{0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 100, 101, 102, 103, 100, 101, 102, 103, 100, 101, 102}));
}

TEST(Music, IntroEndingOnAChunksEdgeGoesStraightOnToTheLoop) {
    EXPECT_EQ(Play(MusicTuneNew(Count(0, 4), Count(100, 3)), 12, 4),
              (Samples{0, 1, 2, 3, 100, 101, 102, 100, 101, 102, 100, 101}));
}

TEST(Music, NoIntroStartsOnTheLoop) {
    EXPECT_EQ(Play(MusicTuneNew(nullptr, Count(100, 3)), 5, 5), (Samples{100, 101, 102, 100, 101}));
}

TEST(Music, NothingToPlayIsSilence) {
    EXPECT_EQ(Play(MusicTuneNew(nullptr, nullptr), 4, 4), (Samples{0, 0, 0, 0}));
    EXPECT_EQ(Play(MusicTuneNew(Count(5, 0), Count(9, 0)), 4, 2), (Samples{0, 0, 0, 0}));
}

TEST(Music, ATuneWithoutALoopPlaysOnceAndIsOver) {
    Mixer mixer;
    mixer.Play(MusicTuneNew(Count(10, 3), nullptr));
    EXPECT_EQ(mixer.Mix(5), (Samples{10, 11, 12, 0, 0}));
    EXPECT_EQ(mixer.m.now, nullptr);
}

TEST(Music, TheFirstTuneStartsAtOnce) {
    Mixer mixer;
    EXPECT_EQ(mixer.Mix(2), (Samples{0, 0}));
    mixer.Play(Steady(100));
    EXPECT_EQ(mixer.Mix(2), (Samples{100, 100}));
}

TEST(Music, AnotherTuneFadesTheOldOneOutThenStartsWithNoGap) {
    Mixer mixer;
    mixer.Play(Steady(100));
    mixer.Mix(3);
    mixer.Play(Steady(40));
    EXPECT_EQ(mixer.Mix(7), (Samples{100, 75, 50, 25, 40, 40, 40}));
}

TEST(Music, StoppingFadesToSilenceAndTheNextTuneStartsAtOnce) {
    Mixer mixer;
    mixer.Play(Steady(100));
    mixer.Mix(1);
    mixer.Play(nullptr);
    EXPECT_EQ(mixer.Mix(6), (Samples{100, 75, 50, 25, 0, 0}));
    mixer.Play(Steady(40));
    EXPECT_EQ(mixer.Mix(2), (Samples{40, 40}));
}

TEST(Music, ATuneAskedForDuringAFadeTakesTheNextOnesPlace) {
    Mixer mixer;
    mixer.Play(Steady(100));
    mixer.Mix(1);
    mixer.Play(nullptr);
    mixer.Mix(2);               // half faded
    mixer.Play(Steady(40));     // the fade goes on, it does not start again
    EXPECT_EQ(mixer.Mix(4), (Samples{50, 25, 40, 40}));
}

TEST(Music, NoFadeChangesAtOnce) {
    Mixer mixer;
    mixer.Play(Steady(100));
    mixer.Mix(1);
    mixer.Play(Steady(40), 0);
    EXPECT_EQ(mixer.Mix(2), (Samples{40, 40}));
}

TEST(Music, TheAudioThreadNeverFreesATune) {
    Mixer mixer;
    mixer.Play(Steady(100));
    mixer.Mix(1);
    mixer.Play(Steady(40));
    closed = 0;
    mixer.Mix(10);
    EXPECT_EQ(closed, 0);
    mixer.FreeDone();
    EXPECT_EQ(closed, 1);
}

TEST(Music, PauseAndVolumeChangeWithoutJumps) {
    Mixer mixer;
    mixer.Play(Steady(9600));
    mixer.Mix(10);
    auto smooth = [](const Samples &s, int before) {
        for (short v : s) {
            if (std::abs(v - before) > 11) return false;   // 9600 / 960 a frame, and rounding
            before = v;
        }
        return true;
    };
    mixer.m.volume = 0.5f;
    Samples s = mixer.Mix(1000);
    EXPECT_TRUE(smooth(s, 9600));
    EXPECT_NEAR(s.back(), 4800, 1);
    mixer.m.paused = true;
    s = mixer.Mix(1000);
    EXPECT_TRUE(smooth(s, 4800));
    EXPECT_EQ(s.back(), 0);
    mixer.m.paused = false;
    s = mixer.Mix(1000);
    EXPECT_TRUE(smooth(s, 0));
    EXPECT_NEAR(s.back(), 4800, 1);
}

TEST(Music, APausedTuneGoesOnFromWhereItWas) {
    Mixer mixer;
    mixer.Play(MusicTuneNew(nullptr, Count(0, 30000)));
    mixer.Mix(1000);
    mixer.m.paused = true;
    mixer.Mix(5000);
    const int at = ((Counting *)mixer.m.now->loop)->at;
    EXPECT_LE(at, 1000 + MUSIC_RAMP + 2);
    mixer.Mix(5000);
    EXPECT_EQ(((Counting *)mixer.m.now->loop)->at, at);
}

TEST(Music, QoaGivesBackEverySampleAndRewinds) {   // a smooth wave of 2.5 QOA frames, read in odd-sized pieces
    const int frames = QOA_FRAME_LEN * 5 / 2;
    Samples pcm(2 * frames);
    for (int i = 0; i < frames; i++) pcm[2 * i] = pcm[2 * i + 1] = (short)(8000 * std::sin(i * 0.03));
    const auto bytes = Encode(pcm);
    const char *why = nullptr;
    MusicSource *source = MusicQoa(bytes.data(), (int)bytes.size(), &why);
    ASSERT_NE(source, nullptr) << why;
    Samples out(2 * 1000);
    int total = 0, n, worst = 0;
    while ((n = source->read(source, out.data(), 1000)) > 0) {
        for (int i = 0; i < n; i++) worst = std::max(worst, std::abs(out[2 * i] - pcm[2 * (total + i)]));
        total += n;
    }
    EXPECT_EQ(total, frames);
    EXPECT_LT(worst, 600);   // (QOA is lossy, but close)
    source->rewind(source);
    ASSERT_EQ(source->read(source, out.data(), 1), 1);
    EXPECT_NEAR(out[0], pcm[0], 600);
    source->close(source);
}

TEST(Music, FilesThatDoNotFitSayWhy) {
    const Samples pcm(2 * 6000);
    const char *why = nullptr;
    EXPECT_EQ(MusicQoa((const unsigned char *)"not music at all", 16, &why), nullptr);
    EXPECT_STREQ(why, "is not a QOA file");
    auto bytes = Encode(pcm, 44100);
    EXPECT_EQ(MusicQoa(bytes.data(), (int)bytes.size(), &why), nullptr);
    EXPECT_STREQ(why, "is not at 48000 Hz");
    bytes = Encode(pcm, MUSIC_RATE, 1);
    EXPECT_EQ(MusicQoa(bytes.data(), (int)bytes.size(), &why), nullptr);
    EXPECT_STREQ(why, "is not stereo");
}

TEST(Music, ACutOffFileEndsWithoutReadingPastIt) {
    auto bytes = Encode(Samples(2 * QOA_FRAME_LEN * 2));
    bytes.resize(bytes.size() - 100);
    const char *why = nullptr;
    MusicSource *source = MusicQoa(bytes.data(), (int)bytes.size(), &why);
    ASSERT_NE(source, nullptr);
    Samples out(2 * QOA_FRAME_LEN * 3);
    EXPECT_EQ(source->read(source, out.data(), QOA_FRAME_LEN * 3), QOA_FRAME_LEN);
    source->close(source);
}
