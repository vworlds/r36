// football3d.c — native SDL3 + GLES3 spike: a rey-silbato-like first-person football match.
// Same scene structure as rey-silbato's Broadcast3D: 23 articulated people (~16 parts each),
// stadium with stands, floodlights, boards, benches, goals with line nets, 3600-instance crowd,
// textured pitch, hemisphere + sun lighting, fog, tone mapping.
// Renders into an offscreen buffer at several resolutions, upscales to 1024x768, and prints FPS.
// Modes: "naive"  = one draw call per object (what three.js does)
//        "batched"= instanced draws grouped by mesh (what a hand-written engine would do)
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <GLES3/gl3.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct { float m[16]; } M4;
static M4 m4_id(void) { M4 r = {{1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1}}; return r; }
static M4 m4_mul(M4 a, M4 b) {
  M4 r;
  for (int c = 0; c < 4; c++)
    for (int rr = 0; rr < 4; rr++) {
      float s = 0;
      for (int k = 0; k < 4; k++) s += a.m[k * 4 + rr] * b.m[c * 4 + k];
      r.m[c * 4 + rr] = s;
    }
  return r;
}
static M4 m4_t(float x, float y, float z) { M4 r = m4_id(); r.m[12] = x; r.m[13] = y; r.m[14] = z; return r; }
static M4 m4_s(float x, float y, float z) { M4 r = m4_id(); r.m[0] = x; r.m[5] = y; r.m[10] = z; return r; }
static M4 m4_rx(float a) { M4 r = m4_id(); float c = cosf(a), s = sinf(a); r.m[5] = c; r.m[6] = s; r.m[9] = -s; r.m[10] = c; return r; }
static M4 m4_ry(float a) { M4 r = m4_id(); float c = cosf(a), s = sinf(a); r.m[0] = c; r.m[2] = -s; r.m[8] = s; r.m[10] = c; return r; }
static M4 m4_persp(float fovy, float aspect, float n, float f) {
  M4 r = {{0}}; float t = 1.0f / tanf(fovy / 2);
  r.m[0] = t / aspect; r.m[5] = t; r.m[10] = (f + n) / (n - f); r.m[11] = -1; r.m[14] = 2 * f * n / (n - f);
  return r;
}
static M4 m4_lookat(float ex, float ey, float ez, float cx, float cy, float cz) {
  float fx = cx - ex, fy = cy - ey, fz = cz - ez, fl = sqrtf(fx * fx + fy * fy + fz * fz);
  fx /= fl; fy /= fl; fz /= fl;
  float sx = fy * 0 - fz * 1, sy = fz * 0 - fx * 0, sz = fx * 1 - fy * 0, sl = sqrtf(sx * sx + sy * sy + sz * sz);
  sx /= sl; sy /= sl; sz /= sl;
  float ux = sy * fz - sz * fy, uy = sz * fx - sx * fz, uz = sx * fy - sy * fx;
  M4 r = {{sx, ux, -fx, 0, sy, uy, -fy, 0, sz, uz, -fz, 0, 0, 0, 0, 1}};
  r.m[12] = -(sx * ex + sy * ey + sz * ez);
  r.m[13] = -(ux * ex + uy * ey + uz * ez);
  r.m[14] = fx * ex + fy * ey + fz * ez;
  return r;
}

