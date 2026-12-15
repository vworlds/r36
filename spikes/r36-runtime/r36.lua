-- r36.lua — shared runtime for R36 games (spike version)
-- Usage: first line of a game's main.lua:  local r36 = require "r36"
-- Found through LUA_PATH (set by `r36 run` on the laptop and by the launcher on the console).
--
-- Gives every game the same behaviour on laptop and console:
--   * virtual gamepad: r36.down("a"), r36.pressed callbacks via love.gamepadpressed(joystick, button)
--   * Start+Select held 1 s quits back to the launcher
--   * remote screenshot: touch $R36_RUN/shot.request -> writes $R36_RUN/shot.png
--   * friendly crash screen + crash.log
--   * simulator mode (R36_SIM=1): the game draws into a 1024x768 screen inside a console skin

-- LÖVE switches the LuaJIT compiler off on arm64; modern LuaJIT 2.1 is fine there and ~20x faster.
if jit then jit.on() end

local r36 = { W = 1024, H = 768 }
local SIM = os.getenv("R36_SIM") == "1"
local RUN = os.getenv("R36_RUN") or "/tmp/r36"
r36.sim = SIM
os.execute('mkdir -p "' .. RUN .. '"')

io.stdout:setvbuf("line")
local function log(fmt, ...) print(("[r36] " .. fmt):format(...)) end
r36.log = log

-- ---------------------------------------------------------------- input
-- Names follow LÖVE's gamepad buttons, so ordinary LÖVE code works too.
local BUTTONS = { "a", "b", "x", "y", "dpup", "dpdown", "dpleft", "dpright",
  "leftshoulder", "rightshoulder", "start", "back", "leftstick", "rightstick" }
local KEYMAP = { -- simulator keyboard -> gamepad
  z = "a", x = "b", a = "x", s = "y", up = "dpup", down = "dpdown", left = "dpleft", right = "dpright",
  q = "leftshoulder", w = "rightshoulder", ["return"] = "start", rshift = "back", backspace = "back",
}
local held, virtual = {}, {}
local injected = {}  -- buttons pressed through $R36_RUN/input (remote testing)

function r36.down(b)
  if held[b] or injected[b] then return true end
  for _, j in ipairs(love.joystick.getJoysticks()) do
    if j:isGamepad() and j:isGamepadDown(b) then return true end
  end
  return false
end

-- stick as a vector, with the d-pad as fallback (so keyboard works in the simulator)
function r36.stick(which)
  local x, y = 0, 0
  for _, j in ipairs(love.joystick.getJoysticks()) do
    if j:isGamepad() then
      x = j:getGamepadAxis(which == "right" and "rightx" or "leftx")
      y = j:getGamepadAxis(which == "right" and "righty" or "lefty")
    end
  end
  if which ~= "right" then
    if r36.down("dpleft") then x = -1 elseif r36.down("dpright") then x = 1 end
    if r36.down("dpup") then y = -1 elseif r36.down("dpdown") then y = 1 end
  end
  if math.abs(x) < 0.2 then x = 0 end
  if math.abs(y) < 0.2 then y = 0 end
  return x, y
end

local function fire(b, isDown)
  local cb = isDown and love.gamepadpressed or love.gamepadreleased
  if cb then cb(virtual, b) end
end

-- ---------------------------------------------------------------- skin (simulator only)
local canvas, skinW, skinH, scale, ox, oy
local SKIN_COLOR = { 0.13, 0.14, 0.18 }
local function layout()
  local ww, wh = love.graphics.getDimensions()
  skinW, skinH = ww, wh
  local maxW, maxH = ww * 0.62, wh * 0.86
  scale = math.min(maxW / r36.W, maxH / r36.H)
  ox, oy = (ww - r36.W * scale) / 2, (wh - r36.H * scale) / 2
end

local function drawButton(x, y, r, label, on)
  love.graphics.setColor(on and { 1, 0.85, 0.2 } or { 0.32, 0.34, 0.4 })
  love.graphics.circle("fill", x, y, r)
  love.graphics.setColor(on and { 0.1, 0.1, 0.1 } or { 0.85, 0.85, 0.9 })
  love.graphics.printf(label, x - r, y - 7, r * 2, "center")
