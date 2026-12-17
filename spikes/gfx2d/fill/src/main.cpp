// GPU limits of the console for 2D: full-screen fill (solid and blended), depth-skipped overdraw, small cells vs
// big quads, and render-target switches. Run with R36_NOVSYNC=1 to see times under 16.7 ms.
#include <cstdio>
#include <cstring>

#include "common/bench.h"
#include "r36.h"
#include "rlgl.h"

#if defined(R36_TARGET_CONSOLE) || defined(R36_TARGET_WEB)
extern "C" const unsigned char *glGetString(unsigned int);
#endif

struct Test { const char *name; int kind, n; };
// kinds: 0 solid quads (no blending), 1 blended quads (alpha 0.5), 2 blended quads with a texture,
// 3 solid quads with depth, back to front, 4 same front to back (early depth test skips hidden pixels),
// 5 render-target switches (n per frame, small draw in each), 6 full screen as 64x64 cells, blended
static const Test TESTS[] = {
    {"clear only", 0, 0},
    {"solid x1", 0, 1}, {"solid x2", 0, 2}, {"solid x4", 0, 4}, {"solid x8", 0, 8},
    {"blend x1", 1, 1}, {"blend x2", 1, 2}, {"blend x4", 1, 4}, {"blend x8", 1, 8},
    {"blend tex x4", 2, 4},
    {"depth b2f x8", 3, 8}, {"depth f2b x8", 4, 8},
    {"cells64 blend x4", 6, 4},
    {"rt switch x2", 5, 2}, {"rt switch x8", 5, 8}, {"rt switch x16", 5, 16},
};
static const int COUNT = sizeof TESTS / sizeof TESTS[0];
static int cur;
static double started, sum;
static int frames;
static Texture2D tex;
static RenderTexture2D rt;

static void Quad(unsigned id, float x, float y, float w, float h, float z, Color c) {
    rlSetTexture(id);
    rlBegin(RL_QUADS);
    rlColor4ub(c.r, c.g, c.b, c.a);
    rlTexCoord2f(0, 0); rlVertex3f(x, y, z);
    rlTexCoord2f(0, 1); rlVertex3f(x, y + h, z);
    rlTexCoord2f(1, 1); rlVertex3f(x + w, y + h, z);
    rlTexCoord2f(1, 0); rlVertex3f(x + w, y, z);
    rlEnd();
}

static void Init() {
#if defined(R36_TARGET_CONSOLE) || defined(R36_TARGET_WEB)
    const char *ext = (const char *)glGetString(0x1F03);
    printf("GL renderer: %s\nGL version: %s\n", glGetString(0x1F01), glGetString(0x1F02));
    const char *want[] = {"GL_EXT_disjoint_timer_query", "GL_EXT_discard_framebuffer", "GL_EXT_shader_framebuffer_fetch",
                          "GL_ARM_shader_framebuffer_fetch", "GL_EXT_multisampled_render_to_texture",
                          "GL_OES_depth24", "GL_EXT_texture_storage", "GL_KHR_debug", "GL_ARM_rgba8"};
    for (const char *w : want) printf("EXT %-40s %s\n", w, ext && strstr(ext, w) ? "yes" : "no");
#endif
    Image img = GenImageChecked(1024, 768, 32, 32, Color{200, 100, 50, 200}, Color{50, 100, 200, 128});
    tex = LoadTextureFromImage(img);
    UnloadImage(img);
    rt = LoadRenderTexture(256, 256);
    started = GetTime();
}

static void Update(float dt) {
    double el = GetTime() - started;
    if (el > 1) { sum += dt; frames++; }
    if (el > 4) {
        printf("FILL %-18s %6.2f ms\n", TESTS[cur].name, sum / frames * 1000);
        fflush(stdout);
        if (++cur == COUNT) { printf("FILL done\n"); fflush(stdout); cur = 0; }
        started = GetTime(); sum = 0; frames = 0;
    }
}

static void Draw() {
    const Test &t = TESTS[cur];
    unsigned white = rlGetTextureIdDefault();
    if (t.kind == 5) {   // render-target switches: each one draws a little into a 256x256 texture
        for (int i = 0; i < t.n; i++) {
            BeginTextureMode(rt);
            DrawRectangle(i * 10, 10, 20, 20, RED);
            EndTextureMode();
        }
    }
    ClearBackground(DARKGRAY);
    rlDrawRenderBatchActive();
    if (t.kind == 0 || t.kind == 3 || t.kind == 4) rlDisableColorBlend();
    if (t.kind == 3 || t.kind == 4) { rlEnableDepthTest(); rlEnableDepthMask(); }
    for (int i = 0; i < t.n; i++) {
        int k = t.kind == 4 ? i : t.n - 1 - i;   // front to back when kind 4
        float z = -0.1f - 0.1f * (float)k;
        Color c = {(unsigned char)(40 + i * 25), 120, (unsigned char)(200 - i * 20), (unsigned char)(t.kind == 1 || t.kind == 2 || t.kind == 6 ? 128 : 255)};
        if (t.kind == 6) {
            for (int y = 0; y < 768; y += 64)
                for (int x = 0; x < 1024; x += 64) Quad(white, (float)x, (float)y, 64, 64, -0.5f, c);
        } else if (t.kind == 2) {
            Quad(tex.id, 0, 0, 1024, 768, -0.5f, c);
        } else if (t.kind != 5) {
            Quad(white, 0, 0, 1024, 768, z, c);
        }
    }
    if (t.kind == 5) DrawTexture(rt.texture, 0, 0, WHITE);
    rlDrawRenderBatchActive();
    rlEnableColorBlend();
    rlDisableDepthTest();
    DrawText(t.name, 20, 20, 30, WHITE);
}

int main() { return R36Run(R36Game{.title = "gfx2d fill", .init = Init, .update = Update, .draw = Draw}); }
