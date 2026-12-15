// batch.c - draw many copies of a mesh in one GPU call (instancing), with simple sun + ambient light and fog.
// On the console's Mali GPU this is what makes 3D fast: see spikes/SPIKES.md (S8, S9).
#include "r36_internal.h"
#include "rlgl.h"

#include <stdio.h>
#include <stdlib.h>

#if defined(R36_TARGET_DESKTOP)
#define GLSL_VERSION "#version 330\n"
#else
#define GLSL_VERSION "#version 300 es\n"
#endif

static const char *VS = GLSL_VERSION
    "in vec3 vertexPosition; in vec2 vertexTexCoord; in vec3 vertexNormal;\n"
    "in mat4 instanceTransform; in vec4 instanceColor;\n"
    "uniform mat4 mvp;\n"
    "out vec3 vWorld; out vec3 vNormal; out vec2 vUV; out vec4 vColor;\n"
    "void main() {\n"
    "  vec4 w = instanceTransform * vec4(vertexPosition, 1.0);\n"
    "  vWorld = w.xyz; vNormal = mat3(instanceTransform) * vertexNormal;\n"
    "  vUV = vertexTexCoord; vColor = instanceColor; gl_Position = mvp * w;\n"
    "}\n";

// Fragment shader. "HP " marks values that need full precision (texture coordinates, positions): with 16-bit
// floats they jitter from frame to frame and large textured surfaces shimmer on the console's Mali GPU.
static const char *FS_BODY =
    "in HP vec3 vWorld; in vec3 vNormal; in HP vec2 vUV; in vec4 vColor;\n"
    "uniform sampler2D texture0; uniform HP vec3 viewPos;\n"
    "uniform vec3 sunDir; uniform vec3 sunColor; uniform vec3 ambient; uniform vec3 fogColor; uniform vec2 fogRange;\n"
    "out vec4 finalColor;\n"
    "void main() {\n"
    "  vec4 tex = texture(texture0, vUV);\n"
    "  vec3 base = vColor.rgb * tex.rgb;\n"
    "  vec3 n = normalize(vNormal);\n"
    "  float h = n.y * 0.5 + 0.5;\n"
    "  vec3 amb = mix(ambient * 0.35, ambient, h) * 0.65;\n"
    "  float d = max(dot(n, sunDir), 0.0);\n"
    "  HP vec3 toEye = viewPos - vWorld;\n"
    "  vec3 V = normalize(toEye); vec3 H = normalize(sunDir + V);\n"
    "  float spec = pow(max(dot(n, H), 0.0), 16.0) * 0.12;\n"
    "  vec3 c = base * (amb + d * sunColor) + spec;\n"
    "  c = c / (c + vec3(0.55)) * 1.55;\n"
    "  float f = fogRange.y > fogRange.x ? clamp((length(toEye) - fogRange.x) / (fogRange.y - fogRange.x), 0.0, 1.0) : 0.0;\n"
    "  finalColor = vec4(mix(c, fogColor, f), vColor.a * tex.a);\n"
    "}\n";

// 0 = all mediump, 1 = mediump with highp coordinates (default), 2 = all highp.
static int precisionMode = 1;

static const char *BuildFS(void) {
    static char out[4096];
    const char *header = precisionMode == 2 ? "precision highp float;\n" : "precision mediump float;\n";
    const char *hp = precisionMode == 0 ? "" : "highp ";
    size_t n = (size_t)snprintf(out, sizeof out, "%s%s", GLSL_VERSION, header);
    for (const char *p = FS_BODY; *p && n < sizeof out - 8; p++) {
        if (p[0] == 'H' && p[1] == 'P' && p[2] == ' ') {
            n += (size_t)snprintf(out + n, sizeof out - n, "%s", hp);
            p += 2;
        } else {
            out[n++] = *p;
        }
    }
    out[n] = 0;
    return out;
}

typedef struct { float16 m; float c[4]; } Instance;

struct R36Batch {
    Mesh mesh;
    Texture2D texture;
    bool isStatic;
    Instance *items;
    int count, cap;
    unsigned int vbo[3];
    int vboCap;
    bool dirty;
    long uploadedFrame;
    unsigned int current;
};

