############################################################################
# apps/games/baodoom/Makefile
#
# Copyright (c) 2026 Armstrong Subero
# SPDX-License-Identifier: GPL-2.0-or-later
#
# Fetches Graham Sanderson's RP2040 Doom at a fixed commit, applies
# patch_doom.py and builds it with the NuttX port in port/.
#
############################################################################

include $(APPDIR)/Make.defs

PROGNAME  = doom
PRIORITY  = $(CONFIG_GAMES_BAODOOM_PRIORITY)
STACKSIZE = $(CONFIG_GAMES_BAODOOM_STACKSIZE)
MODULE    = $(CONFIG_GAMES_BAODOOM)

DOOM_COMMIT = $(patsubst "%",%,$(strip $(CONFIG_GAMES_BAODOOM_COMMIT)))
DOOM_URL    = https://github.com/kilograham/rp2040-doom
DOOM_DIR    = rp2040-doom
DOOM_SRC    = $(DOOM_DIR)$(DELIM)src

MAINSRC = port/doom_main.c

CSRCS  = port/port.c port/i_timer.c port/i_input.c port/i_video.c
CSRCS += port/nx_video.c port/i_sound.c port/piconet.c
CSRCS += $(DOOM_SRC)/pico/i_system.c
CSRCS += $(DOOM_SRC)/m_argv.c $(DOOM_SRC)/m_misc.c $(DOOM_SRC)/aes_prng.c $(DOOM_SRC)/d_event.c
CSRCS += $(DOOM_SRC)/d_iwad.c $(DOOM_SRC)/d_loop.c $(DOOM_SRC)/d_mode.c $(DOOM_SRC)/deh_str.c
CSRCS += $(DOOM_SRC)/gusconf.c $(DOOM_SRC)/midifile.c $(DOOM_SRC)/mus2mid.c $(DOOM_SRC)/m_bbox.c
CSRCS += $(DOOM_SRC)/m_cheat.c $(DOOM_SRC)/m_config.c $(DOOM_SRC)/m_controls.c $(DOOM_SRC)/m_fixed.c
CSRCS += $(DOOM_SRC)/net_client.c $(DOOM_SRC)/sha1.c $(DOOM_SRC)/memio.c $(DOOM_SRC)/tables.c
CSRCS += $(DOOM_SRC)/v_diskicon.c $(DOOM_SRC)/v_video.c $(DOOM_SRC)/w_checksum.c $(DOOM_SRC)/w_main.c
CSRCS += $(DOOM_SRC)/w_wad.c $(DOOM_SRC)/w_file.c $(DOOM_SRC)/w_file_posix.c $(DOOM_SRC)/w_file_memory.c
CSRCS += $(DOOM_SRC)/w_merge.c $(DOOM_SRC)/z_zone.c $(DOOM_SRC)/tiny_huff.c $(DOOM_SRC)/musx_decoder.c
CSRCS += $(DOOM_SRC)/image_decoder.c
CSRCS += $(DOOM_SRC)/doom/am_map.c $(DOOM_SRC)/doom/deh_ammo.c $(DOOM_SRC)/doom/deh_bexstr.c $(DOOM_SRC)/doom/deh_cheat.c
CSRCS += $(DOOM_SRC)/doom/deh_doom.c $(DOOM_SRC)/doom/deh_frame.c $(DOOM_SRC)/doom/deh_misc.c $(DOOM_SRC)/doom/deh_ptr.c
CSRCS += $(DOOM_SRC)/doom/deh_sound.c $(DOOM_SRC)/doom/deh_thing.c $(DOOM_SRC)/doom/deh_weapon.c $(DOOM_SRC)/doom/d_items.c
CSRCS += $(DOOM_SRC)/doom/d_main.c $(DOOM_SRC)/doom/d_net.c $(DOOM_SRC)/doom/doomdef.c $(DOOM_SRC)/doom/doomstat.c
CSRCS += $(DOOM_SRC)/doom/dstrings.c $(DOOM_SRC)/doom/f_finale.c $(DOOM_SRC)/doom/f_wipe.c $(DOOM_SRC)/doom/g_game.c
CSRCS += $(DOOM_SRC)/doom/hu_lib.c $(DOOM_SRC)/doom/hu_stuff.c $(DOOM_SRC)/doom/info.c $(DOOM_SRC)/doom/m_menu.c
CSRCS += $(DOOM_SRC)/doom/m_random.c $(DOOM_SRC)/doom/p_ceilng.c $(DOOM_SRC)/doom/p_doors.c $(DOOM_SRC)/doom/p_enemy.c
CSRCS += $(DOOM_SRC)/doom/p_floor.c $(DOOM_SRC)/doom/p_inter.c $(DOOM_SRC)/doom/p_lights.c $(DOOM_SRC)/doom/p_map.c
CSRCS += $(DOOM_SRC)/doom/p_maputl.c $(DOOM_SRC)/doom/p_mobj.c $(DOOM_SRC)/doom/p_plats.c $(DOOM_SRC)/doom/p_pspr.c
CSRCS += $(DOOM_SRC)/doom/p_saveg.c $(DOOM_SRC)/doom/p_setup.c $(DOOM_SRC)/doom/p_sight.c $(DOOM_SRC)/doom/p_spec.c
CSRCS += $(DOOM_SRC)/doom/p_switch.c $(DOOM_SRC)/doom/p_telept.c $(DOOM_SRC)/doom/p_tick.c $(DOOM_SRC)/doom/p_user.c
CSRCS += $(DOOM_SRC)/doom/r_bsp.c $(DOOM_SRC)/doom/r_data_whd.c $(DOOM_SRC)/doom/r_data.c $(DOOM_SRC)/doom/r_draw.c
CSRCS += $(DOOM_SRC)/doom/r_main.c $(DOOM_SRC)/doom/r_plane.c $(DOOM_SRC)/doom/r_segs.c $(DOOM_SRC)/doom/r_sky.c
CSRCS += $(DOOM_SRC)/doom/r_things.c $(DOOM_SRC)/doom/s_sound.c $(DOOM_SRC)/doom/sounds.c $(DOOM_SRC)/doom/statdump.c
CSRCS += $(DOOM_SRC)/doom/st_lib.c $(DOOM_SRC)/doom/st_stuff.c $(DOOM_SRC)/doom/wi_stuff.c