// ------------------------------------------------------------------ meshes (one shared VBO)
typedef struct { float p[3], n[3]; } Vtx;
static Vtx *verts; static int nverts, capverts;
typedef struct { int first, count, ifirst, icount; } Mesh;
static void push(float x, float y, float z, float nx, float ny, float nz) {
  if (nverts == capverts) { capverts = capverts ? capverts * 2 : 4096; verts = realloc(verts, capverts * sizeof(Vtx)); }
  verts[nverts++] = (Vtx){{x, y, z}, {nx, ny, nz}};
}
static Mesh mesh_box(void) { // unit box, scaled by the model matrix
  Mesh m = {nverts, 0};
  static const float f[6][3] = {{1,0,0},{-1,0,0},{0,1,0},{0,-1,0},{0,0,1},{0,0,-1}};
  for (int i = 0; i < 6; i++) {
    float n[3] = {f[i][0], f[i][1], f[i][2]}, u[3], v[3];
    if (fabsf(n[1]) > 0.5f) { u[0] = 1; u[1] = 0; u[2] = 0; } else { u[0] = 0; u[1] = 1; u[2] = 0; }
    v[0] = n[1] * u[2] - n[2] * u[1]; v[1] = n[2] * u[0] - n[0] * u[2]; v[2] = n[0] * u[1] - n[1] * u[0];
    float c[4][3];
    for (int k = 0; k < 4; k++) {
      float a = (k == 1 || k == 2) ? 0.5f : -0.5f, b = (k >= 2) ? 0.5f : -0.5f;
      for (int j = 0; j < 3; j++) c[k][j] = n[j] * 0.5f + u[j] * a + v[j] * b;
    }
    int idx[6] = {0, 1, 2, 0, 2, 3};
    for (int k = 0; k < 6; k++) push(c[idx[k]][0], c[idx[k]][1], c[idx[k]][2], n[0], n[1], n[2]);
  }
  m.count = nverts - m.first; return m;
}
// lathe: profile of (radius, y, normal-r, normal-y), revolved around Y
static Mesh mesh_lathe(int np, const float (*pr)[4], int radial) {
  Mesh m = {nverts, 0};
  for (int i = 0; i + 1 < np; i++)
    for (int s = 0; s < radial; s++) {
      float a0 = 2 * (float)M_PI * s / radial, a1 = 2 * (float)M_PI * (s + 1) / radial;
      const float *p = pr[i], *q = pr[i + 1];
#define V(P, A) push(P[0] * cosf(A), P[1], P[0] * sinf(A), P[2] * cosf(A), P[3], P[2] * sinf(A))
      V(p, a0); V(q, a0); V(q, a1);
      V(p, a0); V(q, a1); V(p, a1);
#undef V
    }
  m.count = nverts - m.first; return m;
}
static Mesh mesh_capsule(float r, float len, int capSeg, int radial) {
  float pr[64][4]; int n = 0;
  for (int i = 0; i <= capSeg; i++) { float a = -(float)M_PI / 2 + i * ((float)M_PI / 2) / capSeg; pr[n][0] = r * cosf(a); pr[n][1] = -len / 2 + r * sinf(a); pr[n][2] = cosf(a); pr[n][3] = sinf(a); n++; }
  for (int i = 0; i <= capSeg; i++) { float a = i * ((float)M_PI / 2) / capSeg; pr[n][0] = r * cosf(a); pr[n][1] = len / 2 + r * sinf(a); pr[n][2] = cosf(a); pr[n][3] = sinf(a); n++; }
  return mesh_lathe(n, (const float (*)[4])pr, radial);
}
static Mesh mesh_sphere(float r, int ws, int hs, float frac) { // frac: portion from the top (1 = full)
  float pr[64][4]; int n = 0;
  for (int i = 0; i <= hs; i++) {
    float a = (float)M_PI / 2 - i * ((float)M_PI * frac) / hs;
    pr[n][0] = r * cosf(a); pr[n][1] = r * sinf(a); pr[n][2] = cosf(a); pr[n][3] = sinf(a); n++;
  }
  return mesh_lathe(n, (const float (*)[4])pr, ws);
}

enum { MB_BOX, MB_TORSO, MB_THIGH, MB_SHIN, MB_UPARM, MB_FOREARM, MB_HEAD, MB_HAIR, MB_BALL, MB_COUNT };
static Mesh meshes[MB_COUNT];


// ------------------------------------------------------------------ indexing (R36_INDEXED=1, default)
static int indexed = 1;
static Vtx *uverts; static int nuverts; static GLushort *idxs; static int nidx;
static void index_mesh(Mesh *m) {
  int base = nuverts; m->ifirst = nidx; m->icount = m->count;
  for (int i = 0; i < m->count; i++) {
    Vtx *v = &verts[m->first + i]; int found = -1;
    for (int k = base; k < nuverts; k++) if (memcmp(&uverts[k], v, sizeof(Vtx)) == 0) { found = k; break; }
    if (found < 0) { uverts[nuverts] = *v; found = nuverts++; }
    idxs[nidx++] = (GLushort)found;
  }
}
static void draw_mesh(Mesh m, int instances) {
  if (indexed) {
    if (instances == 1) glDrawElements(GL_TRIANGLES, m.icount, GL_UNSIGNED_SHORT, (void *)(intptr_t)(m.ifirst * 2));
    else glDrawElementsInstanced(GL_TRIANGLES, m.icount, GL_UNSIGNED_SHORT, (void *)(intptr_t)(m.ifirst * 2), instances);
  } else {
    if (instances == 1) glDrawArrays(GL_TRIANGLES, m.first, m.count);
    else glDrawArraysInstanced(GL_TRIANGLES, m.first, m.count, instances);
  }
}

// ------------------------------------------------------------------ draw list
typedef struct { M4 m; float c[4]; } Inst;
typedef struct { int mesh; Inst in; } Part;
static Part *statics; static int nstatics, capstatics;
static Part dyn[23 * 20 + 16]; static int ndyn;
static Inst crowd[3600]; static int ncrowd;

