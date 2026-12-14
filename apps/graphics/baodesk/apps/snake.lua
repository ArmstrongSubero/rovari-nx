-- snake.lua
-- Armstrong Subero
--
-- Snake. The arrows steer, or click on a side of the head to turn there.
-- Esc leaves.

local S = screen
local CELL = 16
local COLS, ROWS = 40, 26
local TOP = 40

local function cell(x, y, c)
  S.rect(x * CELL + 1, TOP + y * CELL + 1, CELL - 2, CELL - 2, c)
end

local function play()
  S.clear(S.BLACK)
  S.rect(0, 0, S.W, TOP - 4, S.DKGREY)
  S.text(8, 10, "SNAKE   arrows or mouse to steer, Esc leaves", S.WHITE)

  local body = { {x = 10, y = 13}, {x = 9, y = 13}, {x = 8, y = 13} }
  local dx, dy = 1, 0
  local food
  local score = 0
  local occupied = {}

  local function key(x, y) return y * COLS + x end

  for _, p in ipairs(body) do
    occupied[key(p.x, p.y)] = true
    cell(p.x, p.y, S.GREEN)
  end

  local function place_food()
    repeat
      food = {x = math.random(0, COLS - 1), y = math.random(0, ROWS - 1)}
    until not occupied[key(food.x, food.y)]
    cell(food.x, food.y, S.RED)
  end

  place_food()
  local last = S.ms()
  local speed = 120

  while true do
    local k = S.key()
    while k do
      if k == S.ESC then return score end
      if k == S.UP and dy == 0 then dx, dy = 0, -1 end
      if k == S.DOWN and dy == 0 then dx, dy = 0, 1 end
      if k == S.LEFT and dx == 0 then dx, dy = -1, 0 end
      if k == S.RIGHT and dx == 0 then dx, dy = 1, 0 end
      k = S.key()
    end

    local mx, my, mb = S.mouse()
    if mb & 1 == 1 then
      local hx = body[1].x * CELL + CELL // 2
      local hy = TOP + body[1].y * CELL + CELL // 2
      local ax, ay = mx - hx, my - hy
      if math.abs(ax) > math.abs(ay) then
        if dx == 0 then dx, dy = (ax > 0) and 1 or -1, 0 end
      else
        if dy == 0 then dx, dy = 0, (ay > 0) and 1 or -1 end
      end
    end

    if S.ms() - last >= speed then
      last = S.ms()
      local head = {x = body[1].x + dx, y = body[1].y + dy}

      if head.x < 0 or head.y < 0 or head.x >= COLS or head.y >= ROWS
         or occupied[key(head.x, head.y)] then
        return score
      end

      table.insert(body, 1, head)
      occupied[key(head.x, head.y)] = true
      cell(head.x, head.y, S.GREEN)
      cell(body[2].x, body[2].y, S.DKGREEN)

      if head.x == food.x and head.y == food.y then
        score = score + 10
        if speed > 60 then speed = speed - 4 end
        S.text(S.W - 120, 10, string.format("score %4d", score),
               S.YELLOW, 1, S.DKGREY)
        place_food()
      else
        local tail = table.remove(body)
        occupied[key(tail.x, tail.y)] = nil
        cell(tail.x, tail.y, S.BLACK)
      end
    end

    S.sleep(10)
  end
end

S.cursor(true)
while true do
  local score = play()
  S.rect(170, 190, 300, 100, S.NAVY)
  S.box(170, 190, 300, 100, S.LTBLUE)
  S.text(250, 205, "GAME OVER", S.WHITE, 2)
  S.text(230, 245, string.format("score %d", score), S.YELLOW)
  S.text(195, 265, "Enter plays again, Esc leaves", S.GREY)
  local k
  repeat
    S.sleep(30)
    k = S.key()
  until k == S.ENTER or k == S.ESC
  if k == S.ESC then break end
end
