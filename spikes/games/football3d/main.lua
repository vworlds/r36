-- Football 3D (spike): rey-silbato-like first-person match in LÖVE, batched with instancing.
-- Controls: d-pad left/right = look around, A = next resolution, B = toggle HUD.
-- Bench mode: `love football3d bench` (cycles resolutions, prints RESULT lines, quits).
local r36 = require "r36"
local ffi = require "ffi"

ffi.cdef [[ typedef struct { float m[16]; float c[4]; } Inst; ]]

local LOVE12 = love.getVersion() >= 12
local RING = tonumber(os.getenv("R36_RING") or "3")
local frameNo = 0
local RES = { { 1024, 768 }, { 768, 576 }, { 640, 480 }, { 512, 384 } }
local resIndex = 3
local bench = false
local shader, meshes, groups, crowdInst, staticInst, identInst
local pitchMesh, lineMesh, pitchImage, lineInst
local canvas, depth, font, smallFont
local people = {}
local lookOffset, hud = 0, true

-- ------------------------------------------------------------------ math (column-major 4x4 in Lua tables)
local function mat() return { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1 } end
local function mul(o, a, b)
  for c = 0, 3 do
    local b0, b1, b2, b3 = b[c * 4 + 1], b[c * 4 + 2], b[c * 4 + 3], b[c * 4 + 4]
    for r = 1, 4 do o[c * 4 + r] = a[r] * b0 + a[4 + r] * b1 + a[8 + r] * b2 + a[12 + r] * b3 end
  end
  return o
end
local function trs(o, x, y, z, sx, sy, sz) -- translate * scale
  o[1], o[2], o[3], o[4] = sx, 0, 0, 0
  o[5], o[6], o[7], o[8] = 0, sy, 0, 0
  o[9], o[10], o[11], o[12] = 0, 0, sz, 0
  o[13], o[14], o[15], o[16] = x, y, z, 1
  return o
end
local function try(o, x, y, z, a) -- translate * rotateY
  local c, s = math.cos(a), math.sin(a)
  o[1], o[2], o[3], o[4] = c, 0, -s, 0
  o[5], o[6], o[7], o[8] = 0, 1, 0, 0
  o[9], o[10], o[11], o[12] = s, 0, c, 0
  o[13], o[14], o[15], o[16] = x, y, z, 1
  return o
end
local function trx(o, x, y, z, a) -- translate * rotateX
  local c, s = math.cos(a), math.sin(a)
  o[1], o[2], o[3], o[4] = 1, 0, 0, 0
  o[5], o[6], o[7], o[8] = 0, c, s, 0
  o[9], o[10], o[11], o[12] = 0, -s, c, 0
  o[13], o[14], o[15], o[16] = x, y, z, 1
  return o
end
local function perspective(fovy, aspect, n, f)
  local t = 1 / math.tan(fovy / 2)
  return { t / aspect, 0, 0, 0, 0, t, 0, 0, 0, 0, (f + n) / (n - f), -1, 0, 0, 2 * f * n / (n - f), 0 }
end
local function lookAt(ex, ey, ez, cx, cy, cz)
  local fx, fy, fz = cx - ex, cy - ey, cz - ez
  local fl = math.sqrt(fx * fx + fy * fy + fz * fz); fx, fy, fz = fx / fl, fy / fl, fz / fl
  local sx, sy, sz = -fz, 0, fx
  local sl = math.sqrt(sx * sx + sz * sz); sx, sz = sx / sl, sz / sl
  local ux, uy, uz = sy * fz - sz * fy, sz * fx - sx * fz, sx * fy - sy * fx
  return { sx, ux, -fx, 0, sy, uy, -fy, 0, sz, uz, -fz, 0,
    -(sx * ex + sy * ey + sz * ez), -(ux * ex + uy * ey + uz * ez), fx * ex + fy * ey + fz * ez, 1 }
end
local function hex(h)
  local v = tonumber(h:sub(2), 16)
  return math.floor(v / 65536) % 256 / 255, math.floor(v / 256) % 256 / 255, v % 256 / 255
end

