# Rovari NX

![Rovari NX running Doom on a Dabao](docs/bench.jpg)

Demo video:

[Rovari NX: Dabao UNIX Like Computer | Dabao Open Hardware Hackathon Entry](https://www.youtube.com/watch?v=y2-sEDl0w3k)



Plug a VGA monitor, keyboard, mouse and a USB flash drive into a Dabao and it boots a Unix like desktop OS complete with shell and applications, and oh yeah it plays Doom on a full size monitor!

A fully open computer that you can verify from silicon come up! It's all open based on Dabao! 

The Baochip-1x doesn't have a display controller or a USB host controller. Rovari NX takes advantage of the BIO and large memory of the Baochip and makes both out of the BIO. It then puts NuttX, a POSIX shell, a desktop, Lua apps, display driver and Doom on top. A single Dabao becomes a small computer you can sit in front of and use. We also have IO, memory and compute to spare for control, industrial or other applications!

## Why the BIO

- Three BIO cores scan out 640 by 480 VGA at 60 Hz from a frame in SRAM. The CPU only writes bytes into memory.
- One hand written program on the fourth core is a USB host for three sockets at once, low and full speed mixed, with keep alive and bus reset done on the core.
- NuttX sees each socket as a root hub port, so its own keyboard, mouse and mass storage drivers run unchanged and the devices show up as /dev/kbda, /dev/mouse0 and /dev/sda.
- The BIO DMA is fenced to the frame buffer alone through its address windows.

## What you get

- A boot animation, launcher driven by mouse or keyboard, the NuttX shell in a window, a Lua prompt, a file browser and an About window.
- Apps written in Lua with a screen module. Write one on a PC, put it on the flash drive, and right click it in Files to copy it onto the board, where it stays across power cycles.
- Doom, ported from RP2040 Doom, reading its compressed data in place from RRAM. The desktop installs that data from the flash drive once.

![The Rovari NX launcher](docs/desktop.png)

## Hardware

A Dabao board, three USB type A sockets with 10 k pull downs on each data line, and a VGA connector with a resistor ladder, all built from jellybean parts on a breadboard. The schematic and the full write up are in the docs folder.

## Getting started

Flash nuttx_desktop_doom.uf2 from the firmware folder, plug in the monitor, keyboard and mouse, and power the board. For Doom, put doom1.whx from the RP2040 Doom repository on a FAT32 flash drive, open Doom on the desktop and press Enter to copy it into RRAM. For hardware, make sure you connect your USB sockets, VGA connector and Dabao as shown here: 



![Rovari NX schematic](docs/schematic.png)


## Building

```
python3 install.py /path/to/nuttx
cd /path/to/nuttx
./tools/configure.sh -l dabao:doom
make
```

Use dabao:desktop for the image without Doom. The complete tree with the port already installed is in nuttx-full.

## What's next

- A NuttX kernel build with the MMU, so each app runs in its own address space.
- Sound from the BIO over I2S.
- Maybe signing of apps 

## Limits

- No sound or USB hubs yet.
- Doom runs once per boot.
- Sockets needs its pull downs fitted before it is turned on.

## Credits

- Baochip and the Dabao board.
- [NuttX](https://nuttx.apache.org), Apache 2.0.
- [Lua](https://www.lua.org), MIT.
- [RP2040 Doom](https://github.com/kilograham/rp2040-doom) by Graham Sanderson, GPL 2.0. The shareware Doom data is id Software's.

Rovari NX is powered by the Baochip and is not a Baochip product. The code is Apache 2.0, except the Doom port, which is GPL 2.0.
