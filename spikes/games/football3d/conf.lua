function love.conf(t)
  t.window.width, t.window.height = 1024, 768
  t.window.fullscreen = not os.getenv("R36_SIM")
  t.window.vsync = os.getenv("R36_VSYNC") and 1 or 0
end
