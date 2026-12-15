// football.c — raylib spike: the rey-silbato-like first-person match, one source for
// Linux desktop (GLFW), R36 (DRM/KMS + GLES3) and web (Emscripten + WebGL2).
// Batched: DrawMeshInstanced grouped by (mesh, colour), indexed meshes, render-to-texture upscale.
// Controls: A / Space / click / tap = next 3D resolution. Start+Select (or Esc) quits.
// Bench: `football bench` (or ?bench on the web) cycles resolutions and prints RESULT lines.
#include "raylib.h"
#include "raymath.h"
#include "rlgl.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#if defined(PLATFORM_WEB)
#include <emscripten/emscripten.h>
#endif

#if defined(GRAPHICS_API_OPENGL_33) || defined(PLATFORM_DESKTOP_GLFW) || defined(PLATFORM_DESKTOP)
#define GLSL_HEADER "#version 330\n"
#else
#define GLSL_HEADER "#version 300 es\nprecision mediump float;\n"
#endif

static const char *VS = GLSL_HEADER
  "in vec3 vertexPosition; in vec2 vertexTexCoord; in vec3 vertexNormal; in mat4 instanceTransform; in vec4 instanceColor;\n"
  "uniform mat4 mvp; out vec3 vW; out vec3 vN; out vec2 vUV; out vec4 vC;\n"
  "void main(){ vec4 w = instanceTransform*vec4(vertexPosition,1.0); vW=w.xyz;\n"
  "  vN = mat3(instanceTransform)*vertexNormal; vUV = vertexTexCoord; vC = instanceColor; gl_Position = mvp*w; }\n";
static const char *FS = GLSL_HEADER
  "in vec3 vW; in vec3 vN; in vec2 vUV; in vec4 vC; uniform sampler2D texture0; uniform vec4 colDiffuse; uniform vec3 viewPos;\n"
  "out vec4 finalColor;\n"
  "void main(){ vec3 n=normalize(vN); vec3 base=vC.rgb*colDiffuse.rgb*texture(texture0,vUV).rgb;\n"
  "  vec3 L=normalize(vec3(-35.0,75.0,35.0)); float h=n.y*0.5+0.5;\n"
  "  vec3 amb=mix(vec3(0.27,0.39,0.22),vec3(0.85,0.93,1.0),h)*0.65;\n"
  "  float d=max(dot(n,L),0.0); vec3 V=normalize(viewPos-vW); vec3 H=normalize(L+V);\n"
  "  float s=pow(max(dot(n,H),0.0),16.0)*0.12;\n"
  "  vec3 c=base*(amb+d*vec3(1.0,0.95,0.84))+s; c=c/(c+vec3(0.55))*1.55;\n"
  "  float f=clamp((length(viewPos-vW)-160.0)/150.0,0.0,1.0);\n"
  "  finalColor=vec4(mix(c,vec3(0.58,0.73,0.82),f),1.0); }\n";

// ------------------------------------------------------------------ meshes
static Mesh LatheMesh(int np, const float (*pr)[4], int radial) {
  Mesh m = {0};
  m.vertexCount = np * (radial + 1);
  m.triangleCount = (np - 1) * radial * 2;
  m.vertices = MemAlloc(m.vertexCount * 3 * sizeof(float));
  m.normals = MemAlloc(m.vertexCount * 3 * sizeof(float));
  m.indices = MemAlloc(m.triangleCount * 3 * sizeof(unsigned short));
  int v = 0;
  for (int i = 0; i < np; i++)
    for (int s = 0; s <= radial; s++) {
      float a = 2 * PI * s / radial;
      m.vertices[v * 3] = pr[i][0] * cosf(a); m.vertices[v * 3 + 1] = pr[i][1]; m.vertices[v * 3 + 2] = pr[i][0] * sinf(a);
      m.normals[v * 3] = pr[i][2] * cosf(a); m.normals[v * 3 + 1] = pr[i][3]; m.normals[v * 3 + 2] = pr[i][2] * sinf(a);
      v++;
    }
  int k = 0;
  for (int i = 0; i < np - 1; i++)
    for (int s = 0; s < radial; s++) {
      unsigned short a = i * (radial + 1) + s, b = (i + 1) * (radial + 1) + s;
      m.indices[k++] = a; m.indices[k++] = b + 1; m.indices[k++] = b;
      m.indices[k++] = a; m.indices[k++] = a + 1; m.indices[k++] = b + 1;
    }
  UploadMesh(&m, false);
  return m;
}
static Mesh CapsuleMesh(float r, float len, int capSeg, int radial) {
  float pr[64][4]; int n = 0;
  for (int i = 0; i <= capSeg; i++) { float a = -PI / 2 + i * (PI / 2) / capSeg; pr[n][0] = r * cosf(a); pr[n][1] = -len / 2 + r * sinf(a); pr[n][2] = cosf(a); pr[n][3] = sinf(a); n++; }
  for (int i = 0; i <= capSeg; i++) { float a = i * (PI / 2) / capSeg; pr[n][0] = r * cosf(a); pr[n][1] = len / 2 + r * sinf(a); pr[n][2] = cosf(a); pr[n][3] = sinf(a); n++; }
  return LatheMesh(n, (const float (*)[4])pr, radial);
}
static Mesh SphereMesh(float r, int ws, int hs, float frac) {
  float pr[64][4]; int n = 0;
  for (int i = 0; i <= hs; i++) { float a = PI / 2 - i * (PI * frac) / hs; pr[n][0] = r * cosf(a); pr[n][1] = r * sinf(a); pr[n][2] = cosf(a); pr[n][3] = sinf(a); n++; }
  return LatheMesh(n, (const float (*)[4])pr, ws);
}