static void hex(const char *h, float *c) { unsigned v = (unsigned)strtoul(h + 1, NULL, 16); c[0] = ((v >> 16) & 255) / 255.f; c[1] = ((v >> 8) & 255) / 255.f; c[2] = (v & 255) / 255.f; c[3] = 1; }
static void add_static(int mesh, M4 m, const char *color) {
  if (nstatics == capstatics) { capstatics = capstatics ? capstatics * 2 : 256; statics = realloc(statics, capstatics * sizeof(Part)); }
  Part *p = &statics[nstatics++]; p->mesh = mesh; p->in.m = m; hex(color, p->in.c);
}
static void sbox(float x, float y, float z, float w, float h, float d, const char *color) { add_static(MB_BOX, m4_mul(m4_t(x, y, z), m4_s(w, h, d)), color); }
static void add_dyn(int mesh, M4 m, const float *c) { Part *p = &dyn[ndyn++]; p->mesh = mesh; p->in.m = m; memcpy(p->in.c, c, sizeof p->in.c); }

// lines: each polyline is one draw in naive mode; merged into one GL_LINES buffer in batched mode
typedef struct { int first, count; } Poly;
static float *lverts; static int nlverts, caplverts; static Poly polys[256]; static int npolys;
static float *segs; static int nsegs, capsegs;
static void lpush(float *x, int n, float c) { (void)c;
  polys[npolys].first = nlverts; polys[npolys].count = n; npolys++;
  for (int i = 0; i < n; i++) {
    if (nlverts == caplverts) { caplverts = caplverts ? caplverts * 2 : 1024; lverts = realloc(lverts, caplverts * 6 * sizeof(float)); }
    float *v = &lverts[nlverts * 6]; v[0] = x[i * 3]; v[1] = x[i * 3 + 1]; v[2] = x[i * 3 + 2]; v[3] = 0; v[4] = 1; v[5] = 0; nlverts++;
    if (i > 0) {
      if (nsegs + 2 > capsegs) { capsegs = capsegs ? capsegs * 2 : 2048; segs = realloc(segs, capsegs * 6 * sizeof(float)); }
      memcpy(&segs[nsegs * 6], &lverts[(nlverts - 2) * 6], 12 * sizeof(float)); nsegs += 2;
    }
  }
}
static void rect_line(float x1, float z1, float x2, float z2) { float p[15] = {x1,.035f,z1, x2,.035f,z1, x2,.035f,z2, x1,.035f,z2, x1,.035f,z1}; lpush(p, 5, 1); }
static void circle_line(float x, float z, float r, float a0, float a1) {
  float p[97 * 3];
  for (int i = 0; i < 97; i++) { float a = a0 + i / 96.f * (a1 - a0); p[i * 3] = x + cosf(a) * r; p[i * 3 + 1] = .04f; p[i * 3 + 2] = z + sinf(a) * r; }
  lpush(p, 97, 1);
}

static void build_stadium(void) {
  sbox(0, -.6f, 0, 175, 1, 125, "#354c48");
  rect_line(-52.5f, -34, 52.5f, 34);
  { float p[6] = {0, .04f, -34, 0, .04f, 34}; lpush(p, 2, 1); }
  circle_line(0, 0, 9.15f, 0, 2 * (float)M_PI);
  for (int side = -1; side <= 1; side += 2) {
    rect_line(side * 52.5f, -20.16f, side * 36, 20.16f);
    rect_line(side * 52.5f, -9.16f, side * 47, 9.16f);
    circle_line(side * 41.5f, 0, .25f, 0, 2 * (float)M_PI);
    circle_line(side * 41.5f, 0, 9.15f, side < 0 ? -1 : (float)M_PI - 1, side < 0 ? 1 : (float)M_PI + 1);
    float gx = side * 52.5f;
    sbox(gx, 1.8f, -4.5f, .18f, 3.6f, .18f, "#ffffff"); sbox(gx, 1.8f, 4.5f, .18f, 3.6f, .18f, "#ffffff");
    sbox(gx, 3.6f, 0, .18f, .18f, 9.2f, "#ffffff"); sbox(gx + side * 2.4f, 3.3f, 0, .12f, .12f, 9, "#dce7df");
    for (float z = -4.5f; z <= 4.5f; z += .5f) { float p[9] = {side * 54.9f, .1f, z, side * 54.9f, 3.3f, z, side * 52.5f, 3.6f, z}; lpush(p, 3, 1); }
    for (float y = .1f; y <= 3.4f; y += .4f) { float p[6] = {side * 54.9f, y, -4.5f, side * 54.9f, y, 4.5f}; lpush(p, 2, 1); }
  }
  circle_line(0, 0, .22f, 0, 2 * (float)M_PI);
  const char *palette[5] = {"#edca39", "#254c77", "#d95043", "#b6d4d8", "#e5ebe0"};
  for (int side = -1; side <= 1; side += 2) {
    for (int row = 0; row < 10; row++) {
      float z = side * (44 + row * 1.5f);
      sbox(0, row * .85f, z, 145, .9f, 1.6f, row % 2 ? "#2f4358" : "#3e5367");
      for (float x = -70; x < 70 && ncrowd < 3600; x += 1.2f) {
        Inst *in = &crowd[ncrowd]; in->m = m4_mul(m4_t(x, row * .85f + 1, z), m4_s(.5f, .85f, .5f));
        hex(palette[(ncrowd * 7 + row) % 5], in->c); ncrowd++;
      }
    }
    sbox(0, 10, side * 53, 150, .8f, 23, "#172c42");
    for (int x = -50; x <= 50; x += 25) { sbox(x, 7, side * 47, .35f, 14, .35f, "#e1e8e9"); sbox(x, 14, side * 47, 5, 1, 1, "#f5fcff"); }
    for (int x = -48; x <= 48; x += 24) sbox(x, .8f, side * 39, 23.5f, 1.6f, .4f, "#13273e");
    float bx = side * 20, bz = 41;
    sbox(bx, 1.6f, bz, 15, 3.2f, 3, "#213c55"); sbox(bx, 3.5f, bz, 16, .3f, 4, "#739dad");
    for (int i = 0; i < 7; i++) sbox(bx - 6 + i * 2, 1, bz - 1.6f, 1.1f, 1, .7f, "#83a4b3");
  }
}