CXXEXT  = .cpp
CXXSRCS = $(DOOM_SRC)/pd_render.cpp

DOOM_DEFS  = -DSHRINK_MOBJ=1 -DDOOM_ONLY=1 -DDOOM_SMALL=1 -DDOOM_CONST=1 -DSOUND_LOW_PASS=1 -DNUM_SOUND_CHANNELS=8
DOOM_DEFS += -DNO_USE_CHECKSUM=1 -DNO_USE_RELOAD=1 -DUSE_SINGLE_IWAD=1 -DNO_USE_WIPE=1 -DNO_USE_JOYSTICK=1 -DNO_USE_DEH=1
DOOM_DEFS += -DNO_USE_MUSIC_PACKS=1 -DUSE_FLAT_MAX_256=1 -DUSE_MEMMAP_ONLY=1 -DUSE_LIGHTMAP_INDEXES=1 -DUSE_ERASE_FRAME=1 -DNO_DRAW_MID=1
DOOM_DEFS += -DNO_DRAW_TOP=1 -DNO_DRAW_BOTTOM=1 -DNO_DRAW_MASKED=1 -DNO_DRAW_SKY=1 -DNO_DRAW_SPRITES=1 -DNO_DRAW_PSPRITES=1
DOOM_DEFS += -DNO_VISPLANE_GUTS=1 -DNO_VISPLANE_CACHES=1 -DNO_DRAWSEGS=1 -DNO_VISSPRITES=1 -DNO_MASKED_FLOOR_CLIP=1 -DPD_DRAW_COLUMNS=1
DOOM_DEFS += -DPD_DRAW_MARKERS=1 -DPD_DRAW_PLANES=1 -DPD_SCALE_SORT=1 -DPD_CLIP_WALLS=1 -DPD_QUANTIZE=1 -DPD_SANITY=1
DOOM_DEFS += -DPD_COLUMNS=1 -DPICO_DOOM=1 -DNO_USE_DS_COLORMAP=1 -DNO_USE_DC_COLORMAP=1 -DUSE_READONLY_MMAP=1 -DNO_USE_TIMIDITY=1
DOOM_DEFS += -DNO_USE_GUS=1 -DNO_USE_LIBSAMPLERATE=1 -DNO_USE_STATE_MISC -DUSE_RAW_MAPNODE=1 -DUSE_RAW_MAPVERTEX=1 -DUSE_RAW_MAPSEG=1
DOOM_DEFS += -DUSE_RAW_MAPLINEDEF=1 -DUSE_RAW_MAPTHING=1 -DUSE_INDEX_LINEBUFFER=1 -DNO_USE_ZLIGHT=1 -DNO_Z_ZONE_ID=1 -DZ_MALOOC_EXTRA_DATA=1
DOOM_DEFS += -DUSE_THINKER_POOL=1 -DNO_INTERCEPTS_OVERRUN=1 -DTEMP_IMMUTABLE_DISABLED=1 -DUSE_CONST_SFX=1 -DUSE_CONST_MUSIC=1 -DNO_DEMO_RECORDING=1
DOOM_DEFS += -DPICO_NO_TIMING_DEMO=1 -DNO_USE_EXIT=1 -DDOOM_TINY=1 -DNO_RDRAW=1 -DUSE_DIRECT_MIDI_LUMP=1 -DNO_USE_NET=1 -DUSE_PICO_NET=1
DOOM_DEFS += -DSAVE_COMPRESSED=1 -DLOAD_COMPRESSED=1 -DNO_USE_ARGS=1 -DNO_USE_SAVE_CONFIG=1 -DNO_USE_FLOAT=1 -DUSE_VANILLA_KEYBOARD_MAPPING_ONLY=1
DOOM_DEFS += -DNO_USE_LOADING_DISK=1 -DUSE_WHD=1 -DNO_Z_MALLOC_USER_PTR=1 -DFIXED_SCREENWIDTH=1 -DFLOOR_CEILING_CLIP_8BIT=1 -DUSE_MUSX=1
DOOM_DEFS += -DMUSX_COMPRESSED=1 -DNO_SCREENSHOT=1 -DNO_USE_BOUND_CONFIG=1 -DUSE_FPS=1 -DUSE_MEMORY_WAD=1 -DNO_IERROR=1
DOOM_DEFS += -DWHD_SUPER_TINY=1 -DDEMO1_ONLY=1 -DNO_USE_FINALE_CAST=1 -DNO_USE_FINALE_BUNNY=1 -DPICODOOM_RENDER_NEWHOPE=1 -DMERGE_DISTSCALE0_INTO_VIEWCOSSINANGLE=1
DOOM_DEFS += -DNO_USE_MOUSE=1