static Shader shader;
static int locTransform = -1, locColor = -1, locMvp, locTexture, locView, locSun, locSunColor, locAmbient, locFog,
           locFogRange;
static Vector3 sunDir = {-0.37f, 0.80f, 0.37f};
static Vector3 sunColor = {1.0f, 0.95f, 0.84f}, ambientColor = {0.85f, 0.93f, 1.0f};
static Vector3 fogColor = {0.58f, 0.73f, 0.82f};
static Vector2 fogRange = {0, 0};

static Vector3 ColorToVec3(Color c) { return (Vector3){c.r / 255.0f, c.g / 255.0f, c.b / 255.0f}; }

void R36SetLight(Vector3 direction, Color sun, Color ambient) {
    sunDir = Vector3Normalize(direction);
    sunColor = ColorToVec3(sun);
    ambientColor = ColorToVec3(ambient);
}

void R36SetFog(Color color, float start, float end) {
    fogColor = ColorToVec3(color);
    fogRange = (Vector2){start, end};
}

static void EnsureShader(void) {
    if (shader.id) return;
    shader = LoadShaderFromMemory(VS, BuildFS());
    locTransform = GetShaderLocationAttrib(shader, "instanceTransform");
    locColor = GetShaderLocationAttrib(shader, "instanceColor");
    locMvp = GetShaderLocation(shader, "mvp");
    locTexture = GetShaderLocation(shader, "texture0");
    locView = GetShaderLocation(shader, "viewPos");
    locSun = GetShaderLocation(shader, "sunDir");
    locSunColor = GetShaderLocation(shader, "sunColor");
    locAmbient = GetShaderLocation(shader, "ambient");
    locFog = GetShaderLocation(shader, "fogColor");
    locFogRange = GetShaderLocation(shader, "fogRange");
    if (locTransform < 0 || locColor < 0) R36Log("batch shader: missing instance attributes (shader failed?)");
}

R36Batch *R36BatchCreate(Mesh mesh, bool isStatic) {
    EnsureShader();
    R36Batch *b = (R36Batch *)MemAlloc(sizeof(R36Batch));
    b->mesh = mesh;
    b->isStatic = isStatic;
    b->uploadedFrame = -1;
    if (mesh.vaoId == 0) R36Log("R36BatchCreate: the mesh is not uploaded (call UploadMesh first)");
    return b;
}

void R36BatchAdd(R36Batch *b, Matrix m, Color c) {
    if (!b) return;
    if (b->count == b->cap) {
        b->cap = b->cap ? b->cap * 2 : 64;
        b->items = (Instance *)MemRealloc(b->items, b->cap * sizeof(Instance));
    }
    Instance *in = &b->items[b->count++];
    in->m = MatrixToFloatV(m);
    in->c[0] = c.r / 255.0f;
    in->c[1] = c.g / 255.0f;
    in->c[2] = c.b / 255.0f;
    in->c[3] = c.a / 255.0f;
    b->dirty = true;
}

void R36BatchClear(R36Batch *b) {
    if (!b) return;
    b->count = 0;
    b->dirty = true;
}

void R36BatchSetTexture(R36Batch *b, Texture2D texture) { if (b) b->texture = texture; }
int R36BatchCount(const R36Batch *b) { return b ? b->count : 0; }

static void Upload(R36Batch *b) {
    int rings = b->isStatic ? 1 : 3;
    if (b->vbo[0] == 0 || b->count > b->vboCap) {
        for (int i = 0; i < 3; i++) {
            if (b->vbo[i]) rlUnloadVertexBuffer(b->vbo[i]);
            b->vbo[i] = 0;
        }
        b->vboCap = b->cap;
        for (int i = 0; i < rings; i++) b->vbo[i] = rlLoadVertexBuffer(NULL, b->vboCap * (int)sizeof(Instance), true);
        b->dirty = true;
        b->uploadedFrame = -1;
    }
    long frame = R36FrameCount();
    if (b->isStatic) {
        b->current = b->vbo[0];
        if (b->dirty) rlUpdateVertexBuffer(b->current, b->items, b->count * (int)sizeof(Instance), 0);
    } else if (b->uploadedFrame != frame || b->dirty) {
        // Per-frame data goes to a buffer the GPU is not still reading (ring of 3): no stalls.
        b->current = b->vbo[frame % 3];
        rlUpdateVertexBuffer(b->current, b->items, b->count * (int)sizeof(Instance), 0);
        b->uploadedFrame = frame;
    }
    b->dirty = false;
}