// ------------------------------------------------------------------ people
typedef struct { float x, z, rot, phase; float shirt[4], shorts[4], accent[4], skin[4], hair[4], boot[4]; int striped; float hx, hz; } Person;
static Person people[23];
static void person_parts(const Person *p, float t) {
  M4 base = m4_mul(m4_t(p->x, fabsf(sinf(t * 8 + p->phase)) * .09f, p->z), m4_ry(p->rot));
  float stride = sinf(t * 8 + p->phase) * .55f;
  add_dyn(MB_TORSO, m4_mul(base, m4_t(0, 2.08f, 0)), p->shirt);
  add_dyn(MB_BOX, m4_mul(base, m4_mul(m4_t(0, 1.45f, 0), m4_s(.83f, .5f, .57f))), p->shorts);
  if (p->striped) {
    add_dyn(MB_BOX, m4_mul(base, m4_mul(m4_t(-.25f, 2.1f, .445f), m4_s(.12f, .84f, .035f))), p->accent);
    add_dyn(MB_BOX, m4_mul(base, m4_mul(m4_t(.12f, 2.1f, .445f), m4_s(.12f, .84f, .035f))), p->accent);
  }
  add_dyn(MB_HEAD, m4_mul(base, m4_t(0, 3.01f, 0)), p->skin);
  add_dyn(MB_HAIR, m4_mul(base, m4_t(0, 3.1f, 0)), p->hair);
  for (int side = -1; side <= 1; side += 2) {
    M4 leg = m4_mul(base, m4_mul(m4_t(side * .24f, 1.35f, 0), m4_rx(side < 0 ? stride : -stride)));
    add_dyn(MB_THIGH, m4_mul(leg, m4_t(0, -.38f, 0)), p->skin);
    add_dyn(MB_SHIN, m4_mul(leg, m4_t(0, -.88f, 0)), p->shirt);
    add_dyn(MB_BOX, m4_mul(leg, m4_mul(m4_t(0, -1.19f, .13f), m4_s(.34f, .2f, .63f))), p->boot);
    M4 arm = m4_mul(base, m4_mul(m4_t(side * .57f, 2.45f, 0), m4_rx((side < 0 ? -stride : stride) * .7f)));
    add_dyn(MB_UPARM, m4_mul(arm, m4_t(0, -.13f, 0)), p->shirt);
    add_dyn(MB_FOREARM, m4_mul(arm, m4_t(0, -.55f, 0)), p->skin);
  }
}

// ------------------------------------------------------------------ GL
static const char *VS =
  "#version 300 es\n"
  "layout(location=0) in vec3 aPos; layout(location=1) in vec3 aNrm;\n"
  "layout(location=2) in vec4 iM0; layout(location=3) in vec4 iM1; layout(location=4) in vec4 iM2; layout(location=5) in vec4 iM3;\n"
  "layout(location=6) in vec4 iCol;\n"
  "uniform mat4 uVP; out vec3 vN; out vec3 vW; out vec4 vC;\n"
  "void main(){ mat4 M=mat4(iM0,iM1,iM2,iM3); vec4 w=M*vec4(aPos,1.0); vW=w.xyz; vN=mat3(M)*aNrm; vC=iCol; gl_Position=uVP*w; }\n";