DOOM_FLAGS  = -include port/doomport.h $(DOOM_DEFS)
DOOM_FLAGS += ${INCDIR_PREFIX}port ${INCDIR_PREFIX}port/shim
DOOM_FLAGS += ${INCDIR_PREFIX}$(DOOM_SRC) ${INCDIR_PREFIX}$(DOOM_SRC)/doom ${INCDIR_PREFIX}$(DOOM_SRC)/pico
DOOM_FLAGS += -Wno-unused-function -Wno-unused-variable -Wno-unused-but-set-variable
DOOM_FLAGS += -Wno-format-truncation -Wno-strict-prototypes -Wno-shadow -Wno-undef
DOOM_FLAGS += -Wno-implicit-fallthrough -Wno-sign-compare -fno-strict-aliasing -O2

CFLAGS   += $(DOOM_FLAGS)
CXXFLAGS += $(DOOM_FLAGS) -fno-exceptions -fno-rtti -fno-threadsafe-statics

# Fetch and patch, unless a copy is already here

$(DOOM_DIR)/.patched:
	$(Q) if [ ! -d $(DOOM_DIR) ]; then \
	  echo "Fetching RP2040 Doom $(DOOM_COMMIT)"; \
	  git clone -q $(DOOM_URL) $(DOOM_DIR) && \
	  git -C $(DOOM_DIR) checkout -q $(DOOM_COMMIT); \
	fi
	$(Q) python3 patch_doom.py $(DOOM_DIR)
	$(Q) touch $(DOOM_DIR)/.patched

context:: $(DOOM_DIR)/.patched

distclean::
	$(call DELDIR, $(DOOM_DIR))

include $(APPDIR)/Application.mk