enum { M_BOX, M_TORSO, M_THIGH, M_SHIN, M_UPARM, M_FOREARM, M_HEAD, M_HAIR, M_BALL, M_PITCH, M_LINES, M_COUNT };
static Mesh meshes[M_COUNT];
static Shader shader;
static int viewPosLoc;
static Texture2D pitchTex;

// ------------------------------------------------------------------ instance groups keyed by (mesh, colour)
typedef struct { float16 m; float c[4]; } Inst;   // per-instance data: transform + colour
typedef struct { int mesh; Inst *in; int n, cap; int isStatic; unsigned int vbo, ring[3]; int vboCap, uploaded, uploadedFrame; } Group;
static int frameCounter;
static Group groups[32]; static int ngroups;
static int instColorLoc;
static Group *GetGroup(int mesh, int isStatic) {
  for (int i = 0; i < ngroups; i++) if (groups[i].mesh == mesh && groups[i].isStatic == isStatic) return &groups[i];
  Group *g = &groups[ngroups++];
  memset(g, 0, sizeof *g); g->mesh = mesh; g->isStatic = isStatic;
  return g;
}
static void Put(int mesh, Color c, Matrix m, int isStatic) {
  Group *g = GetGroup(mesh, isStatic);
  if (g->n == g->cap) { g->cap = g->cap ? g->cap * 2 : 32; g->in = MemRealloc(g->in, g->cap * sizeof(Inst)); }
  Inst *in = &g->in[g->n++];
  in->m = MatrixToFloatV(m); in->c[0] = c.r / 255.f; in->c[1] = c.g / 255.f; in->c[2] = c.b / 255.f; in->c[3] = 1;
}
// One instanced draw per mesh, persistent instance buffers (ring of 3 for per-frame data).
static void DrawGroup(Group *g) {
  Mesh mesh = meshes[g->mesh];
  int nring = g->isStatic ? 1 : 3;
  if (g->ring[0] == 0 || g->n > g->vboCap) {
    for (int i = 0; i < 3; i++) if (g->ring[i]) { rlUnloadVertexBuffer(g->ring[i]); g->ring[i] = 0; }
    g->vboCap = g->cap;
    for (int i = 0; i < nring; i++) g->ring[i] = rlLoadVertexBuffer(NULL, g->vboCap * sizeof(Inst), true);
    g->uploaded = 0; g->uploadedFrame = -1;
  }
  if (g->isStatic) { g->vbo = g->ring[0]; if (!g->uploaded) { rlUpdateVertexBuffer(g->vbo, g->in, g->n * sizeof(Inst), 0); g->uploaded = 1; } }
  else if (g->uploadedFrame != frameCounter) {
    g->vbo = g->ring[frameCounter % 3]; rlUpdateVertexBuffer(g->vbo, g->in, g->n * sizeof(Inst), 0); g->uploadedFrame = frameCounter;
  }
  rlEnableShader(shader.id);
  float white[4] = {1, 1, 1, 1};
  rlSetUniform(shader.locs[SHADER_LOC_COLOR_DIFFUSE], white, SHADER_UNIFORM_VEC4, 1);
  rlSetUniformMatrix(shader.locs[SHADER_LOC_MATRIX_MVP], MatrixMultiply(rlGetMatrixModelview(), rlGetMatrixProjection()));
  int zero = 0;
  rlActiveTextureSlot(0);
  rlEnableTexture(g->mesh == M_PITCH ? pitchTex.id : rlGetTextureIdDefault());
  rlSetUniform(shader.locs[SHADER_LOC_MAP_DIFFUSE], &zero, SHADER_UNIFORM_INT, 1);
  rlEnableVertexArray(mesh.vaoId);
  rlEnableVertexBuffer(g->vbo);
  int loc = shader.locs[SHADER_LOC_VERTEX_INSTANCETRANSFORM];
  for (int i = 0; i < 4; i++) {
    rlEnableVertexAttribute(loc + i);
    rlSetVertexAttribute(loc + i, 4, RL_FLOAT, 0, sizeof(Inst), i * 4 * sizeof(float));
    rlSetVertexAttributeDivisor(loc + i, 1);
  }
  rlEnableVertexAttribute(instColorLoc);
  rlSetVertexAttribute(instColorLoc, 4, RL_FLOAT, 0, sizeof(Inst), 16 * sizeof(float));
  rlSetVertexAttributeDivisor(instColorLoc, 1);
  if (mesh.indices) rlDrawVertexArrayElementsInstanced(0, mesh.triangleCount * 3, 0, g->n);
  else rlDrawVertexArrayInstanced(0, mesh.vertexCount, g->n);
  rlDisableVertexArray(); rlDisableVertexBuffer(); rlDisableTexture(); rlDisableShader();
}
static Color Hex(const char *h) { unsigned v = (unsigned)strtoul(h + 1, NULL, 16); return (Color){(v >> 16) & 255, (v >> 8) & 255, v & 255, 255}; }
// raylib matrices: MatrixMultiply(a, b) applies a first, then b.
static Matrix TS(float x, float y, float z, float sx, float sy, float sz) { return MatrixMultiply(MatrixScale(sx, sy, sz), MatrixTranslate(x, y, z)); }
static void SBox(float x, float y, float z, float w, float h, float d, const char *c) { Put(M_BOX, Hex(c), TS(x, y, z, w, h, d), 1); }

