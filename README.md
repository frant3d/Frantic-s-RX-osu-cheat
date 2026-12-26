# rx-cheat

A small C program for Linux that taps **D** and **F** for you in osu!lazer. It reads a beatmap from your local lazer library, waits for you to hit the first note, then presses the rest on the map's timing. Aiming is still up to you.

> [!WARNING]
> This is a cheat. Using automation to set scores breaks the osu! rules and can get your account restricted. Treat it as a project for learning about Linux input and timing, and don't use it for submitted scores or multiplayer.

## Features

- Searches your osu!lazer library by artist, title or difficulty name
- Parses timing points, slider velocity, sliders, spinners and hold notes
- Alternates between D and F, holding for sliders, spinners and holds
- Adjusts timing offset live, in 5 ms steps
- Pause, resume and restart from the keyboard

## Requirements

- Linux with `uinput` and `evdev`
- GCC and Make
- Root access, to read `/dev/input/*` and write to `/dev/uinput`
- osu!lazer with D and F bound as the tap keys

## Build

The Makefile expects this layout:

```
.
├── Makefile
└── src/
    ├── main.c
    ├── input/       input.c, input.h         virtual keyboard (uinput)
    ├── offset/      offset.c, offset.h       live controls
    ├── parser/      parser.c, parser.h       .osu parsing
    ├── scheduler/   scheduler.c, scheduler.h event timing
    └── trigger/     trigger.c, trigger.h     first-tap detection
```

```sh
make          # builds ./rx-cheat
make clean    # removes the binary and object files
```

## Usage

```sh
sudo ./rx-cheat [search] [offset_ms]
```

| Argument    | Default | Meaning |
|-------------|---------|---------|
| `search`    | `""`    | Case-insensitive match against `Artist - Title [Difficulty]` |
| `offset_ms` | `-40`   | Starting offset. Negative is earlier, positive is later |

To set an offset without filtering, pass an empty search:

```sh
sudo ./rx-cheat "" -25
```

1. Pick a beatmap by its number.
2. Switch to osu!lazer and start the same map.
3. Tap **D** or **F** on the first note. The program takes over from the second note, starting with the other key.

If `/dev/uinput` is missing, load the module with `sudo modprobe uinput`.

## Controls

These are read from your physical keyboard while a map is running, even when another window has focus.

| Key               | Action |
|-------------------|--------|
| `Left` / `Right`  | Shift timing 5 ms earlier / later |
| `Esc`             | Pause |
| `D` / `F`         | Resume when paused |
| `R`               | Restart and wait for the first note again |
| `Q`               | Quit |
| `Ctrl+C`          | Quit from the terminal, including while waiting for the first tap |

## Beatmap location

By default the program scans `~/.local/share/osu/files`, using the home of the user who ran `sudo`. To use another directory:

```sh
sudo OSU_FILES_DIR=/path/to/osu/files ./rx-cheat "song name"
```

## Limitations

- Rate-changing mods such as Double Time and Half Time are not accounted for.
- The game mode is not checked. Only two keys are used, so it isn't suited to mania, taiko or catch.
- The search lists at most 8192 beatmaps.
- Events more than 40 ms late are skipped, including key releases, so a key can stay held until a later release or the end of the run.
