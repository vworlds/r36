// synth.h - the sound-recipe synthesizer behind R36PlaySound and `r36 sound` (plain C, no raylib: the r36sfx tool
// uses it too). A recipe file (assets/sounds.ini) has a [palette] section, the style every sound starts from, and
// one section per sound; docs/sound.md describes every key.
#ifndef R36_SYNTH_H
#define R36_SYNTH_H

#define SYNTH_RATE 44100

#ifdef __cplusplus
extern "C" {
#endif

typedef struct SynthBank SynthBank;

// Parses a recipe file. Returns NULL when it has errors: they go into `errors` (one per line, with line numbers).
// Warnings (a sound that clips, is silent or very long) do not stop it; they also go into `errors`.
SynthBank *SynthLoad(const char *text, char *errors, int errorsSize);
void SynthFree(SynthBank *bank);

int SynthCount(const SynthBank *bank);                  // the sounds (not the palette)
const char *SynthName(const SynthBank *bank, int i);
int SynthFind(const SynthBank *bank, const char *name); // -1 if there is none
float SynthVary(const SynthBank *bank, int i);          // random pitch change per play, in semitones (0: none)
const char *SynthPaletteName(const SynthBank *bank);
const char *SynthPaletteAbout(const SynthBank *bank);
const char *SynthAbout(const SynthBank *bank, int i);   // its `about` text ("" if none)
int SynthIsLayer(const SynthBank *bank, int i);         // another sound plays it as a layer (a part of a sound)

// Renders sound i (without `vary`) into a new buffer of SYNTH_RATE mono samples from -1 to 1 (free() it).
// Returns the number of samples.
int SynthRender(const SynthBank *bank, int i, float **samples);

#ifdef __cplusplus
}
#endif

#endif