// pitch markings and nets as 3D line segments (rlgl batches them into one draw)
typedef struct { Vector3 a, b; } Seg;
static Seg segs[6000]; static int nsegs;
static void Poly(const Vector3 *p, int n) { for (int i = 0; i + 1 < n; i++) segs[nsegs++] = (Seg){p[i], p[i + 1]}; }
static void RectLine(float x1, float z1, float x2, float z2) { Vector3 p[5] = {{x1, .035f, z1}, {x2, .035f, z1}, {x2, .035f, z2}, {x1, .035f, z2}, {x1, .035f, z1}}; Poly(p, 5); }
static void ArcLine(float x, float z, float r, float a0, float a1) { Vector3 p[97]; for (int i = 0; i < 97; i++) { float a = a0 + i / 96.f * (a1 - a0); p[i] = (Vector3){x + cosf(a) * r, .04f, z + sinf(a) * r}; } Poly(p, 97); }

static int ncrowd;
static void BuildStadium(void) {
  SBox(0, -.6f, 0, 175, 1, 125, "#354c48");
  RectLine(-52.5f, -34, 52.5f, 34);
  { Vector3 p[2] = {{0, .04f, -34}, {0, .04f, 34}}; Poly(p, 2); }
  ArcLine(0, 0, 9.15f, 0, 2 * PI); ArcLine(0, 0, .22f, 0, 2 * PI);
  for (int side = -1; side <= 1; side += 2) {
    RectLine(side * 52.5f, -20.16f, side * 36, 20.16f); RectLine(side * 52.5f, -9.16f, side * 47, 9.16f);
    ArcLine(side * 41.5f, 0, .25f, 0, 2 * PI);
    ArcLine(side * 41.5f, 0, 9.15f, side < 0 ? -1 : PI - 1, side < 0 ? 1 : PI + 1);
    float gx = side * 52.5f;
    SBox(gx, 1.8f, -4.5f, .18f, 3.6f, .18f, "#ffffff"); SBox(gx, 1.8f, 4.5f, .18f, 3.6f, .18f, "#ffffff");
    SBox(gx, 3.6f, 0, .18f, .18f, 9.2f, "#ffffff"); SBox(gx + side * 2.4f, 3.3f, 0, .12f, .12f, 9, "#dce7df");
    for (float z = -4.5f; z <= 4.5f; z += .5f) { Vector3 p[3] = {{side * 54.9f, .1f, z}, {side * 54.9f, 3.3f, z}, {side * 52.5f, 3.6f, z}}; Poly(p, 3); }
    for (float y = .1f; y <= 3.4f; y += .4f) { Vector3 p[2] = {{side * 54.9f, y, -4.5f}, {side * 54.9f, y, 4.5f}}; Poly(p, 2); }
  }
  const char *palette[5] = {"#edca39", "#254c77", "#d95043", "#b6d4d8", "#e5ebe0"};
  for (int side = -1; side <= 1; side += 2) {
    for (int row = 0; row < 10; row++) {
      float z = side * (44 + row * 1.5f);
      SBox(0, row * .85f, z, 145, .9f, 1.6f, row % 2 ? "#2f4358" : "#3e5367");
      for (float x = -70; x < 70; x += 1.2f) { Put(M_BOX, Hex(palette[(ncrowd * 7 + row) % 5]), TS(x, row * .85f + 1, z, .5f, .85f, .5f), 1); ncrowd++; }
    }
    SBox(0, 10, side * 53, 150, .8f, 23, "#172c42");
    for (int x = -50; x <= 50; x += 25) { SBox(x, 7, side * 47, .35f, 14, .35f, "#e1e8e9"); SBox(x, 14, side * 47, 5, 1, 1, "#f5fcff"); }
    for (int x = -48; x <= 48; x += 24) SBox(x, .8f, side * 39, 23.5f, 1.6f, .4f, "#13273e");
    float bx = side * 20, bz = 41;
    SBox(bx, 1.6f, bz, 15, 3.2f, 3, "#213c55"); SBox(bx, 3.5f, bz, 16, .3f, 4, "#739dad");
    for (int i = 0; i < 7; i++) SBox(bx - 6 + i * 2, 1, bz - 1.6f, 1.1f, 1, .7f, "#83a4b3");
  }
  Put(M_PITCH, WHITE, MatrixIdentity(), 1);
  // pitch markings and nets as one static mesh of thin quads (flat on the ground, upright for the nets)
  Mesh lm = {0}; lm.vertexCount = nsegs * 6; lm.triangleCount = nsegs * 2;
  lm.vertices = MemAlloc(lm.vertexCount * 3 * sizeof(float)); lm.normals = MemAlloc(lm.vertexCount * 3 * sizeof(float));
  for (int i = 0; i < nsegs; i++) {
    Vector3 a = segs[i].a, b = segs[i].b; float w = .06f;
    Vector3 d = Vector3Subtract(b, a); float l = sqrtf(d.x * d.x + d.z * d.z);
    Vector3 o = l > 1e-4f ? (Vector3){-d.z / l * w, 0, d.x / l * w} : (Vector3){w, 0, 0};
    Vector3 q[6] = {Vector3Subtract(a, o), Vector3Add(a, o), Vector3Add(b, o), Vector3Subtract(a, o), Vector3Add(b, o), Vector3Subtract(b, o)};
    for (int k = 0; k < 6; k++) { float *v = &lm.vertices[(i * 6 + k) * 3], *n = &lm.normals[(i * 6 + k) * 3]; v[0] = q[k].x; v[1] = q[k].y; v[2] = q[k].z; n[0] = 0; n[1] = 1; n[2] = 0; }
  }
  UploadMesh(&lm, false); meshes[M_LINES] = lm;
  Put(M_LINES, (Color){242, 245, 222, 255}, MatrixIdentity(), 1);
}

