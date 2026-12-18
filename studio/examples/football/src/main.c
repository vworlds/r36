// Football 3D: a match to watch, and a test of the r36 3D batches (see spikes/SPIKES.md S9).
// Every body part, seat and fan is an instance in an R36Batch, so the whole scene is about 12 GPU draws.
// Environment: FOOTBALL_RES=640x480 (3D canvas size), FOOTBALL_BENCH=1 (print fps after 6 s and quit).
#include "r36.h"
#include "rlgl.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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
static R36Batch *staticBatch[M_COUNT], *movingBatch[M_COUNT];

static void Put(int mesh, Color c, Matrix m, int isStatic) {
  R36Batch **set = isStatic ? staticBatch : movingBatch;
  if (!set[mesh]) set[mesh] = R36BatchCreate(meshes[mesh], isStatic);
  R36BatchAdd(set[mesh], m, c);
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
    Vector3 a = segs[i].a, b = segs[i].b; float w = .1f;   // wide enough to stay visible far away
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

// ------------------------------------------------------------------ game
static float simT;
static Vector2 ball;
static Camera3D cam;
static int bench;
static int mode = 1;          // A cycles the rendering modes (flicker investigation)
static Texture2D pitchTexture;
void R36BatchDebugSetPrecision(int mode);   // debugging aid in sdk/src/batch.c
static const char *MODE_NAMES[4] = {"mediump", "mediump + highp coords", "highp", "highp, plain grass"};
static double benchTime;
static long benchFrames;

static void Init(void) {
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
  BuildStadium();
  pitchTexture = MakePitchTexture();
  R36BatchSetTexture(staticBatch[M_PITCH], pitchTexture);
  R36SetLight((Vector3){-35, 75, 35}, (Color){255, 242, 214, 255}, (Color){217, 237, 255, 255});
  R36SetFog((Color){148, 187, 209, 255}, 160, 310);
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
  rlSetClipPlanes(0.5, 400);   // the camera never gets closer than 0.5 m to anything: more depth precision
  bench = getenv("FOOTBALL_BENCH") != NULL;
  R36Log("scene: %d crowd, %d line segments", ncrowd, nsegs);
}

static void Update(float dt) {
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
  for (int m = 0; m < M_COUNT; m++) R36BatchClear(movingBatch[m]);
  for (int i = 0; i < 22; i++) PersonParts(&people[i], t);   // not the referee: the camera is his eyes
  Put(M_BALL, (Color){255, 255, 245, 255}, MatrixTranslate(ball.x, .48f, ball.y), 0);

  cam = (Camera3D){.position = {ref->x, 3.0f, ref->z}, .target = {ball.x, .8f, ball.y}, .up = {0, 1, 0}, .fovy = 75,
                   .projection = CAMERA_PERSPECTIVE};
  // The stick lights: a compass of where the ball is on the pitch (the camera looks along -z, so x is right and
  // z is down on screen), brighter the further it is from the centre spot.
  float off = fminf(1, sqrtf(ball.x * ball.x / (40 * 40) + ball.y * ball.y / (22 * 22)));
  R36PointStickLights(ball, Fade(WHITE, 0.15f + 0.85f * off));

  if (R36ButtonPressed(R36_A)) {
    mode = (mode + 1) % 4;
    R36BatchDebugSetPrecision(mode == 3 ? 2 : mode);
    R36BatchSetTexture(staticBatch[M_PITCH], mode == 3 ? (Texture2D){0} : pitchTexture);
  }
  if (bench && R36FrameCount() > 30) {
    benchTime += dt; benchFrames++;
    if (benchTime >= 6) {
      printf("RESULT res=%dx%d fps=%.1f\n", R36CanvasWidth(), R36CanvasHeight(), benchFrames / benchTime);
      fflush(stdout);
      R36Quit();
    }
  }
}

static void Draw(void) {
  ClearBackground((Color){148, 187, 209, 255});
  BeginMode3D(cam);
  for (int m = 0; m < M_COUNT; m++) { R36BatchDraw(staticBatch[m]); R36BatchDraw(movingBatch[m]); }
  EndMode3D();
}

static void DrawHud(void) {
  DrawRectangleRounded((Rectangle){16, 16, 420, 88}, .2f, 8, (Color){13, 25, 38, 210});
  DrawText(TextFormat("RAY 0 : 0 DRA   %d fps", GetFPS()), 30, 26, 30, WHITE);
  DrawText(TextFormat("3D drawn at %dx%d, HUD at 1024x768", R36CanvasWidth(), R36CanvasHeight()), 30, 68, 20, LIGHTGRAY);
  DrawRectangleRounded((Rectangle){16, 112, 420, 40}, .2f, 8, (Color){13, 25, 38, 210});
  DrawText(TextFormat("A: mode %d  %s", mode, MODE_NAMES[mode]), 30, 122, 20, GOLD);
}

int main(void) {
  int w = 640, h = 480;
  const char *res = getenv("FOOTBALL_RES");
  if (res) sscanf(res, "%dx%d", &w, &h);
  return R36Run((R36Game){.title = "Football 3D", .width = w, .height = h, .init = Init, .update = Update,
                          .draw = Draw, .drawHud = DrawHud});
}
