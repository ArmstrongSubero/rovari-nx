-- hello.lua
-- Armstrong Subero
--
local S = screen
S.clear(S.NAVY)
S.text(40, 40, "Hello from the USB drive!", S.YELLOW, 3)
S.circle(320, 260, 80, S.GREEN, true)
S.circle(320, 260, 100, S.WHITE)
repeat S.sleep(30) until S.key() == S.ESC