static Texture2D MakePitchTexture(void) {
  int W = 1024, H = 512;
  Color *px = MemAlloc(W * H * sizeof(Color));
  for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
    float g = ((x * 14 / W) % 2) ? 0.93f : 1.04f;
    px[y * W + x] = (Color){(unsigned char)(0x36 * g), (unsigned char)fminf(255, 0x85 * g), (unsigned char)(0x4a * g), 255};
  }
  unsigned seed = 13;
  for (int i = 0; i < 45000; i++) {
    seed = seed * 1103515245u + 12345u; int x = (seed >> 8) % W; seed = seed * 1103515245u + 12345u; int y = (seed >> 8) % (H - 1);
    for (int k = 0; k < 2; k++) { Color *p = &px[(y + k) * W + x]; int d = i % 2 ? 6 : -8;
      p->r = (unsigned char)Clamp(p->r + d, 0, 255); p->g = (unsigned char)Clamp(p->g + d, 0, 255); p->b = (unsigned char)Clamp(p->b + d, 0, 255); }
  }
  Image img = {px, W, H, 1, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8};
  Texture2D t = LoadTextureFromImage(img);
  GenTextureMipmaps(&t); SetTextureFilter(t, TEXTURE_FILTER_TRILINEAR);
  UnloadImage(img);
  return t;
}

