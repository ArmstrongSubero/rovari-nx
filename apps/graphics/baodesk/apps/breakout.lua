-- breakout.lua
-- Armstrong Subero
--
-- Breakout. The mouse or the arrows move the paddle, Esc leaves.

local S = screen
local TOP = 32
local PW, PH, PY = 80, 10, 440
local BW, BH = 60, 18
local brick_colours = { S.RED, S.ORANGE, S.YELLOW, S.GREEN, S.SKY }

local function game()
  S.clear(S.BLACK)
  S.rect(0, 0, S.W, TOP - 4, S.DKGREY)
  S.text(8, 6, "BREAKOUT   mouse or arrows, Esc leaves", S.WHITE)

  local bricks = {}
  local left = 0
  for r = 1, 5 do
    for c = 0, 9 do
      local x, y = 12 + c * 62, TOP + 30 + (r - 1) * 22
      bricks[#bricks + 1] = {x = x, y = y, c = brick_colours[r], alive = true}
      S.rect(x, y, BW, BH, brick_colours[r])
      left = left + 1
    end
  end

  local px = S.W // 2 - PW // 2
  local bx, by = S.W // 2, PY - 20
  local vx, vy = 3, -4
  local lives, score = 3, 0

  local function hud()
    S.text(S.W - 230, 6, string.format("score %4d   lives %d", score, lives),
           S.YELLOW, 1, S.DKGREY)
  end

  hud()
  S.rect(px, PY, PW, PH, S.WHITE)

  while true do
    local k = S.key()
    if k == S.ESC then return nil end

    local mx = S.mouse()
    local npx = px
    if S.down("left") then npx = px - 8
    elseif S.down("right") then npx = px + 8
    else npx = mx - PW // 2 end
    if npx < 0 then npx = 0 end
    if npx > S.W - PW then npx = S.W - PW end
    if npx ~= px then
      S.rect(px, PY, PW, PH, S.BLACK)
      px = npx
      S.rect(px, PY, PW, PH, S.WHITE)
    end

    S.rect(bx - 3, by - 3, 7, 7, S.BLACK)
    bx, by = bx + vx, by + vy

    if bx < 4 then bx, vx = 4, -vx end
    if bx > S.W - 5 then bx, vx = S.W - 5, -vx end
    if by < TOP + 4 then by, vy = TOP + 4, -vy end

    if vy > 0 and by + 3 >= PY and by < PY + PH and bx >= px and bx < px + PW then
      vy = -vy
      vx = (bx - (px + PW // 2)) // 8
      if vx == 0 then vx = (math.random(2) == 1) and 1 or -1 end
      S.rect(px, PY, PW, PH, S.WHITE)
    end

    for _, b in ipairs(bricks) do
      if b.alive and bx >= b.x and bx < b.x + BW and by >= b.y and by < b.y + BH then
        b.alive = false
        S.rect(b.x, b.y, BW, BH, S.BLACK)
        vy = -vy
        score = score + 10
        left = left - 1
        hud()
        break
      end
    end

    if left == 0 then return score, true end

    if by > S.H then
      lives = lives - 1
      hud()
      if lives == 0 then return score, false end
      bx, by, vx, vy = px + PW // 2, PY - 20, 3, -4
      S.sleep(500)
    end

    S.rect(bx - 3, by - 3, 7, 7, S.WHITE)
    S.sleep(12)
  end
end

S.cursor(false)
while true do
  local score, won = game()
  if score == nil then break end
  S.rect(170, 190, 300, 100, S.NAVY)
  S.box(170, 190, 300, 100, S.LTBLUE)
  S.text(won and 258 or 250, 205, won and "YOU WIN" or "GAME OVER", S.WHITE, 2)
  S.text(230, 245, string.format("score %d", score), S.YELLOW)
  S.text(195, 265, "Enter plays again, Esc leaves", S.GREY)
  local k
  repeat
    S.sleep(30)
    k = S.key()
  until k == S.ENTER or k == S.ESC
  if k == S.ESC then break end
end