void R36BatchDraw(R36Batch *b) {
    if (!b || b->count == 0 || b->mesh.vaoId == 0 || locTransform < 0) return;
    rlDrawRenderBatchActive();   // flush raylib's own pending shapes first
    Upload(b);

    Matrix view = rlGetMatrixModelview();
    Matrix inv = MatrixInvert(view);
    Vector3 viewPos = {inv.m12, inv.m13, inv.m14};
    Matrix mvp = MatrixMultiply(view, rlGetMatrixProjection());

    rlEnableShader(shader.id);
    rlSetUniformMatrix(locMvp, mvp);
    rlSetUniform(locView, &viewPos, SHADER_UNIFORM_VEC3, 1);
    rlSetUniform(locSun, &sunDir, SHADER_UNIFORM_VEC3, 1);
    rlSetUniform(locSunColor, &sunColor, SHADER_UNIFORM_VEC3, 1);
    rlSetUniform(locAmbient, &ambientColor, SHADER_UNIFORM_VEC3, 1);
    rlSetUniform(locFog, &fogColor, SHADER_UNIFORM_VEC3, 1);
    rlSetUniform(locFogRange, &fogRange, SHADER_UNIFORM_VEC2, 1);
    int slot = 0;
    rlActiveTextureSlot(0);
    rlEnableTexture(b->texture.id ? b->texture.id : rlGetTextureIdDefault());
    rlSetUniform(locTexture, &slot, SHADER_UNIFORM_INT, 1);

    rlEnableVertexArray(b->mesh.vaoId);
    rlEnableVertexBuffer(b->current);
    for (int i = 0; i < 4; i++) {
        rlEnableVertexAttribute(locTransform + i);
        rlSetVertexAttribute(locTransform + i, 4, RL_FLOAT, 0, sizeof(Instance), i * 4 * (int)sizeof(float));
        rlSetVertexAttributeDivisor(locTransform + i, 1);
    }
    rlEnableVertexAttribute(locColor);
    rlSetVertexAttribute(locColor, 4, RL_FLOAT, 0, sizeof(Instance), 16 * (int)sizeof(float));
    rlSetVertexAttributeDivisor(locColor, 1);

    if (b->mesh.indices) rlDrawVertexArrayElementsInstanced(0, b->mesh.triangleCount * 3, 0, b->count);
    else rlDrawVertexArrayInstanced(0, b->mesh.vertexCount, b->count);

    // Leave the mesh's vertex array as raylib expects it (so DrawMesh still works with this mesh).
    for (int i = 0; i < 5; i++) {
        int loc = i < 4 ? locTransform + i : locColor;
        rlSetVertexAttributeDivisor(loc, 0);
        rlDisableVertexAttribute(loc);
    }
    rlDisableVertexArray();
    rlDisableVertexBuffer();
    rlDisableTexture();
    rlDisableShader();
}

void R36BatchFree(R36Batch *b) {
    if (!b) return;
    for (int i = 0; i < 3; i++) if (b->vbo[i]) rlUnloadVertexBuffer(b->vbo[i]);
    UnloadMesh(b->mesh);
    MemFree(b->items);
    MemFree(b);
}

// Debugging aid (not in r36.h): switch the fragment shader precision, see precisionMode.
void R36BatchDebugSetPrecision(int mode) {
    precisionMode = mode;
    if (shader.id) UnloadShader(shader);
    shader = (Shader){0};
    EnsureShader();
    R36Log("batch shader precision mode %d", mode);
}

void R36BatchSystemClose(void) {
    if (shader.id) UnloadShader(shader);
    shader = (Shader){0};
}