-- ------------------------------------------------------------------ geometry
local FORMAT = { { "VertexPosition", "float", 3 }, { "VertexNormal", "float", 3 } }
-- Indexed geometry: unique vertices + an index map, so shared corners are shaded once.
local INDEXED = os.getenv("R36_INDEXED") ~= "0"
local function boxGeo()
  local v, idx = {}, {}
  local faces = { { 1, 0, 0 }, { -1, 0, 0 }, { 0, 1, 0 }, { 0, -1, 0 }, { 0, 0, 1 }, { 0, 0, -1 } }
  for _, n in ipairs(faces) do
    local u = math.abs(n[2]) > 0.5 and { 1, 0, 0 } or { 0, 1, 0 }
    local w = { n[2] * u[3] - n[3] * u[2], n[3] * u[1] - n[1] * u[3], n[1] * u[2] - n[2] * u[1] }
    local base = #v
    for k = 1, 4 do
      local a = (k == 2 or k == 3) and 0.5 or -0.5
      local b = k >= 3 and 0.5 or -0.5
      v[#v + 1] = { n[1] * .5 + u[1] * a + w[1] * b, n[2] * .5 + u[2] * a + w[2] * b, n[3] * .5 + u[3] * a + w[3] * b, n[1], n[2], n[3] }
    end
    for _, k in ipairs({ 1, 2, 3, 1, 3, 4 }) do idx[#idx + 1] = base + k end
  end
  return v, idx
end
local function lathe(profile, radial)
  local v, idx = {}, {}
  for i = 1, #profile do
    local P = profile[i]
    for s = 0, radial do
      local A = 2 * math.pi * s / radial
      v[#v + 1] = { P[1] * math.cos(A), P[2], P[1] * math.sin(A), P[3] * math.cos(A), P[4], P[3] * math.sin(A) }
    end
  end
  for i = 1, #profile - 1 do
    for s = 0, radial - 1 do
      local a = (i - 1) * (radial + 1) + s + 1
      local b = i * (radial + 1) + s + 1
      idx[#idx + 1] = a; idx[#idx + 1] = b; idx[#idx + 1] = b + 1
      idx[#idx + 1] = a; idx[#idx + 1] = b + 1; idx[#idx + 1] = a + 1
    end
  end
  return v, idx
end
local function capsule(r, len, capSeg, radial)
  local pr = {}
  for i = 0, capSeg do local a = -math.pi / 2 + i * (math.pi / 2) / capSeg; pr[#pr + 1] = { r * math.cos(a), -len / 2 + r * math.sin(a), math.cos(a), math.sin(a) } end
  for i = 0, capSeg do local a = i * (math.pi / 2) / capSeg; pr[#pr + 1] = { r * math.cos(a), len / 2 + r * math.sin(a), math.cos(a), math.sin(a) } end
  return lathe(pr, radial)
end
local function sphere(r, ws, hs, frac)
  local pr = {}
  for i = 0, hs do local a = math.pi / 2 - i * (math.pi * frac) / hs; pr[#pr + 1] = { r * math.cos(a), r * math.sin(a), math.cos(a), math.sin(a) } end
  return lathe(pr, ws)
end
local vertexCount = {}
local function makeMesh(name, v, idx)
  local m
  if INDEXED then
    m = love.graphics.newMesh(FORMAT, v, "triangles", "static")
    m:setVertexMap(idx)
    vertexCount[name] = #v
  else -- expand indices into a flat triangle list (what the first version did)
    local flat = {}
    for i, k in ipairs(idx) do flat[i] = v[k] end
    m = love.graphics.newMesh(FORMAT, flat, "triangles", "static")
    vertexCount[name] = #flat
  end
  return m
end

-- ------------------------------------------------------------------ instance groups (FFI-backed per-instance buffers)
local INST_FORMAT = { { "iM0", "float", 4 }, { "iM1", "float", 4 }, { "iM2", "float", 4 }, { "iM3", "float", 4 }, { "iCol", "float", 4 } }
local function newGroup(mesh, capacity, usage)
  local data = love.data.newByteData(capacity * ffi.sizeof("Inst"))
  local ring = {}
  for i = 1, (usage == "static") and 1 or RING do ring[i] = love.graphics.newMesh(INST_FORMAT, capacity, "points", usage or "stream") end
  return { mesh = mesh, cap = capacity, n = 0, data = data, ptr = ffi.cast("Inst*", data:getFFIPointer()), ring = ring, inst = ring[1] }
end
local function put(g, m, r, gg, b)
  local p = g.ptr[g.n]
  for i = 0, 15 do p.m[i] = m[i + 1] end
  p.c[0], p.c[1], p.c[2], p.c[3] = r, gg, b, 1
  g.n = g.n + 1
end
local function flush(g)
  g.inst = g.ring[frameNo % #g.ring + 1]
  if g.n > 0 then g.inst:setVertices(g.data, 1, g.n) end
end
local function drawGroup(g)
  if g.n == 0 then return end
  for _, a in ipairs(INST_FORMAT) do g.mesh:attachAttribute(a[1], g.inst, "perinstance") end
  love.graphics.drawInstanced(g.mesh, g.n)
end

-- ------------------------------------------------------------------ scene
local tmp, tmp2, tmp3 = mat(), mat(), mat()
local function staticBox(x, y, z, w, h, d, color) put(staticInst, trs(tmp, x, y, z, w, h, d), hex(color)) end

local lineVerts = {}
local function seg(x1, y1, z1, x2, y2, z2, vertical) -- thin quad (ground lines are flat, net lines vertical)
  local w = 0.09
  local dx, dz = x2 - x1, z2 - z1
  local l = math.sqrt(dx * dx + dz * dz)
  local ox, oy, oz
  if vertical or l < 1e-4 then ox, oy, oz = (l < 1e-4) and w or -dz / l * w, 0, (l < 1e-4) and 0 or dx / l * w
  else ox, oy, oz = -dz / l * w, 0, dx / l * w end
  local function V(x, y, z) lineVerts[#lineVerts + 1] = { x, y, z, 0, 1, 0 } end
  V(x1 - ox, y1 - oy, z1 - oz); V(x1 + ox, y1 + oy, z1 + oz); V(x2 + ox, y2 + oy, z2 + oz)
  V(x1 - ox, y1 - oy, z1 - oz); V(x2 + ox, y2 + oy, z2 + oz); V(x2 - ox, y2 - oy, z2 - oz)
end
local function poly(pts, vertical) for i = 1, #pts - 1 do local a, b = pts[i], pts[i + 1]; seg(a[1], a[2], a[3], b[1], b[2], b[3], vertical) end end
local function rect(x1, z1, x2, z2) poly({ { x1, .035, z1 }, { x2, .035, z1 }, { x2, .035, z2 }, { x1, .035, z2 }, { x1, .035, z1 } }) end
local function arc(x, z, r, a0, a1)
  local p = {}
  for i = 0, 96 do local a = a0 + i / 96 * (a1 - a0); p[#p + 1] = { x + math.cos(a) * r, .04, z + math.sin(a) * r } end
  poly(p)
end

local function buildStadium()
  staticBox(0, -.6, 0, 175, 1, 125, "#354c48")
  rect(-52.5, -34, 52.5, 34); poly({ { 0, .04, -34 }, { 0, .04, 34 } }); arc(0, 0, 9.15, 0, 2 * math.pi); arc(0, 0, .22, 0, 2 * math.pi)
  for side = -1, 1, 2 do
    rect(side * 52.5, -20.16, side * 36, 20.16); rect(side * 52.5, -9.16, side * 47, 9.16)
    arc(side * 41.5, 0, .25, 0, 2 * math.pi)
    arc(side * 41.5, 0, 9.15, side < 0 and -1 or math.pi - 1, side < 0 and 1 or math.pi + 1)
    local gx = side * 52.5
    staticBox(gx, 1.8, -4.5, .18, 3.6, .18, "#ffffff"); staticBox(gx, 1.8, 4.5, .18, 3.6, .18, "#ffffff")
    staticBox(gx, 3.6, 0, .18, .18, 9.2, "#ffffff"); staticBox(gx + side * 2.4, 3.3, 0, .12, .12, 9, "#dce7df")
    for z = -4.5, 4.5, .5 do poly({ { side * 54.9, .1, z }, { side * 54.9, 3.3, z }, { side * 52.5, 3.6, z } }, true) end
    for y = .1, 3.4, .4 do poly({ { side * 54.9, y, -4.5 }, { side * 54.9, y, 4.5 } }, true) end
  end
  local palette = { "#edca39", "#254c77", "#d95043", "#b6d4d8", "#e5ebe0" }
  for side = -1, 1, 2 do
    for row = 0, 9 do
      local z = side * (44 + row * 1.5)
      staticBox(0, row * .85, z, 145, .9, 1.6, row % 2 == 1 and "#2f4358" or "#3e5367")
      for x = -70, 69.9, 1.2 do
        put(crowdInst, trs(tmp, x, row * .85 + 1, z, .5, .85, .5), hex(palette[(crowdInst.n * 7 + row) % 5 + 1]))
      end
    end
    staticBox(0, 10, side * 53, 150, .8, 23, "#172c42")
    for x = -50, 50, 25 do staticBox(x, 7, side * 47, .35, 14, .35, "#e1e8e9"); staticBox(x, 14, side * 47, 5, 1, 1, "#f5fcff") end
    for x = -48, 48, 24 do staticBox(x, .8, side * 39, 23.5, 1.6, .4, "#13273e") end
    local bx, bz = side * 20, 41
    staticBox(bx, 1.6, bz, 15, 3.2, 3, "#213c55"); staticBox(bx, 3.5, bz, 16, .3, 4, "#739dad")
    for i = 0, 6 do staticBox(bx - 6 + i * 2, 1, bz - 1.6, 1.1, 1, .7, "#83a4b3") end
  end
end

local function makePitchImage()
  local W, H = 1024, 512
  local id = love.image.newImageData(W, H)
  local p = ffi.cast("uint8_t*", id:getFFIPointer())
  for y = 0, H - 1 do
    for x = 0, W - 1 do
      local g = (math.floor(x * 14 / W) % 2 == 1) and 0.93 or 1.04
      local o = (y * W + x) * 4
      p[o], p[o + 1], p[o + 2], p[o + 3] = 0x36 * g, math.min(255, 0x85 * g), 0x4a * g, 255
    end
  end
  local seed = 13
  for i = 0, 44999 do
    seed = (seed * 16807) % 2147483647; local x = seed % W
    seed = (seed * 16807) % 2147483647; local y = seed % (H - 1)
    local d = (i % 2 == 1) and 6 or -8
    for k = 0, 1 do
      local o = ((y + k) * W + x) * 4
      for j = 0, 2 do p[o + j] = math.max(0, math.min(255, p[o + j] + d)) end
    end
  end
  local img = love.graphics.newImage(id, { mipmaps = true })
  img:setMipmapFilter("linear"); img:setFilter("linear", "linear")
  return img
end

-- ------------------------------------------------------------------ people
local LOCAL = {} -- per-part local matrices (relative to body or limb)
local function setupPeople()
  local kits = { { "#c81d25", "#ffffff", "#ffffff" }, { "#1d4ed8", "#0f172a", "#facc15" } }
  local skins, hairs = { "#c68c64", "#805039", "#e3b68c" }, { "#25201d", "#5b3525", "#b78b47" }
  for i = 0, 22 do
    local team = i % 2
    local p = { phase = i * 1.7, striped = team == 0 and i ~= 22, rot = 0 }
    local k = i == 22 and { "#fff12d", "#17212e", "#17212e" } or kits[team + 1]
    p.shirt, p.shorts, p.accent = { hex(k[1]) }, { hex(k[2]) }, { hex(k[3]) }
    p.skin, p.hair, p.boot = { hex(skins[i % 3 + 1]) }, { hex(hairs[i % 3 + 1]) }, { hex("#18212b") }
    local slot = math.floor(i / 2)
    p.hx = (team == 1 and 1 or -1) * (8 + (slot % 4) * 10); p.hz = -25 + (slot * 13) % 50
    p.x, p.z = p.hx, p.hz
    people[i + 1] = p
  end
  LOCAL.torso = trs(mat(), 0, 2.08, 0, 1, 1, 1)
  LOCAL.shorts = trs(mat(), 0, 1.45, 0, .83, .5, .57)
  LOCAL.stripe1 = trs(mat(), -.25, 2.1, .445, .12, .84, .035)
  LOCAL.stripe2 = trs(mat(), .12, 2.1, .445, .12, .84, .035)
  LOCAL.head = trs(mat(), 0, 3.01, 0, 1, 1, 1)
  LOCAL.hair = trs(mat(), 0, 3.1, 0, 1, 1, 1)
  LOCAL.thigh = trs(mat(), 0, -.38, 0, 1, 1, 1)
  LOCAL.shin = trs(mat(), 0, -.88, 0, 1, 1, 1)
  LOCAL.boot = trs(mat(), 0, -1.19, .13, .34, .2, .63)
  LOCAL.uparm = trs(mat(), 0, -.13, 0, 1, 1, 1)
  LOCAL.forearm = trs(mat(), 0, -.55, 0, 1, 1, 1)
end

local base, limb = mat(), mat()
local function emit(g, parent, loc, c) put(g, mul(tmp3, parent, loc), c[1], c[2], c[3]) end
local function personParts(p, t)
  local bob = math.abs(math.sin(t * 8 + p.phase)) * .09
  try(base, p.x, bob, p.z, p.rot)
  local stride = math.sin(t * 8 + p.phase) * .55
  emit(groups.torso, base, LOCAL.torso, p.shirt)
  emit(groups.box, base, LOCAL.shorts, p.shorts)
  if p.striped then emit(groups.box, base, LOCAL.stripe1, p.accent); emit(groups.box, base, LOCAL.stripe2, p.accent) end
  emit(groups.head, base, LOCAL.head, p.skin)
  emit(groups.hair, base, LOCAL.hair, p.hair)
  for side = -1, 1, 2 do
    mul(limb, base, trx(tmp2, side * .24, 1.35, 0, side < 0 and stride or -stride))
    emit(groups.thigh, limb, LOCAL.thigh, p.skin)
    emit(groups.shin, limb, LOCAL.shin, p.shirt)
    emit(groups.box, limb, LOCAL.boot, p.boot)
    mul(limb, base, trx(tmp2, side * .57, 2.45, 0, (side < 0 and -stride or stride) * .7))
    emit(groups.uparm, limb, LOCAL.uparm, p.shirt)
    emit(groups.forearm, limb, LOCAL.forearm, p.skin)
  end
end

-- ------------------------------------------------------------------ shader
local VS = [[
#pragma language glsl3
uniform mat4 uVP; uniform float uFlip;
attribute vec3 VertexNormal;
attribute vec4 iM0; attribute vec4 iM1; attribute vec4 iM2; attribute vec4 iM3; attribute vec4 iCol;
varying vec3 vN; varying vec3 vW; varying vec4 vC;
vec4 position(mat4 tp, vec4 vp) {
  mat4 M = mat4(iM0, iM1, iM2, iM3);
  vec4 w = M * vec4(vp.xyz, 1.0);
  vW = w.xyz; vN = mat3(M) * VertexNormal; vC = iCol;
  vec4 p = uVP * w; p.y *= uFlip; // LÖVE 11 canvases are y-flipped, LÖVE 12 render targets are not
  return p;
}
]]
local FS = [[
#pragma language glsl3
uniform vec3 uEye; uniform float uTex;
varying vec3 vN; varying vec3 vW; varying vec4 vC;
vec4 effect(vec4 color, Image tex, vec2 tc, vec2 sc) {
  vec3 n = normalize(vN);
  vec3 base = vC.rgb * mix(vec3(1.0), Texel(tex, (vW.xz + vec2(58.0, 38.0)) / vec2(116.0, 76.0)).rgb, uTex);
  vec3 L = normalize(vec3(-35.0, 75.0, 35.0)); float h = n.y * 0.5 + 0.5;
  vec3 amb = mix(vec3(0.27, 0.39, 0.22), vec3(0.85, 0.93, 1.0), h) * 0.65;
  float d = max(dot(n, L), 0.0); vec3 V = normalize(uEye - vW); vec3 H = normalize(L + V);
  float s = pow(max(dot(n, H), 0.0), 16.0) * 0.12;
  vec3 c = base * (amb + d * vec3(1.0, 0.95, 0.84)) + s; c = c / (c + vec3(0.55)) * 1.55;
  float f = clamp((length(uEye - vW) - 160.0) / 150.0, 0.0, 1.0);
  return vec4(mix(c, vec3(0.58, 0.73, 0.82), f), 1.0);
}
]]

-- ------------------------------------------------------------------ LÖVE callbacks
local function setResolution(i)
  resIndex = i
  local W, H = RES[i][1], RES[i][2]
  canvas = love.graphics.newCanvas(W, H)
  canvas:setFilter("linear", "linear")
  depth = love.graphics.newCanvas(W, H, { format = "depth24" })
end

local benchState
local prof = { build = 0, flush = 0, submit = 0, blit = 0, update = 0, n = 0 }
local clock = love.timer.getTime
function love.load(args)
  for _, a in ipairs(args or {}) do if a == "bench" then bench = true end end
  local t0 = love.timer.getTime()
  shader = love.graphics.newShader(VS, FS)
  meshes = {
    box = makeMesh("box", boxGeo()),
    torso = makeMesh("torso", capsule(.48, .65, 4, 10)),
    thigh = makeMesh("thigh", capsule(.15, .53, 4, 8)),
    shin = makeMesh("shin", capsule(.16, .3, 4, 8)),
    uparm = makeMesh("uparm", capsule(.15, .22, 4, 8)),
    forearm = makeMesh("forearm", capsule(.12, .48, 4, 8)),
    head = makeMesh("head", sphere(.34, 14, 12, 1)),
    hair = makeMesh("hair", sphere(.35, 14, 8, .53)),
    ball = makeMesh("ball", sphere(.48, 20, 14, 1)),
  }
  groups = {}
  for name, m in pairs(meshes) do groups[name] = newGroup(m, 23 * 4) end
  staticInst = newGroup(meshes.box, 128, "static")
  crowdInst = newGroup(meshes.box, 2400, "static")
  buildStadium()
  flush(staticInst); flush(crowdInst)
  lineMesh = love.graphics.newMesh(FORMAT, lineVerts, "triangles", "static")
  pitchImage = makePitchImage()
  pitchMesh = love.graphics.newMesh(FORMAT, {
    { -58, 0, -38, 0, 1, 0 }, { 58, 0, -38, 0, 1, 0 }, { 58, 0, 38, 0, 1, 0 },
    { -58, 0, -38, 0, 1, 0 }, { 58, 0, 38, 0, 1, 0 }, { -58, 0, 38, 0, 1, 0 } }, "triangles", "static")
  pitchMesh:setTexture(pitchImage)
  identInst = newGroup(pitchMesh, 1, "static"); put(identInst, mat(), 1, 1, 1); flush(identInst)
  lineInst = newGroup(lineMesh, 1, "static"); put(lineInst, mat(), .95, .96, .87); flush(lineInst)
  setupPeople()
  font, smallFont = love.graphics.newFont(28), love.graphics.newFont(18)
  setResolution(bench and 1 or resIndex)
  local perPerson = vertexCount.torso + vertexCount.head + vertexCount.hair + 2 * (vertexCount.thigh + vertexCount.shin + vertexCount.uparm + vertexCount.forearm) + 5 * vertexCount.box
  r36.log("vertices/frame ~%d (indexed=%s): people %d, crowd+static %d", perPerson * 22 + (crowdInst.n + staticInst.n) * vertexCount.box, tostring(INDEXED), perPerson * 22, (crowdInst.n + staticInst.n) * vertexCount.box)
  r36.log("football3d loaded in %.2fs: %d static, %d crowd, %d line verts", love.timer.getTime() - t0, staticInst.n, crowdInst.n, #lineVerts)
  if bench then benchState = { i = 1, frames = 0, t = 0, warm = 0 } end
end

local simT, ball = 0, { x = 0, z = 0 }
function love.update(dt)
  local u0 = clock()
  simT = simT + dt
  local t = simT
  ball.x, ball.z = math.sin(t * .21) * 40, math.sin(t * .33) * 22
  for i = 1, 22 do
    local p = people[i]
    local tx = p.hx * .6 + ball.x * .4 + math.sin(t * .5 + i) * 4
    local tz = p.hz * .7 + ball.z * .3 + math.cos(t * .4 + i) * 4
    local dx, dz = tx - p.x, tz - p.z
    local d = math.sqrt(dx * dx + dz * dz)
    if d > .05 then local sp = math.min(d, 6 * dt); p.x, p.z = p.x + dx / d * sp, p.z + dz / d * sp; p.rot = math.atan2(dx, dz) end
  end
  local ref = people[23]
  ref.x, ref.z = ball.x - 12 + math.sin(t * .3) * 3, ball.z + 9
  ref.rot = math.atan2(ball.x - ref.x, ball.z - ref.z)
  local lx = r36.stick()
  lookOffset = lookOffset + lx * dt * 1.5
  prof.update = prof.update + clock() - u0

  if benchState then
    local b = benchState
    b.warm = b.warm + 1
    if b.warm > 10 then b.frames, b.t = b.frames + 1, b.t + dt end
    if b.t >= 6 and not b.quitAt then
      local n = math.max(prof.n, 1)
      r36.log("RESULT res=%dx%d fps=%.1f mem=%.1fMB  ms/frame: update=%.2f build=%.2f flush=%.2f submit=%.2f blit+hud=%.2f", RES[b.i][1], RES[b.i][2], b.frames / b.t, collectgarbage("count") / 1024,
        prof.update / n * 1000, prof.build / n * 1000, prof.flush / n * 1000, prof.submit / n * 1000, prof.blit / n * 1000)
      for k in pairs(prof) do prof[k] = 0 end
      r36.shotRequested = true
      b.i = b.i + 1
      if b.i > #RES then b.quitAt = love.timer.getTime() + 1 else setResolution(b.i); b.frames, b.t, b.warm = 0, 0, 0 end
    end
    if b.quitAt and love.timer.getTime() > b.quitAt then love.event.quit() end
  end
end

function love.gamepadpressed(_, button)
  if button == "a" then setResolution(resIndex % #RES + 1) end
  if button == "b" then hud = not hud end
end

function love.draw()
  local prevCanvas = love.graphics.getCanvas()
  local c0 = clock()
  -- build per-frame instances
  frameNo = frameNo + 1
  for _, g in pairs(groups) do g.n = 0 end
  for i = 1, 22 do personParts(people[i], simT) end
  put(groups.ball, trs(tmp, ball.x, .48, ball.z, 1, 1, 1), 1, 1, .96)
  local c1 = clock()
  for _, g in pairs(groups) do flush(g) end
  local c2 = clock()

  local ref = people[23]
  local ex, ey, ez = ref.x, 3.0, ref.z
  local yaw = math.atan2(ball.x - ex, ball.z - ez) + lookOffset
  local dist = math.sqrt((ball.x - ex) ^ 2 + (ball.z - ez) ^ 2)
  local vp = mul(mat(), perspective(math.rad(75), 4 / 3, .08, 2000),
    lookAt(ex, ey, ez, ex + math.sin(yaw) * dist, .8, ez + math.cos(yaw) * dist))

  love.graphics.push("all")
  love.graphics.setCanvas({ canvas, depthstencil = depth })
  love.graphics.clear(.58, .73, .82, 1, true, 1)
  love.graphics.setDepthMode("lequal", true)
  love.graphics.setShader(shader)
  shader:send("uVP", "column", { { vp[1], vp[2], vp[3], vp[4] }, { vp[5], vp[6], vp[7], vp[8] }, { vp[9], vp[10], vp[11], vp[12] }, { vp[13], vp[14], vp[15], vp[16] } })
  shader:send("uEye", { ex, ey, ez })
  shader:send("uFlip", LOVE12 and 1 or -1)
  shader:send("uTex", 0)
  drawGroup(staticInst)
  drawGroup(crowdInst)
  for _, g in pairs(groups) do drawGroup(g) end
  drawGroup(lineInst)
  shader:send("uTex", 1)
  drawGroup(identInst)
  love.graphics.pop()
  local c3 = clock()

  -- upscale to the 1024x768 screen; HUD at full resolution
  love.graphics.setCanvas(prevCanvas)
  love.graphics.setColor(1, 1, 1)
  love.graphics.draw(canvas, 0, 0, 0, r36.W / canvas:getWidth(), r36.H / canvas:getHeight())
  if hud then
    love.graphics.setColor(0.05, 0.1, 0.15, 0.8)
    love.graphics.rectangle("fill", 16, 16, 380, 88, 10, 10)
    love.graphics.setColor(1, 1, 1)
    love.graphics.setFont(font)
    love.graphics.print(("RAY 0 : 0 DRA   %d fps"):format(love.timer.getFPS()), 30, 24)
    love.graphics.setFont(smallFont)
    love.graphics.print(("3D at %dx%d  (A: change, B: hide HUD)"):format(canvas:getWidth(), canvas:getHeight()), 30, 66)
  end
  local c4 = clock()
  prof.build, prof.flush, prof.submit, prof.blit, prof.n = prof.build + c1 - c0, prof.flush + c2 - c1, prof.submit + c3 - c2, prof.blit + c4 - c3, prof.n + 1
end