// ------------------------------------------------------------------ people
typedef struct { float x, z, rot, phase, hx, hz; Color shirt, shorts, accent, skin, hair, boot; int striped; } Person;
static Person people[23];
static void PersonParts(const Person *p, float t) {
  Matrix base = MatrixMultiply(MatrixRotateY(p->rot), MatrixTranslate(p->x, fabsf(sinf(t * 8 + p->phase)) * .09f, p->z));
  float stride = sinf(t * 8 + p->phase) * .55f;
  Put(M_TORSO, p->shirt, MatrixMultiply(MatrixTranslate(0, 2.08f, 0), base), 0);
  Put(M_BOX, p->shorts, MatrixMultiply(TS(0, 1.45f, 0, .83f, .5f, .57f), base), 0);
  if (p->striped) {
    Put(M_BOX, p->accent, MatrixMultiply(TS(-.25f, 2.1f, .445f, .12f, .84f, .035f), base), 0);
    Put(M_BOX, p->accent, MatrixMultiply(TS(.12f, 2.1f, .445f, .12f, .84f, .035f), base), 0);
  }
  Put(M_HEAD, p->skin, MatrixMultiply(MatrixTranslate(0, 3.01f, 0), base), 0);
  Put(M_HAIR, p->hair, MatrixMultiply(MatrixTranslate(0, 3.1f, 0), base), 0);
  for (int side = -1; side <= 1; side += 2) {
    Matrix leg = MatrixMultiply(MatrixMultiply(MatrixRotateX(side < 0 ? stride : -stride), MatrixTranslate(side * .24f, 1.35f, 0)), base);
    Put(M_THIGH, p->skin, MatrixMultiply(MatrixTranslate(0, -.38f, 0), leg), 0);
    Put(M_SHIN, p->shirt, MatrixMultiply(MatrixTranslate(0, -.88f, 0), leg), 0);
    Put(M_BOX, p->boot, MatrixMultiply(TS(0, -1.19f, .13f, .34f, .2f, .63f), leg), 0);
    Matrix arm = MatrixMultiply(MatrixMultiply(MatrixRotateX((side < 0 ? -stride : stride) * .7f), MatrixTranslate(side * .57f, 2.45f, 0)), base);
    Put(M_UPARM, p->shirt, MatrixMultiply(MatrixTranslate(0, -.13f, 0), arm), 0);
    Put(M_FOREARM, p->skin, MatrixMultiply(MatrixTranslate(0, -.55f, 0), arm), 0);
  }
}

// ------------------------------------------------------------------ frame
static const int RES[4][2] = {{1024, 768}, {768, 576}, {640, 480}, {512, 384}};
static int resIndex = 2, bench = 0, repeat = 1;
static RenderTexture2D target;
static float simT;
static Vector2 ball;
static struct { int phase, frames, warm; double t, cpu; } B;
static double cpuAccum; static int cpuFrames; static double tBuild, tInst, tLines;

static void SetResolution(int i) {
  resIndex = i;
  if (target.id) UnloadRenderTexture(target);
  target = LoadRenderTexture(RES[i][0], RES[i][1]);
  SetTextureFilter(target.texture, TEXTURE_FILTER_BILINEAR);
}

