/****************************************************************************
 * apps/graphics/baodesk/luascreen.c
 *
 * Copyright (c) 2026 Armstrong Subero
 * SPDX-License-Identifier: Apache-2.0
 *
 * The Lua "screen" module, for apps the desktop runs full screen: drawing
 * on the 640x480 frame, the keyboard and the mouse, and time. F1 ends an
 * app from anywhere.
 *
 ****************************************************************************/

#include <nuttx/config.h>

#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include <lua.h>
#include <lauxlib.h>
#include <lualib.h>

#include "desk.h"

#define QUIT_TAG        "\001quit"

/****************************************************************************
 * Private Functions
 ****************************************************************************/

static void check_quit(lua_State *L)
{
  if (desk_quit_asked())
    {
      lua_pushstring(L, QUIT_TAG);
      lua_error(L);
    }
}

static void count_hook(lua_State *L, lua_Debug *ar)
{
  (void)ar;
  check_quit(L);
}

static int arg_int(lua_State *L, int i)
{
  return (int)luaL_checknumber(L, i);
}

static uint8_t arg_colour(lua_State *L, int i)
{
  return (uint8_t)((int)luaL_optnumber(L, i, C_WHITE) & 0x3f);
}

static int l_rgb(lua_State *L)
{
  int r = arg_int(L, 1);
  int g = arg_int(L, 2);
  int b = arg_int(L, 3);

  lua_pushinteger(L, RGB((r & 0xff) >> 6, (g & 0xff) >> 6, (b & 0xff) >> 6));
  return 1;
}

static int l_clear(lua_State *L)
{
  uint8_t c = (uint8_t)((int)luaL_optnumber(L, 1, C_BLACK) & 0x3f);

  gfx_begin();
  gfx_fill(0, 0, SCR_W, SCR_H, c);
  gfx_end();
  return 0;
}

static int l_rect(lua_State *L)
{
  gfx_begin();
  gfx_fill(arg_int(L, 1), arg_int(L, 2), arg_int(L, 3), arg_int(L, 4),
           arg_colour(L, 5));
  gfx_end();
  return 0;
}

static int l_box(lua_State *L)
{
  gfx_begin();
  gfx_box(arg_int(L, 1), arg_int(L, 2), arg_int(L, 3), arg_int(L, 4),
          arg_colour(L, 5));
  gfx_end();
  return 0;
}

static int l_pixel(lua_State *L)
{
  gfx_begin();
  gfx_pixel(arg_int(L, 1), arg_int(L, 2), arg_colour(L, 3));
  gfx_end();
  return 0;
}

static int l_line(lua_State *L)
{
  gfx_begin();
  gfx_line(arg_int(L, 1), arg_int(L, 2), arg_int(L, 3), arg_int(L, 4),
           arg_colour(L, 5));
  gfx_end();
  return 0;
}

static int l_circle(lua_State *L)
{
  gfx_begin();
  gfx_circle(arg_int(L, 1), arg_int(L, 2), arg_int(L, 3), arg_colour(L, 4),
             lua_toboolean(L, 5));
  gfx_end();
  return 0;
}

static int l_text(lua_State *L)
{
  int x = arg_int(L, 1);
  int y = arg_int(L, 2);
  const char *s = luaL_checkstring(L, 3);
  uint8_t c = arg_colour(L, 4);
  int scale = (int)luaL_optnumber(L, 5, 1);
  int bg = lua_isnoneornil(L, 6) ? -1 : (arg_int(L, 6) & 0x3f);

  gfx_begin();
  gfx_text(x, y, s, c, bg, scale < 1 ? 1 : scale > 8 ? 8 : scale);
  gfx_end();
  return 0;
}

static int l_textw(lua_State *L)
{
  lua_pushinteger(L, gfx_text_w(luaL_checkstring(L, 1),
                                (int)luaL_optnumber(L, 2, 1)));
  return 1;
}

static int l_key(lua_State *L)
{
  int k;

  check_quit(L);
  k = desk_key();
  if (k < 0)
    {
      lua_pushnil(L);
    }
  else
    {
      lua_pushinteger(L, k);
    }

  return 1;
}

static int l_mouse(lua_State *L)
{
  int x;
  int y;
  int b;

  desk_mouse(&x, &y, &b);
  lua_pushinteger(L, x);
  lua_pushinteger(L, y);
  lua_pushinteger(L, b);
  return 3;
}

static const struct
{
  const char *name;
  int usage;
}
g_keynames[] =
{
  { "up", 0x52 }, { "down", 0x51 }, { "left", 0x50 }, { "right", 0x4f },
  { "space", 0x2c }, { "enter", 0x28 }, { "esc", 0x29 }, { "tab", 0x2b },
  { "ctrl", 0xe0 }, { "shift", 0xe1 }, { "alt", 0xe2 },
  { "rctrl", 0xe4 }, { "rshift", 0xe5 }, { "ralt", 0xe6 },
};

static int l_down(lua_State *L)
{
  int usage = -1;

  desk_keys_update();
  if (lua_type(L, 1) == LUA_TNUMBER)
    {
      usage = arg_int(L, 1);
    }
  else
    {
      const char *n = luaL_checkstring(L, 1);
      size_t i;

      if (n[0] >= 'a' && n[0] <= 'z' && n[1] == 0)
        {
          usage = 0x04 + n[0] - 'a';
        }
      else if (n[0] >= '1' && n[0] <= '9' && n[1] == 0)
        {
          usage = 0x1e + n[0] - '1';
        }
      else if (n[0] == '0' && n[1] == 0)
        {
          usage = 0x27;
        }

      for (i = 0; i < sizeof(g_keynames) / sizeof(g_keynames[0]); i++)
        {
          if (strcmp(n, g_keynames[i].name) == 0)
            {
              usage = g_keynames[i].usage;
            }
        }
    }

  lua_pushboolean(L, desk_keydown(usage));
  return 1;
}

