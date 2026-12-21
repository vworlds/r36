# Music: an intro, then a loop

A tune plays its intro once and then its loop for ever, with no gap or click. One tune plays at a time.

```c
R36PlayMusic("assets/music/meadow", 0.8f);   // fades the tune before it out over 0.8 s, then starts from the intro
R36StopMusic(0.8f);                          // fades out to silence
R36PauseMusic(true);                         // and false: goes on from where it was
R36SetMusicVolume(0.3f);                     // 0 to 1 (0.6 at first)
if (!R36MusicPlaying()) ...                  // stopped, or a jingle is over
```

- **Asking for the tune that is playing does nothing**, so call `R36PlayMusic` at every level start: a restart keeps
  the music going. To hear it from the beginning, `R36StopMusic` first.
- **Call it before loading the level.** On the console and the laptop, music goes on while the game is busy, so the
  fade covers the loading. In the browser it may stop meanwhile: sound and game share one thread there.
- It is not a crossfade: the old tune fades out, then the new one starts.
- `R36Pause` and the power menu do not pause music; a game that wants that calls `R36PauseMusic`. Playing or stopping
  a tune ends the pause.
- In a Flecs game, play music from the looks or the scenes, not in the rules.
- When someone talks, or for a pause menu, lower the volume: it changes smoothly.

## Adding a tune

In the game's folder, from a WAV, MP3, OGG or FLAC file:

```sh
r36 music add meadow song.wav                                # all of it loops
r36 music add meadow song.wav --loop-at 12.8                 # 0 to 12.8 s is the intro, the rest loops
r36 music add meadow song.wav --loop-at 12.8 --loop-end 76.8 # ...and what comes after 76.8 s is left out
r36 music add meadow --intro intro.wav --loop loop.wav       # already in two files
r36 music add hurray --intro hurray.wav                      # a jingle: plays once
```

This makes `assets/music/meadow.qoa`, or `meadow-intro.qoa` and `meadow-loop.qoa` (`R36PlayMusic` takes the name
without the ending). Adding the same name again replaces the tune.

- **Loop points**: the loop must be a whole number of bars. At 120 beats per minute in 4/4 a bar is 2 seconds
  (`240 / bpm`), so an intro of 4 bars ends at 8 s. Ask the kid to listen to the join.
- Prefer WAV, OGG or FLAC for something that loops whole: MP3 adds a little silence at both ends.
- Only use music the game may use (made by the kid, CC0, or with a licence that allows it), and credit it.

## What it costs

QOA files are about 2.3 MB a minute (48 kHz stereo) and take about a third of the time OGG takes to decode on the
console. The tune that plays stays in memory, compressed. Browser builds download every tune before the game
starts, so keep a web game to a few minutes of music.