static void Frame(void) {
  frameCounter++;
  float dt = GetFrameTime(); if (dt > 0.1f) dt = 0.1f;
  double c0 = GetTime();
  simT += dt; float t = simT;
  ball = (Vector2){sinf(t * .21f) * 40, sinf(t * .33f) * 22};
  for (int i = 0; i < 22; i++) {
    Person *p = &people[i];
    float tx = p->hx * .6f + ball.x * .4f + sinf(t * .5f + i) * 4, tz = p->hz * .7f + ball.y * .3f + cosf(t * .4f + i) * 4;
    float dx = tx - p->x, dz = tz - p->z, d = sqrtf(dx * dx + dz * dz);
    if (d > .05f) { float sp = fminf(d, 6 * dt); p->x += dx / d * sp; p->z += dz / d * sp; p->rot = atan2f(dx, dz); }
  }
  Person *ref = &people[22];
  ref->x = ball.x - 12 + sinf(t * .3f) * 3; ref->z = ball.y + 9;
  for (int i = 0; i < ngroups; i++) if (!groups[i].isStatic) groups[i].n = 0;
  for (int i = 0; i < 22; i++) PersonParts(&people[i], t);
  Put(M_BALL, (Color){255, 255, 245, 255}, MatrixTranslate(ball.x, .48f, ball.y), 0);
  double c1 = GetTime(); tBuild += c1 - c0;

  if (IsKeyPressed(KEY_SPACE) || IsMouseButtonPressed(MOUSE_BUTTON_LEFT) || IsGamepadButtonPressed(0, GAMEPAD_BUTTON_RIGHT_FACE_DOWN))
    SetResolution((resIndex + 1) % 4);

  Camera3D cam = {0};
  cam.position = (Vector3){ref->x, 3.0f, ref->z};
  cam.target = (Vector3){ball.x, .8f, ball.y};
  cam.up = (Vector3){0, 1, 0}; cam.fovy = 75; cam.projection = CAMERA_PERSPECTIVE;
  float vp[3] = {cam.position.x, cam.position.y, cam.position.z};
  SetShaderValue(shader, viewPosLoc, vp, SHADER_UNIFORM_VEC3);

  BeginTextureMode(target);
  for (int rep = 0; rep < repeat; rep++) {
    if (rep == 0) ClearBackground((Color){148, 187, 209, 255});
    BeginMode3D(cam);
    double d0 = GetTime();
    rlDrawRenderBatchActive();
    for (int i = 0; i < ngroups; i++) if (groups[i].n) DrawGroup(&groups[i]);
    rlDrawRenderBatchActive(); double d1 = GetTime(); tInst += d1 - d0;
    rlDrawRenderBatchActive(); tLines += GetTime() - d1;
    EndMode3D();
  }
  EndTextureMode();
  cpuAccum += GetTime() - c0; cpuFrames++;

  BeginDrawing();
  ClearBackground(BLACK);
  DrawTexturePro(target.texture, (Rectangle){0, 0, (float)target.texture.width, -(float)target.texture.height},
                 (Rectangle){0, 0, (float)GetScreenWidth(), (float)GetScreenHeight()}, (Vector2){0, 0}, 0, WHITE);
  DrawRectangleRounded((Rectangle){16, 16, 400, 88}, .2f, 8, (Color){13, 25, 38, 210});
  DrawText(TextFormat("RAY 0 : 0 DRA   %d fps", GetFPS()), 30, 26, 30, WHITE);
  DrawText(TextFormat("raylib 3D at %dx%d  (A/tap: change)", RES[resIndex][0], RES[resIndex][1]), 30, 68, 20, LIGHTGRAY);
  EndDrawing();

  if (bench) {
    if (++B.warm > 10) { B.frames++; B.t += dt; }
    if (B.t >= 6) {
      printf("RESULT res=%dx%d fps=%.1f cpu_ms=%.2f (build %.2f, instanced draws %.2f, lines %.2f) groups=%d repeat=%d\n", RES[resIndex][0], RES[resIndex][1], B.frames / B.t, cpuAccum / cpuFrames * 1000, tBuild / cpuFrames * 1000, tInst / cpuFrames * 1000, tLines / cpuFrames * 1000, ngroups, repeat); tBuild = tInst = tLines = 0;
      fflush(stdout);
      Image im = LoadImageFromTexture(target.texture); ImageFlipVertical(&im);
      ExportImage(im, TextFormat("football-%dx%d.png", RES[resIndex][0], RES[resIndex][1])); UnloadImage(im);
      B.frames = 0; B.t = 0; B.warm = 0; cpuAccum = 0; cpuFrames = 0;
      if (++B.phase >= 4) { bench = 0; printf("BENCH DONE\n"); fflush(stdout);
#if !defined(PLATFORM_WEB)
        CloseWindow(); exit(0);
#endif
      } else SetResolution(B.phase);
    }
  }
#if !defined(PLATFORM_WEB)
  if (IsGamepadButtonDown(0, GAMEPAD_BUTTON_MIDDLE_LEFT) && IsGamepadButtonDown(0, GAMEPAD_BUTTON_MIDDLE_RIGHT)) { CloseWindow(); exit(0); }
#endif
}