static int l_ms(lua_State *L)
{
  lua_pushinteger(L, (lua_Integer)desk_ms());
  return 1;
}

static int l_sleep(lua_State *L)
{
  int ms = arg_int(L, 1);

  check_quit(L);
  if (ms > 0)
    {
      usleep(ms * 1000);
    }

  check_quit(L);
  return 0;
}

static int l_cursor(lua_State *L)
{
  bao1x_scr_arrow(lua_toboolean(L, 1));
  return 0;
}

static int l_flush(lua_State *L)
{
  check_quit(L);
  gfx_begin();
  gfx_end();
  return 0;
}

static const luaL_Reg g_screen_funcs[] =
{
  { "rgb", l_rgb },
  { "clear", l_clear },
  { "rect", l_rect },
  { "box", l_box },
  { "pixel", l_pixel },
  { "line", l_line },
  { "circle", l_circle },
  { "text", l_text },
  { "textw", l_textw },
  { "key", l_key },
  { "mouse", l_mouse },
  { "down", l_down },
  { "ms", l_ms },
  { "sleep", l_sleep },
  { "cursor", l_cursor },
  { "flush", l_flush },
  { NULL, NULL }
};

static void set_int(lua_State *L, const char *name, int v)
{
  lua_pushinteger(L, v);
  lua_setfield(L, -2, name);
}

/****************************************************************************
 * Public Functions
 ****************************************************************************/

int luaopen_screen(lua_State *L)
{
  luaL_newlib(L, g_screen_funcs);
  set_int(L, "W", SCR_W);
  set_int(L, "H", SCR_H);

  set_int(L, "UP", KEY_UP);
  set_int(L, "DOWN", KEY_DOWN);
  set_int(L, "LEFT", KEY_LEFT);
  set_int(L, "RIGHT", KEY_RIGHT);
  set_int(L, "ENTER", KEY_ENTER);
  set_int(L, "ESC", KEY_ESC);
  set_int(L, "BS", KEY_BS);
  set_int(L, "PGUP", KEY_PGUP);
  set_int(L, "PGDN", KEY_PGDN);

  set_int(L, "BLACK", C_BLACK);
  set_int(L, "NAVY", C_NAVY);
  set_int(L, "BLUE", C_BLUE);
  set_int(L, "LTBLUE", C_LTBLUE);
  set_int(L, "SKY", C_SKY);
  set_int(L, "DKGREY", C_DKGREY);
  set_int(L, "GREY", C_GREY);
  set_int(L, "WHITE", C_WHITE);
  set_int(L, "RED", C_RED);
  set_int(L, "DKRED", C_DKRED);
  set_int(L, "ORANGE", C_ORANGE);
  set_int(L, "YELLOW", C_YELLOW);
  set_int(L, "GREEN", C_GREEN);
  set_int(L, "DKGREEN", C_DKGREEN);
  set_int(L, "TEAL", C_TEAL);
  set_int(L, "PURPLE", C_PURPLE);
  set_int(L, "PINK", C_PINK);
  set_int(L, "BROWN", C_BROWN);
  return 1;
}

static int run(lua_State *L, int status, FAR char *err, int errlen)
{
  if (status == LUA_OK)
    {
      lua_sethook(L, count_hook, LUA_MASKCOUNT, 5000);
      status = lua_pcall(L, 0, 0, 0);
    }

  err[0] = 0;
  if (status != LUA_OK)
    {
      const char *msg = lua_tostring(L, -1);

      if (msg != NULL && strcmp(msg, QUIT_TAG) == 0)
        {
          status = LUA_OK;
        }
      else
        {
          snprintf(err, errlen, "%s", msg ? msg : "unknown error");
        }
    }

  lua_close(L);
  desk_quit_clear();
  return status == LUA_OK ? 0 : -1;
}

static lua_State *new_state(void)
{
  lua_State *L = luaL_newstate();

  if (L != NULL)
    {
      luaL_openlibs(L);
      luaL_requiref(L, "screen", luaopen_screen, 1);
      lua_pop(L, 1);
      gfx_begin();
      gfx_fill(0, 0, SCR_W, SCR_H, C_BLACK);
      gfx_end();
      bao1x_scr_arrow(false);
    }

  return L;
}

int desk_run_lua_file(FAR const char *path, FAR char *err, int errlen)
{
  lua_State *L = new_state();

  if (L == NULL)
    {
      snprintf(err, errlen, "not enough memory for Lua");
      return -1;
    }

  return run(L, luaL_loadfile(L, path), err, errlen);
}

int desk_run_lua_string(FAR const char *name, FAR const char *src,
                        FAR char *err, int errlen)
{
  lua_State *L = new_state();
  char chunk[32];

  if (L == NULL)
    {
      snprintf(err, errlen, "not enough memory for Lua");
      return -1;
    }

  snprintf(chunk, sizeof(chunk), "=%s", name);
  return run(L, luaL_loadbuffer(L, src, strlen(src), chunk), err, errlen);
}

int desk_run_lua_buffer(FAR const char *name, FAR const char *src,
                        size_t len, FAR char *err, int errlen)
{
  lua_State *L = new_state();
  char chunk[32];

  if (L == NULL)
    {
      snprintf(err, errlen, "not enough memory for Lua");
      return -1;
    }

  snprintf(chunk, sizeof(chunk), "=%s", name);
  return run(L, luaL_loadbuffer(L, src, len, chunk), err, errlen);
}
