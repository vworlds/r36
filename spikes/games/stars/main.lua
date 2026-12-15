local r36 = require "r36"

local player = { x = 512, y = 700, speed = 520 }
local stars, timer, score, lives = {}, 0, 0, 3
local big

function love.load()
  big = love.graphics.newFont(40)
  r36.log("Star Catcher loaded")
end

function love.update(dt)
  if lives <= 0 then return end
  local sx = r36.stick()
  player.x = math.max(60, math.min(r36.W - 60, player.x + sx * player.speed * dt))
  timer = timer - dt
  if timer <= 0 then
    timer = 0.7
    table.insert(stars, { x = math.random(40, r36.W - 40), y = -20, v = math.random(160, 320) })
  end
  for i = #stars, 1, -1 do
    local s = stars[i]
    s.y = s.y + s.v * dt
    if math.abs(s.x - player.x) < 70 and math.abs(s.y - player.y) < 30 then
      score = score + 1; table.remove(stars, i)
    elseif s.y > r36.H + 20 then
      lives = lives - 1; table.remove(stars, i)
    end
  end
end

function love.gamepadpressed(_, button)
  if button == "a" and lives <= 0 then stars, score, lives = {}, 0, 3 end
end

function love.draw()
  love.graphics.clear(0.05, 0.07, 0.2)
  love.graphics.setColor(1, 0.9, 0.2)
  for _, s in ipairs(stars) do love.graphics.circle("fill", s.x, s.y, 16, 5) end
  love.graphics.setColor(0.4, 0.8, 1)
  love.graphics.rectangle("fill", player.x - 60, player.y - 15, 120, 30, 8, 8)
  love.graphics.setColor(1, 1, 1)
  love.graphics.setFont(big)
  love.graphics.print("Score " .. score .. "   Lives " .. lives, 20, 20)
  if lives <= 0 then love.graphics.printf("GAME OVER - press A", 0, 340, r36.W, "center") end
end
