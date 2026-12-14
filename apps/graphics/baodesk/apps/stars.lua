-- stars.lua
-- Armstrong Subero
--
-- Stars, flying through a starfield. The mouse steers the centre. Esc
-- leaves.

local S = screen
local N = 90
local stars = {}
local shades = { S.DKGREY, S.GREY, S.SKY, S.WHITE }

local function new_star(s)
  s.x = math.random(-320, 320)
  s.y = math.random(-240, 240)
  s.z = math.random(64, 512)
  s.px = nil
end

for i = 1, N do
  stars[i] = {}
  new_star(stars[i])
end

S.clear(S.BLACK)
S.cursor(false)
S.text(8, 8, "STARS   the mouse steers, Esc leaves", S.GREY)

local t = 0
while true do
  local k = S.key()
  if k == S.ESC then break end

  local mx, my = S.mouse()
  local cx, cy = mx, my

  for _, s in ipairs(stars) do
    if s.px then S.rect(s.px, s.py, s.size, s.size, S.BLACK) end
    s.z = s.z - 8
    if s.z <= 8 then new_star(s) end
    local x = cx + s.x * 128 // s.z
    local y = cy + s.y * 128 // s.z
    if x < 0 or y < 24 or x >= S.W or y >= S.H then
      new_star(s)
    else
      local b = 4 - s.z // 128
      if b < 1 then b = 1 end
      s.size = (b > 2) and 2 or 1
      s.px, s.py = x, y
      S.rect(x, y, s.size, s.size, shades[b])
    end
  end

  t = t + 1
  if t % 50 == 0 then
    S.text(8, 8, "STARS   the mouse steers, Esc leaves", S.GREY, 1, S.BLACK)
  end
  S.sleep(16)
end