static const char *FS =
  "#version 300 es\nprecision mediump float;\n"
  "in vec3 vN; in vec3 vW; in vec4 vC; uniform vec3 uEye; uniform int uTex; uniform sampler2D uS; out vec4 o;\n"
  "void main(){ vec3 n=normalize(vN); vec3 base=vC.rgb;\n"
  "  if(uTex==1) base*=texture(uS,(vW.xz+vec2(58.0,38.0))/vec2(116.0,76.0)).rgb;\n"
  "  vec3 L=normalize(vec3(-35.0,75.0,35.0)); float h=n.y*0.5+0.5;\n"
  "  vec3 amb=mix(vec3(0.27,0.39,0.22),vec3(0.85,0.93,1.0),h)*0.65;\n"
  "  float d=max(dot(n,L),0.0); vec3 V=normalize(uEye-vW); vec3 H=normalize(L+V);\n"
  "  float s=pow(max(dot(n,H),0.0),16.0)*0.12;\n"
  "  vec3 c=base*(amb+d*vec3(1.0,0.95,0.84))+s; c=c/(c+vec3(0.55))*1.55;\n"
  "  float f=clamp((length(uEye-vW)-160.0)/150.0,0.0,1.0); c=mix(c,vec3(0.58,0.73,0.82),f);\n"
  "  o=vec4(c,1.0); }\n";

static GLuint compile(GLenum type, const char *src) {
  GLuint s = glCreateShader(type); glShaderSource(s, 1, &src, NULL); glCompileShader(s);
  GLint ok; glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
  if (!ok) { char log[1024]; glGetShaderInfoLog(s, sizeof log, NULL, log); fprintf(stderr, "shader: %s\n", log); exit(1); }
  return s;
}

static GLuint prog, vao, vbo, instbuf, crowdbuf, linevbo, segvbo, pitchtex, pitchvbo;
static GLint uVP, uEye, uTex;

static void set_inst_ptr(GLuint buf, int base) {
  glBindBuffer(GL_ARRAY_BUFFER, buf);
  for (int i = 0; i < 4; i++) { glEnableVertexAttribArray(2 + i); glVertexAttribPointer(2 + i, 4, GL_FLOAT, GL_FALSE, sizeof(Inst), (void *)(intptr_t)(base * sizeof(Inst) + i * 16)); glVertexAttribDivisor(2 + i, 1); }
  glEnableVertexAttribArray(6); glVertexAttribPointer(6, 4, GL_FLOAT, GL_FALSE, sizeof(Inst), (void *)(intptr_t)(base * sizeof(Inst) + 64)); glVertexAttribDivisor(6, 1);
}
static void const_inst(const Inst *in) {
  for (int i = 0; i < 7; i++) if (i >= 2) glDisableVertexAttribArray(i);
  for (int i = 0; i < 4; i++) glVertexAttrib4fv(2 + i, &in->m.m[i * 4]);
  glVertexAttrib4fv(6, in->c);
}
static void bind_geom(GLuint buf) {
  glBindBuffer(GL_ARRAY_BUFFER, buf);
  glEnableVertexAttribArray(0); glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 24, (void *)0);
  glEnableVertexAttribArray(1); glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 24, (void *)12);
}

static void make_pitch_texture(void) {
  int W = 1024, H = 512; unsigned char *px = malloc(W * H * 4); unsigned seed = 13;
  for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
    int stripe = (x * 14 / W) % 2; float g = stripe ? 0.93f : 1.04f;
    unsigned char *p = &px[(y * W + x) * 4]; p[0] = (unsigned char)(0x36 * g); p[1] = (unsigned char)fminf(255, 0x85 * g); p[2] = (unsigned char)(0x4a * g); p[3] = 255;
  }
  for (int i = 0; i < 45000; i++) {
    seed = seed * 1103515245u + 12345u; int x = (seed >> 8) % W; seed = seed * 1103515245u + 12345u; int y = (seed >> 8) % (H - 1);
    for (int k = 0; k < 2; k++) { unsigned char *p = &px[((y + k) * W + x) * 4]; int d = i % 2 ? 6 : -8; for (int j = 0; j < 3; j++) { int v = p[j] + d; p[j] = (unsigned char)(v < 0 ? 0 : v > 255 ? 255 : v); } }
  }
  glGenTextures(1, &pitchtex); glBindTexture(GL_TEXTURE_2D, pitchtex);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, W, H, 0, GL_RGBA, GL_UNSIGNED_BYTE, px);
  glGenerateMipmap(GL_TEXTURE_2D);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
  free(px);
}

static int cmp_part(const void *a, const void *b) { return ((const Part *)a)->mesh - ((const Part *)b)->mesh; }

