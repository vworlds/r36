// The sound-recipe synthesizer (src/synth.c): what `r36 sound` and R36PlaySound make from assets/sounds.ini.
#include <gtest/gtest.h>

#include <cmath>
#include <cstdlib>
#include <string>

#include "../src/synth.h"

namespace {

struct Bank {
    SynthBank *bank = nullptr;
    std::string errors;
    explicit Bank(const char *text) {
        char buf[4096];
        bank = SynthLoad(text, buf, sizeof buf);
        errors = buf;
    }
    ~Bank() { SynthFree(bank); }
    float Seconds(const char *name) const {
        float *s;
        int n = SynthRender(bank, SynthFind(bank, name), &s);
        free(s);
        return (float)n / SYNTH_RATE;
    }
    float Peak(const char *name) const {
        float *s, peak = 0;
        int n = SynthRender(bank, SynthFind(bank, name), &s);
        for (int i = 0; i < n; i++) peak = std::fmax(peak, std::fabs(s[i]));
        free(s);
        return peak;
    }
};

std::string ReadAll(const char *path) {
    FILE *f = fopen(path, "rb");
    std::string out;
    if (!f) return out;
    char buf[4096];
    size_t n;
    while ((n = fread(buf, 1, sizeof buf, f)) > 0) out.append(buf, n);
    fclose(f);
    return out;
}

}  // namespace

TEST(Sound, SoundsStartFromThePalette) {
    Bank b("[palette]\nname = test\nrelease = 0.5\nvolume = 0.4\n[a]\nnote = C5\n[b]\nrelease = 0.1\n");
    ASSERT_NE(b.bank, nullptr) << b.errors;
    EXPECT_STREQ(SynthPaletteName(b.bank), "test");
    EXPECT_EQ(SynthCount(b.bank), 2);
    EXPECT_GT(b.Seconds("a"), 0.5f);   // the palette's release
    EXPECT_LT(b.Seconds("b"), 0.3f);   // its own
}

TEST(Sound, ErrorsNameTheLine) {
    Bank b("[palette]\nwave = square\n\n[jump]\nnote = H9\nvolum = 1\n");
    EXPECT_EQ(b.bank, nullptr);
    EXPECT_NE(b.errors.find("line 5: note 'H9'"), std::string::npos) << b.errors;
    EXPECT_NE(b.errors.find("line 6: unknown key 'volum'"), std::string::npos) << b.errors;
}

TEST(Sound, SharpNotesAreNotComments) {
    Bank b("[a]\nnote = F#4   # a comment\nto = Bb5\n");
    ASSERT_NE(b.bank, nullptr) << b.errors;
}

TEST(Sound, LayersMustExistAndNotLoop) {
    EXPECT_EQ(Bank("[a]\nlayer = nothing\n").bank, nullptr);
    Bank loop("[a]\nlayer = b\n[b]\nlayer = a\n");
    EXPECT_EQ(loop.bank, nullptr);
    EXPECT_NE(loop.errors.find("lead back"), std::string::npos) << loop.errors;
}

TEST(Sound, LayersAndDelaysMakeItLonger) {
    Bank b("[palette]\nrelease = 0.1\nhold = 0\n[short]\n[late]\ndelay = 0.5\n[both]\nlayer = late\n");
    ASSERT_NE(b.bank, nullptr) << b.errors;
    EXPECT_LT(b.Seconds("short"), 0.15f);
    EXPECT_GT(b.Seconds("both"), 0.6f);
}

TEST(Sound, TooLoudIsAWarningAndRoundedOff) {
    Bank b("[loud]\nvolume = 2\npunch = 2\n");
    ASSERT_NE(b.bank, nullptr);
    EXPECT_NE(b.errors.find("too loud"), std::string::npos) << b.errors;
    EXPECT_LE(b.Peak("loud"), 1.0f);
}

TEST(Sound, TheArcadePaletteIsCleanAndAudible) {
    std::string text = ReadAll(R36_SDK_DIR "/sounds/arcade.ini");
    ASSERT_FALSE(text.empty());
    Bank b(text.c_str());
    ASSERT_NE(b.bank, nullptr) << b.errors;
    EXPECT_EQ(b.errors, "") << "no warnings in the starter palette";
    for (int i = 0; i < SynthCount(b.bank); i++) {
        const char *name = SynthName(b.bank, i);
        EXPECT_GT(b.Peak(name), 0.1f) << name;
        EXPECT_LT(b.Seconds(name), 2.0f) << name;
    }
}

TEST(Sound, RenderingAfterLoadGivesTheSameSamplesEveryTime) {
    // SynthLoad renders each sound once for its warnings and hands that render to the first SynthRender.
    Bank b("[a]\nnote = C5\nvolume = 0.5\n");
    ASSERT_NE(b.bank, nullptr) << b.errors;
    float *first, *second;
    int n1 = SynthRender(b.bank, 0, &first), n2 = SynthRender(b.bank, 0, &second);
    ASSERT_EQ(n1, n2);
    ASSERT_GT(n1, 0);
    for (int i = 0; i < n1; i++) ASSERT_EQ(first[i], second[i]);
    free(first);
    free(second);
}