end

local skinFont
local function drawSkin()
  local g = love.graphics
  skinFont = skinFont or g.newFont(14)
  local prevFont = g.getFont()
  g.setFont(skinFont)
  g.clear(0.06, 0.06, 0.08)
  g.setColor(SKIN_COLOR)
  g.rectangle("fill", ox - 260 * scale - 40, oy - 50, r36.W * scale + 520 * scale + 80, r36.H * scale + 100, 60, 60)
  g.setColor(0, 0, 0)
  g.rectangle("fill", ox - 12, oy - 12, r36.W * scale + 24, r36.H * scale + 24, 10, 10)
  g.setColor(1, 1, 1)
  g.draw(canvas, ox, oy, 0, scale, scale)
  local r = 22
  -- d-pad on the left
  local lx, ly = ox - 150 * scale - 20, oy + r36.H * scale * 0.35
  drawButton(lx, ly - 2.2 * r, r, "^", r36.down("dpup"))
  drawButton(lx, ly + 2.2 * r, r, "v", r36.down("dpdown"))
  drawButton(lx - 2.2 * r, ly, r, "<", r36.down("dpleft"))
  drawButton(lx + 2.2 * r, ly, r, ">", r36.down("dpright"))
  drawButton(lx, oy + r36.H * scale * 0.8, r * 1.6, "L", false)
  -- ABXY on the right
  local rx, ry = ox + r36.W * scale + 150 * scale + 20, oy + r36.H * scale * 0.35
  drawButton(rx + 2.2 * r, ry, r, "A", r36.down("a"))
  drawButton(rx, ry + 2.2 * r, r, "B", r36.down("b"))
  drawButton(rx, ry - 2.2 * r, r, "X", r36.down("x"))
  drawButton(rx - 2.2 * r, ry, r, "Y", r36.down("y"))
  drawButton(rx, oy + r36.H * scale * 0.8, r * 1.6, "R", false)
  -- shoulders, start/select
  drawButton(ox + 40, oy - 30, 16, "L1", r36.down("leftshoulder"))
  drawButton(ox + r36.W * scale - 40, oy - 30, 16, "R1", r36.down("rightshoulder"))
  drawButton(ox + r36.W * scale / 2 - 50, oy + r36.H * scale + 28, 16, "Sel", r36.down("back"))
  drawButton(ox + r36.W * scale / 2 + 50, oy + r36.H * scale + 28, 16, "St", r36.down("start"))
  g.setColor(0.6, 0.6, 0.7)
  g.print("Keys: arrows=d-pad  Z=A X=B A=X S=Y  Q/W=L1/R1  Enter=Start  Backspace=Select  F12=screenshot", 10, skinH - 22)
  g.setFont(prevFont)
end

-- ---------------------------------------------------------------- screenshots / remote input
local function takeShot(path)
  love.graphics.captureScreenshot(function(img)
    local data = img:encode("png")
    local f = io.open(path, "wb")
    if f then f:write(data:getString()); f:close(); log("screenshot %s", path) end
  end)
end

local function exists(p) local f = io.open(p, "r"); if f then f:close() return true end end

local pollT = 0
local function pollRemote(dt)
  pollT = pollT + dt
  if pollT < 0.25 then return end
  pollT = 0
  local rf = io.open(RUN .. "/shot.request", "r")
  if rf then
    local what = rf:read("*a"); rf:close(); os.remove(RUN .. "/shot.request")
    r36.shotRequested = what:match("window") and "window" or true
  end
  -- $R36_RUN/input contains lines like "press a 0.2" (button, seconds)
  local f = io.open(RUN .. "/input", "r")
  if f then
    local txt = f:read("*a"); f:close(); os.remove(RUN .. "/input")
    for b, secs in txt:gmatch("press%s+(%w+)%s*([%d%.]*)") do
      injected[b] = love.timer.getTime() + (tonumber(secs) or 0.15)
      fire(b, true)
      log("input %s", b)
    end
  end
  for b, untilT in pairs(injected) do
    if love.timer.getTime() > untilT then injected[b] = nil; fire(b, false) end
  end
