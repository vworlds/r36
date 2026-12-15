#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <stdio.h>

int main(void)
{
    SDL_Window *window = NULL;
    SDL_Renderer *renderer = NULL;
    SDL_AudioStream *stream = NULL;
    SDL_Joystick *joystick = NULL;
    int status = 1;
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMEPAD)) {
        fprintf(stderr, "SDL_Init: %s\n", SDL_GetError());
        goto done;
    }
    printf("Video=%s Audio=%s\n", SDL_GetCurrentVideoDriver(), SDL_GetCurrentAudioDriver());
    if (!SDL_CreateWindowAndRenderer("R36 SDL3 smoke test", 640, 480, SDL_WINDOW_FULLSCREEN, &window, &renderer)) {
        fprintf(stderr, "Display: %s\n", SDL_GetError());
        goto done;
    }
    printf("Renderer=%s\n", SDL_GetRendererName(renderer));
    SDL_AudioSpec spec = { .format = SDL_AUDIO_S16, .channels = 1, .freq = 48000 };
    stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, NULL, NULL);
    if (stream) {
        static Sint16 samples[24000];
        for (int i = 0; i < (int)SDL_arraysize(samples); ++i)
            samples[i] = (i % 110 < 55) ? 1600 : -1600;
        if (!SDL_PutAudioStreamData(stream, samples, sizeof samples) || !SDL_ResumeAudioStreamDevice(stream))
            fprintf(stderr, "Audio playback: %s\n", SDL_GetError());
    } else {
        fprintf(stderr, "Audio open: %s\n", SDL_GetError());
    }
    int count = 0;
    SDL_JoystickID *ids = SDL_GetJoysticks(&count);
    for (int i = 0; i < count; ++i) {
        printf("Joystick %u: %s (gamepad=%d)\n", ids[i], SDL_GetJoystickNameForID(ids[i]), SDL_IsGamepad(ids[i]));
        if (!joystick) joystick = SDL_OpenJoystick(ids[i]);
    }
    SDL_free(ids);
    puts("Press buttons or move the sticks; Escape quits. Test ends after 30 seconds.");
    fflush(stdout);
    Uint64 stop = SDL_GetTicks() + 30000;
    int color = 40;
    while (SDL_GetTicks() < stop) {
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            if (e.type == SDL_EVENT_QUIT || (e.type == SDL_EVENT_KEY_DOWN && e.key.key == SDLK_ESCAPE)) goto finished;
            if (e.type == SDL_EVENT_JOYSTICK_BUTTON_DOWN) {
                printf("Button %d\n", e.jbutton.button);
                color = (color + 40) % 256;
                fflush(stdout);
            } else if (e.type == SDL_EVENT_JOYSTICK_AXIS_MOTION && SDL_abs(e.jaxis.value) > 10000) {
                printf("Axis %d value=%d\n", e.jaxis.axis, e.jaxis.value);
                fflush(stdout);
            }
        }
        SDL_SetRenderDrawColor(renderer, 20, color, 130, 255);
        SDL_RenderClear(renderer);
        SDL_SetRenderDrawColor(renderer, 250, 250, 250, 255);
        SDL_RenderDebugText(renderer, 16, 16, "R36 SDL3 - press gamepad buttons");
        SDL_RenderPresent(renderer);
        SDL_Delay(16);
    }
finished:
    status = stream && joystick ? 0 : 1;
done:
    if (joystick) SDL_CloseJoystick(joystick);
    if (stream) SDL_DestroyAudioStream(stream);
    if (renderer) SDL_DestroyRenderer(renderer);
    if (window) SDL_DestroyWindow(window);
    SDL_Quit();
    return status;
}
