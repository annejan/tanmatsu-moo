# Master of Orion for Tanmatsu

Master of Orion (Simtex, 1993) on the [Tanmatsu](https://tanmatsu.cloud)
badge, with [1oom](https://github.com/1oom-fork/1oom), an open source
reimplementation of the game's engine. 1oom is a git submodule and is not
changed: the port is a hardware layer next to it.

In the Tanmatsu app repository as `com.annejan.moo`
([pull request 344](https://github.com/Nicolai-Electronics/app-repository/pull/344)).

Bring your own copy of the game. This repository and the app have no game
data.

Version 0.1.0. Tested on a Tanmatsu: the whole game plays, with sound
effects and music, saved games, the badge's keyboard and a USB mouse.

## Game data

You need the LBX files of Master of Orion version 1.3, for example from the
GOG or Steam release.

1. Make the folder `/moo` on the SD card.
2. Copy every file that ends in `.LBX` into it.
3. Copy `FAT.OPL` into it too, for the music. Without it the game plays
   without music.

From the GOG installer for Linux (`gog_master_of_orion_*.sh`):

```
unzip gog_master_of_orion_2.0.0.2.sh 'data/noarch/data/*.LBX' data/noarch/data/FAT.OPL
```

1oom writes its configuration and the saved games to `/1oom` on the card.
The debug build writes `log.txt` there too.

## Controls

Master of Orion is played with a mouse. A USB mouse on the USB-A port works.
Without one:

| Key | What it does |
|---|---|
| Arrow keys | The pointer jumps to the next button or star in that direction |
| Fn + arrow keys | Move the pointer freely |
| Left space bar | Left mouse button |
| Right space bar | Right mouse button |
| Middle space bar | Space |
| Letters, digits, F1 to F6, Esc, Enter | The game's own keys |
| Fn + F1 to F6 | F7 to F12 |
| Fn + Backspace | Delete |
| Fn + W | The picture wide (the panel's width) or 4:3, as on a monitor of 1993 |
| Volume keys | Speaker volume |
| Power button | Leave the game. Press again to leave at once |

## Build

You need ESP-IDF v6.0.2. Put its path in the file `.IDF_PATH`.

```
git submodule update --init --recursive
make build                 # debug: log on the SD card
make build RELEASE=1       # release
make install               # to the badge, over badgelink
make run
```

The app goes on the badge over badgelink only. Do not flash a Tanmatsu over
its serial port.

## How it works

- `components/oom/1oom`: the engine, unchanged.
- `components/oom/port`: 1oom's hardware layer (`src/hw.h`) and OS layer
  (`src/os.h`) for the badge: video, audio, input, paths, and the game task.
- `port-kit`: [tanmatsu-port-kit](https://github.com/annejan/tanmatsu-port-kit),
  for the display, the audio task, USB input, the SD log and the crash
  record.
- `components/dbopl`: the DOSBox OPL3 emulator. `port/moo_music.c` plays the
  game's XMIDI tunes on it with the timbres of `FAT.OPL`, as the game does on
  an AdLib card. `tools/host/build.sh` builds a PC test that renders a tune
  to a WAV file.
- The game draws 8-bit pictures of 320x200. The port converts them to RGB565
  through the palette, and the PPA scales them to the panel.

## Licence

GPL-2.0-only, as 1oom. See `LICENSE` for the parts.