end

-- ---------------------------------------------------------------- crash screen
function love.errorhandler(msg)
  local trace = debug.traceback(tostring(msg), 2)
  log("CRASH %s", trace)
  local f = io.open(RUN .. "/crash.log", "w"); if f then f:write(trace); f:close() end
  if not love.window or not love.graphics or not love.event then return end
  if not love.window.isOpen() then pcall(love.window.setMode, 1024, 768) end
  love.graphics.reset(); love.graphics.origin()
  local font = love.graphics.newFont(22)
  return function()
    love.event.pump()
    for e, a, b in love.event.poll() do
      if e == "quit" or (e == "keypressed" and a == "escape") or (e == "gamepadpressed" and (b == "start" or b == "back")) then return 1 end
    end
    love.graphics.clear(0.35, 0.1, 0.15)
    love.graphics.setFont(font); love.graphics.setColor(1, 1, 1)
    love.graphics.printf("Oops! The game crashed.\nAsk Claude to look at crash.log :)\n\nPress START to go back.\n\n" .. trace,
      40, 40, love.graphics.getWidth() - 80)
    love.graphics.present()
    love.timer.sleep(0.05)
  end
end

-- ---------------------------------------------------------------- main loop
local quitHold = 0
function love.run()
  if SIM then
    love.window.setMode(1600, 900, { resizable = true, vsync = 1 })
    love.window.setTitle("R36 simulator")
    canvas = love.graphics.newCanvas(r36.W, r36.H)
    layout()
    -- the game sees a 1024x768 screen
    local gw, gh, gd = love.graphics.getWidth, love.graphics.getHeight, love.graphics.getDimensions
    love.graphics.getWidth = function() return r36.W end
    love.graphics.getHeight = function() return r36.H end
    love.graphics.getDimensions = function() return r36.W, r36.H end
    r36._realDims = gd
  end
  log("start sim=%s run=%s", tostring(SIM), RUN)
  if love.load then love.load(love.arg.parseGameArguments(arg), arg) end
  love.timer.step()
  return function()
    love.event.pump()
    for name, a, b, c, d, e, f in love.event.poll() do
      if name == "quit" then if not love.quit or not love.quit() then return a or 0 end end
      if SIM and name == "resize" then layout() end
      if SIM and (name == "keypressed" or name == "keyreleased") and KEYMAP[a] then
        held[KEYMAP[a]] = name == "keypressed" or nil
        fire(KEYMAP[a], name == "keypressed")
      end
      if name == "keypressed" and a == "f12" then r36.shotRequested = true end
      love.handlers[name](a, b, c, d, e, f)
    end
    local dt = love.timer.step()
    pollRemote(dt)
    if r36.down("start") and r36.down("back") then
      quitHold = quitHold + dt
      if quitHold > 1 then log("quit combo"); return 0 end
    else quitHold = 0 end
    if love.update then love.update(dt) end
    if love.graphics.isActive() then
      if SIM then
        love.graphics.setCanvas({ canvas, depth = true })
        love.graphics.clear(0, 0, 0)
        if love.draw then love.draw() end
        love.graphics.setCanvas()
        love.graphics.origin(); love.graphics.setColor(1, 1, 1)
        local sw, sh = r36._realDims()
        skinW, skinH = sw, sh
        drawSkin()
      else
        love.graphics.origin(); love.graphics.clear(0, 0, 0)
        if love.draw then love.draw() end
      end
      if r36.shotRequested then
        local kind = r36.shotRequested
        r36.shotRequested = false
        if kind == "window" then takeShot(RUN .. "/window.png")
        elseif SIM then -- save only the game screen, like on the console
          local data = canvas:newImageData()
          local f = io.open(RUN .. "/shot.png", "wb"); f:write(data:encode("png"):getString()); f:close()
          log("screenshot %s/shot.png", RUN)
        else takeShot(RUN .. "/shot.png") end
      end
      love.graphics.present()
    end
    love.timer.sleep(0.001)
  end
end

return r36