int main(int argc, char **argv) {
  for (int i = 1; i < argc; i++) if (strcmp(argv[i], "bench") == 0) bench = 1;
  if (getenv("R36_REPEAT")) repeat = atoi(getenv("R36_REPEAT"));
#if defined(PLATFORM_WEB)
  bench = EM_ASM_INT({ return location.search.indexOf('bench') >= 0 ? 1 : 0; });
#endif
  SetConfigFlags(FLAG_MSAA_4X_HINT * 0);
  InitWindow(1024, 768, "raylib football 3D");
  SetTargetFPS(bench ? 0 : 60);
  shader = LoadShaderFromMemory(VS, FS);
  shader.locs[SHADER_LOC_MATRIX_MVP] = GetShaderLocation(shader, "mvp");
  shader.locs[SHADER_LOC_VERTEX_INSTANCETRANSFORM] = GetShaderLocationAttrib(shader, "instanceTransform");
  instColorLoc = GetShaderLocationAttrib(shader, "instanceColor");
  viewPosLoc = GetShaderLocation(shader, "viewPos");
  meshes[M_BOX] = GenMeshCube(1, 1, 1);
  meshes[M_TORSO] = CapsuleMesh(.48f, .65f, 4, 10);
  meshes[M_THIGH] = CapsuleMesh(.15f, .53f, 4, 8);
  meshes[M_SHIN] = CapsuleMesh(.16f, .3f, 4, 8);
  meshes[M_UPARM] = CapsuleMesh(.15f, .22f, 4, 8);
  meshes[M_FOREARM] = CapsuleMesh(.12f, .48f, 4, 8);
  meshes[M_HEAD] = SphereMesh(.34f, 14, 12, 1);
  meshes[M_HAIR] = SphereMesh(.35f, 14, 8, .53f);
  meshes[M_BALL] = SphereMesh(.48f, 20, 14, 1);
  meshes[M_PITCH] = GenMeshPlane(116, 76, 1, 1);
  pitchTex = MakePitchTexture();
  BuildStadium();
  const char *kits[2][3] = {{"#c81d25", "#ffffff", "#ffffff"}, {"#1d4ed8", "#0f172a", "#facc15"}};
  const char *skins[3] = {"#c68c64", "#805039", "#e3b68c"}, *hairs[3] = {"#25201d", "#5b3525", "#b78b47"};
  for (int i = 0; i < 23; i++) {
    Person *p = &people[i]; int team = i % 2;
    const char **k = i == 22 ? (const char *[]){"#fff12d", "#17212e", "#17212e"} : kits[team];
    p->shirt = Hex(k[0]); p->shorts = Hex(k[1]); p->accent = Hex(k[2]);
    p->skin = Hex(skins[i % 3]); p->hair = Hex(hairs[i % 3]); p->boot = Hex("#18212b");
    p->striped = team == 0 && i != 22; p->phase = i * 1.7f;
    int slot = i / 2; p->hx = (team ? 1 : -1) * (8 + (slot % 4) * 10); p->hz = -25 + (slot * 13) % 50;
    p->x = p->hx; p->z = p->hz;
  }
  SetResolution(bench ? 0 : resIndex);
  Frame(); // creates the dynamic groups
  printf("scene: %d groups, %d crowd, %d line segments, bench=%d\n", ngroups, ncrowd, nsegs, bench);
  fflush(stdout);
#if defined(PLATFORM_WEB)
  emscripten_set_main_loop(Frame, 0, 1);
#else
  while (!WindowShouldClose()) Frame();
  CloseWindow();
#endif
  return 0;
}
