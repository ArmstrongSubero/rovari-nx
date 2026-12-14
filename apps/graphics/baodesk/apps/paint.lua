-- paint.lua
-- Armstrong Subero
--
-- Paint. The left button draws, the right button rubs out. Click a colour
-- or a brush size on the bar. C clears, Esc leaves.

local S = screen
local BAR = 36
local colours = {
  S.BLACK, S.WHITE, S.GREY, S.DKGREY, S.RED, S.DKRED, S.ORANGE, S.YELLOW,
  S.GREEN, S.DKGREEN, S.TEAL, S.SKY, S.LTBLUE, S.BLUE, S.PURPLE, S.PINK,
  S.BROWN, S.NAVY
}
local sizes = { 2, 4, 8, 16 }
local colour, size = S.WHITE, 4

local function draw_bar()
  S.rect(0, 0, S.W, BAR, S.DKGREY)
  for i, c in ipairs(colours) do
    local x = 6 + (i - 1) * 24
    S.rect(x, 6, 20, 24, c)
    if c == colour then S.box(x - 2, 4, 24, 28, S.YELLOW) end
  end
  for i, s in ipairs(sizes) do
    local x = 450 + (i - 1) * 30
    S.rect(x, 4, 28, 28, S.BLACK)
    S.rect(x + 14 - s // 2, 18 - s // 2, s, s, S.WHITE)
    if s == size then S.box(x, 4, 28, 28, S.YELLOW) end
  end
  S.text(574, 10, "C Esc", S.GREY)
end

local function blank()
  S.rect(0, BAR, S.W, S.H - BAR, S.BLACK)
end

local function dab(x, y, c)
  if y - size // 2 < BAR then y = BAR + size // 2 end
  S.rect(x - size // 2, y - size // 2, size, size, c)
end

local function stroke(x0, y0, x1, y1, c)
  local dx, dy = x1 - x0, y1 - y0
  local n = math.max(math.abs(dx), math.abs(dy)) // math.max(1, size // 2)
  if n < 1 then n = 1 end
  for i = 0, n do
    dab(x0 + dx * i // n, y0 + dy * i // n, c)
  end
end

blank()
draw_bar()
S.cursor(true)
local lx, ly, was = 0, 0, 0

while true do
  local k = S.key()
  if k == S.ESC then break end
  if k == string.byte("c") or k == string.byte("C") then blank() end

  local x, y, b = S.mouse()
  if b ~= 0 and y < BAR then
    if was == 0 then
      for i, c in ipairs(colours) do
        local cx = 6 + (i - 1) * 24
        if x >= cx and x < cx + 20 then colour = c end
      end
      for i, s in ipairs(sizes) do
        local cx = 450 + (i - 1) * 30
        if x >= cx and x < cx + 28 then size = s end
      end
      draw_bar()
    end
  elseif b & 1 == 1 then
    if was & 1 == 1 then stroke(lx, ly, x, y, colour) else dab(x, y, colour) end
  elseif b & 2 == 2 then
    if was & 2 == 2 then stroke(lx, ly, x, y, S.BLACK) else dab(x, y, S.BLACK) end
  end

  lx, ly, was = x, y, b
  S.sleep(15)
end