static void save_screenshot(const char *path, int w, int h) {
  unsigned char *px = malloc(w * h * 4);
  glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
  glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, px);
  SDL_Surface *s = SDL_CreateSurface(w, h, SDL_PIXELFORMAT_ABGR8888);
  for (int y = 0; y < h; y++) memcpy((unsigned char *)s->pixels + y * s->pitch, px + (h - 1 - y) * w * 4, w * 4);
  SDL_SaveBMP(s, path); SDL_DestroySurface(s); free(px);
}

int main(int argc, char **argv) {
  float phase_secs = argc > 1 ? (float)atof(argv[1]) : 6;
  int repeat = getenv("R36_REPEAT") ? atoi(getenv("R36_REPEAT")) : 1;
  const char *shotdir = getenv("R36_RUN") ? getenv("R36_RUN") : "/tmp";
  SDL_SetHint(SDL_HINT_OPENGL_ES_DRIVER, "1");
  if (!SDL_Init(SDL_INIT_VIDEO)) { fprintf(stderr, "SDL_Init: %s\n", SDL_GetError()); return 1; }
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
  SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 0);
  int fullscreen = getenv("R36_WINDOWED") == NULL;
  SDL_Window *win = SDL_CreateWindow("football3d", 1024, 768, SDL_WINDOW_OPENGL | (fullscreen ? SDL_WINDOW_FULLSCREEN : 0));
  if (!win) { fprintf(stderr, "window: %s\n", SDL_GetError()); return 1; }
  SDL_GLContext ctx = SDL_GL_CreateContext(win);
  if (!ctx) { fprintf(stderr, "context: %s\n", SDL_GetError()); return 1; }
  SDL_GL_SetSwapInterval(getenv("R36_VSYNC") ? 1 : 0);
  int sw, sh; SDL_GetWindowSizeInPixels(win, &sw, &sh);
  printf("GL %s | %s | screen %dx%d\n", glGetString(GL_VERSION), glGetString(GL_RENDERER), sw, sh);

  meshes[MB_BOX] = mesh_box();
  meshes[MB_TORSO] = mesh_capsule(.48f, .65f, 4, 10);
  meshes[MB_THIGH] = mesh_capsule(.15f, .53f, 4, 8);
  meshes[MB_SHIN] = mesh_capsule(.16f, .3f, 4, 8);
  meshes[MB_UPARM] = mesh_capsule(.15f, .22f, 4, 8);
  meshes[MB_FOREARM] = mesh_capsule(.12f, .48f, 4, 8);
  meshes[MB_HEAD] = mesh_sphere(.34f, 14, 12, 1);
  meshes[MB_HAIR] = mesh_sphere(.35f, 14, 8, .53f);
  meshes[MB_BALL] = mesh_sphere(.48f, 20, 14, 1);
  indexed = !(getenv("R36_INDEXED") && atoi(getenv("R36_INDEXED")) == 0);
  uverts = malloc(nverts * sizeof(Vtx)); idxs = malloc(nverts * sizeof(GLushort));
  for (int i = 0; i < MB_COUNT; i++) index_mesh(&meshes[i]);
  build_stadium();
  qsort(statics, nstatics, sizeof(Part), cmp_part);

  const char *kits[2][3] = {{"#c81d25", "#ffffff", "#ffffff"}, {"#1d4ed8", "#0f172a", "#facc15"}};
  const char *skins[3] = {"#c68c64", "#805039", "#e3b68c"}, *hairs[3] = {"#25201d", "#5b3525", "#b78b47"};
  for (int i = 0; i < 23; i++) {
    Person *p = &people[i]; int team = i % 2;
    if (i == 22) { hex("#fff12d", p->shirt); hex("#17212e", p->shorts); hex("#17212e", p->accent); }
    else { hex(kits[team][0], p->shirt); hex(kits[team][1], p->shorts); hex(kits[team][2], p->accent); }
    hex(skins[i % 3], p->skin); hex(hairs[i % 3], p->hair); hex("#18212b", p->boot);
    p->striped = team == 0 && i != 22; p->phase = i * 1.7f;
    int slot = i / 2; p->hx = (team ? 1 : -1) * (8 + (slot % 4) * 10); p->hz = -25 + (slot * 13) % 50;
    p->x = p->hx; p->z = p->hz;
  }

  prog = glCreateProgram(); glAttachShader(prog, compile(GL_VERTEX_SHADER, VS)); glAttachShader(prog, compile(GL_FRAGMENT_SHADER, FS));
  glLinkProgram(prog); glUseProgram(prog);
  uVP = glGetUniformLocation(prog, "uVP"); uEye = glGetUniformLocation(prog, "uEye"); uTex = glGetUniformLocation(prog, "uTex");
  glGenVertexArrays(1, &vao); glBindVertexArray(vao);
  glGenBuffers(1, &vbo); glBindBuffer(GL_ARRAY_BUFFER, vbo); glBufferData(GL_ARRAY_BUFFER, (indexed ? nuverts : nverts) * sizeof(Vtx), indexed ? uverts : verts, GL_STATIC_DRAW);
  GLuint ibo; glGenBuffers(1, &ibo); glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ibo); glBufferData(GL_ELEMENT_ARRAY_BUFFER, nidx * 2, idxs, GL_STATIC_DRAW);
  glGenBuffers(1, &instbuf);
  glGenBuffers(1, &crowdbuf); glBindBuffer(GL_ARRAY_BUFFER, crowdbuf); glBufferData(GL_ARRAY_BUFFER, ncrowd * sizeof(Inst), crowd, GL_STATIC_DRAW);
  glGenBuffers(1, &linevbo); glBindBuffer(GL_ARRAY_BUFFER, linevbo); glBufferData(GL_ARRAY_BUFFER, nlverts * 24, lverts, GL_STATIC_DRAW);
  glGenBuffers(1, &segvbo); glBindBuffer(GL_ARRAY_BUFFER, segvbo); glBufferData(GL_ARRAY_BUFFER, nsegs * 24, segs, GL_STATIC_DRAW);
  float pitch[36] = {-58,0,-38, 0,1,0,  58,0,-38, 0,1,0,  58,0,38, 0,1,0,  -58,0,-38, 0,1,0,  58,0,38, 0,1,0,  -58,0,38, 0,1,0};
  glGenBuffers(1, &pitchvbo); glBindBuffer(GL_ARRAY_BUFFER, pitchvbo); glBufferData(GL_ARRAY_BUFFER, sizeof pitch, pitch, GL_STATIC_DRAW);
  make_pitch_texture();
  printf("scene: %d static boxes, %d crowd, %d line strips, %d mesh vertices (%d unique), indexed=%d\n", nstatics, ncrowd, npolys, nverts, nuverts, indexed);

  int res[][2] = {{1024, 768}, {768, 576}, {640, 480}, {512, 384}};
  const char *only = getenv("R36_RES");
  Inst *ibuf = malloc(sizeof(Inst) * (nstatics + 23 * 20 + 16));
  Uint64 t0 = SDL_GetTicksNS();
  int running = 1;
  for (int ri = 0; ri < 4 && running; ri++) {
    int W = res[ri][0], H = res[ri][1];
    char rname[32]; snprintf(rname, sizeof rname, "%dx%d", W, H);
    if (only && !strstr(only, rname)) continue;
    GLuint fbo, rb[2]; glGenFramebuffers(1, &fbo); glGenRenderbuffers(2, rb);
    glBindRenderbuffer(GL_RENDERBUFFER, rb[0]); glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, W, H);
    glBindRenderbuffer(GL_RENDERBUFFER, rb[1]); glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, W, H);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, rb[0]);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, rb[1]);
    for (int mode = 0; mode < 2 && running; mode++) {
      int frames = 0, draws = 0; Uint64 start = 0; double cpu_ms = 0;
      for (;;) {
        SDL_Event e;
        while (SDL_PollEvent(&e)) if (e.type == SDL_EVENT_QUIT || (e.type == SDL_EVENT_KEY_DOWN && e.key.key == SDLK_ESCAPE)) running = 0;
        if (!running) break;
        Uint64 now = SDL_GetTicksNS(); float t = (now - t0) / 1e9f;
        if (frames == 10) start = now;
        if (start && (now - start) / 1e9f > phase_secs) break;
        Uint64 c0 = SDL_GetTicksNS();
        // ---- simulate: ball on a lissajous path, players drift around it, referee (camera) follows
        float bx = sinf(t * .21f) * 40, bz = sinf(t * .33f) * 22;
        for (int i = 0; i < 22; i++) {
          Person *p = &people[i];
          float tx = p->hx * .6f + bx * .4f + sinf(t * .5f + i) * 4, tz = p->hz * .7f + bz * .3f + cosf(t * .4f + i) * 4;
          float dx = tx - p->x, dz = tz - p->z, d = sqrtf(dx * dx + dz * dz);
          if (d > .05f) { float sp = fminf(d, 6 * 0.016f); p->x += dx / d * sp; p->z += dz / d * sp; p->rot = atan2f(dx, dz); }
        }
        Person *ref = &people[22];
        ref->x = bx - 12 + sinf(t * .3f) * 3; ref->z = bz + 9; ref->rot = atan2f(bx - ref->x, bz - ref->z);
        ndyn = 0;
        for (int i = 0; i < 22; i++) person_parts(&people[i], t);
        float white[4] = {1, 1, .96f, 1};
        add_dyn(MB_BALL, m4_t(bx, .48f, bz), white);
        float ex = ref->x, ey = 3.0f, ez = ref->z;
        M4 vp = m4_mul(m4_persp(75 * (float)M_PI / 180, 4.f / 3, .08f, 2000), m4_lookat(ex, ey, ez, bx, .8f, bz));
        for (int rep = 0; rep < repeat; rep++) {
        // ---- draw
        glBindFramebuffer(GL_FRAMEBUFFER, fbo); glViewport(0, 0, W, H);
        glEnable(GL_DEPTH_TEST); glEnable(GL_CULL_FACE); glCullFace(GL_BACK); glFrontFace(GL_CCW); glDisable(GL_CULL_FACE);
        if (rep == 0) { glClearColor(.58f, .73f, .82f, 1); glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT); }
        glUseProgram(prog); glUniformMatrix4fv(uVP, 1, GL_FALSE, vp.m); glUniform3f(uEye, ex, ey, ez); glUniform1i(uTex, 0);
        draws = 0;
        bind_geom(vbo);
        if (mode == 0) {
          for (int i = 0; i < nstatics; i++) { const_inst(&statics[i].in); draw_mesh(meshes[statics[i].mesh], 1); draws++; }
          for (int i = 0; i < ndyn; i++) { const_inst(&dyn[i].in); draw_mesh(meshes[dyn[i].mesh], 1); draws++; }
        } else {
          int n = 0;
          for (int i = 0; i < nstatics; i++) ibuf[n++] = statics[i].in;          // statics are sorted by mesh (all boxes)
          qsort(dyn, ndyn, sizeof(Part), cmp_part);
          int dynbase = n;
          for (int i = 0; i < ndyn; i++) ibuf[n++] = dyn[i].in;
          glBindBuffer(GL_ARRAY_BUFFER, instbuf); glBufferData(GL_ARRAY_BUFFER, n * sizeof(Inst), ibuf, GL_STREAM_DRAW);
          set_inst_ptr(instbuf, 0); bind_geom(vbo);
          draw_mesh(meshes[MB_BOX], nstatics); draws++;
          for (int i = 0; i < ndyn;) {
            int j = i; while (j < ndyn && dyn[j].mesh == dyn[i].mesh) j++;
            set_inst_ptr(instbuf, dynbase + i); bind_geom(vbo);
            draw_mesh(meshes[dyn[i].mesh], j - i); draws++;
            i = j;
          }
        }
        // crowd: instanced in both modes (three.js InstancedMesh)
        set_inst_ptr(crowdbuf, 0); bind_geom(vbo);
        draw_mesh(meshes[MB_BOX], ncrowd); draws++;
        // pitch
        Inst ident = {m4_id(), {1, 1, 1, 1}}; const_inst(&ident);
        glUniform1i(uTex, 1); glBindTexture(GL_TEXTURE_2D, pitchtex); bind_geom(pitchvbo);
        glEnable(GL_POLYGON_OFFSET_FILL); glPolygonOffset(1, 1);
        glDrawArrays(GL_TRIANGLES, 0, 6); draws++;
        glDisable(GL_POLYGON_OFFSET_FILL); glUniform1i(uTex, 0);
        // lines
        float lc[4] = {.95f, .96f, .87f, 1}; Inst li = {m4_id(), {0}}; memcpy(li.c, lc, sizeof lc); const_inst(&li);
        if (mode == 0) { bind_geom(linevbo); for (int i = 0; i < npolys; i++) { glDrawArrays(GL_LINE_STRIP, polys[i].first, polys[i].count); draws++; } }
        else { bind_geom(segvbo); glDrawArrays(GL_LINES, 0, nsegs); draws++; }
        }
        // upscale to the screen
        glBindFramebuffer(GL_READ_FRAMEBUFFER, fbo); glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
        glBlitFramebuffer(0, 0, W, H, 0, 0, sw, sh, GL_COLOR_BUFFER_BIT, W == sw ? GL_NEAREST : GL_LINEAR);
        if (start && frames == 40 && mode == 0) {
          char path[512]; snprintf(path, sizeof path, "%s/football3d-%s.bmp", shotdir, rname); save_screenshot(path, sw, sh);
        }
        cpu_ms += (SDL_GetTicksNS() - c0) / 1e6;
        SDL_GL_SwapWindow(win);
        frames++;
      }
      if (start) {
        double secs = (SDL_GetTicksNS() - start) / 1e9;
        printf("RESULT res=%-9s mode=%-7s fps=%5.1f draws=%d cpu_submit_ms=%.1f\n", rname, mode ? "batched" : "naive", (frames - 10) / secs, draws, cpu_ms / frames);
        fflush(stdout);
      }
    }
    glDeleteFramebuffers(1, &fbo); glDeleteRenderbuffers(2, rb);
  }
  SDL_GL_DestroyContext(ctx); SDL_DestroyWindow(win); SDL_Quit();
  return 0;
}
