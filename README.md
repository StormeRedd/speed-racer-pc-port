<h1 align="center">🏁 Speed Racer - PC Port</h1>

<p align="center">
  <b>The 2008 PlayStation 2 game, running natively on PC.</b><br>
  Made by <b>StormeRedd</b>, a fan who loves the Speed Racer series.
</p>

<p align="center">
  120 FPS &nbsp;•&nbsp; 4 new tracks in space &nbsp;•&nbsp; Dynamic weather &nbsp;•&nbsp; New menus &nbsp;•&nbsp; 25 V2 cars &nbsp;•&nbsp; Paint your car &nbsp;•&nbsp; Online for 8 players
</p>

<p align="center"><b><a href="https://github.com/StormeRedd/speed-racer-pc-port/releases/latest">⬇️ Download for Windows</a></b> &nbsp;•&nbsp; <a href="README.pt-BR.md">Leia em português</a></p>

<p align="center"><b><a href="https://discord.gg/kWzFeQhVzG">💬 Official Discord: discord.gg/kWzFeQhVzG</a></b></p>

![Racing at full speed](docs/barrier.jpg)

## ❤️ Made by a fan

This port was made by a fan who loves the **Speed Racer** series, just to see the game run on today's PCs and share that with other fans.

- **It is a non-profit project.** It is free, it makes no money and nothing here is sold.
- **It is not official.** It has no connection to Speed Racer Enterprises, Warner Bros. or Sidhe Interactive, the companies behind the series and the game.
- **No game data is included**, neither here nor in the download: no disc image, none of the game's own files. You need your own copy (American version, SLUS-21812).

## ⬇️ Download

**[Download the zip](https://github.com/StormeRedd/speed-racer-pc-port/releases/latest)**, unpack it, open `Speed Racer.exe` and choose the image of your own disc. There is no emulator to install.

The program is the game's own code converted for PC; everything else comes from your disc. Because the public download carries none of the game's files, it is smaller than what the trailer and the pictures below show:

| In the download | Not in the download yet |
|---|---|
| The six tracks of your disc | The four Grand Prix Space tracks |
| 60 or 120 FPS, high resolution, ultrawide, low-end PC mode | New menus (it uses the original ones) |
| Rain, snow, night and fog | Online play |
| Improved handling and new sounds | V2 cars and car painting |
| Single player and split screen | HD textures |

## ✨ Features

### 🪐 Grand Prix Space
- **Four new tracks in space**, each on a world of its own, and each can be raced in reverse too: **Asteroid Belt** (short), **Ice Planet** (medium), **Temple of the Sun** (long) and **Black Hole** (the longest)
- **Each planet has its own storm**: sand, ice, fire and stretched light; it can be turned off when creating a room
- Jumps from one piece of road to another, where you **control the car in the air**
- **New in 3.3:** Black Hole and Temple of the Sun are brighter, so the road in the shade is easier to see
- They work alone, on split screen and online

![Grand Prix Space](docs/space-tracks.jpg)

### 🔥 Picture
- Up to **120 FPS** (60 or 120), ultrawide included
- High internal resolution, drawn by the graphics card (Vulkan 1.3)
- Support for **HD texture packs**, on or off at any time
- **New in 3.3:** a **low-end PC mode**, in the launcher and in F1, with 60 or 30 FPS, a lighter picture and smaller textures; the race runs at the same speed
- With automatic quality, the game adapts to each graphics card and processor
- New boost flames, speed barrier effects, reflections and lights
- Full screen, borderless window or window

| HD textures | Combat |
|---|---|
| ![HD textures](docs/hd-textures.jpg) | ![Combat](docs/car-fu.jpg) |

### 🌧️ Weather
- **Rain, thunderstorms, snow, fog, night, clouds and sun**, chosen by you or drawn for each race
- Wet tracks, spray, and drops or flakes on the camera
- Clouds with volume and distant rain, fog in banks, and drops that gather on a parked car and leave with the wind, at the same speed as before
- Realistic snow, and no rain or snow in closed places
- It can change in the middle of a race

### 💥 Race
- Optional **improved handling**: stronger brakes, less grip on a wet track, collisions with more weight
- The original handling is still there, untouched
- A real **handbrake** that makes the car slide, and hits and attacks with more physics
- **New in 3.3:** look behind is back on Triangle (Y on Xbox), as on the PS2; the handbrake is now pressing the left stick in
- New crash and rain sounds, with a volume bar for each kind of sound

### 🎮 Menus
- **All menus and the race display redesigned**, with the original look one option away
- **7 languages**: English, Portuguese, French, Dutch, German, Italian and Spanish
- Xbox and PlayStation controllers and keyboard, recognized at once, with the right button pictures
- Settings during the game (F1)
- A launcher that measures your PC and picks the settings for it, and **(new in 3.3)** tells you when the graphics card cannot run the game

| Rain | Menus |
|---|---|
| ![Rain](docs/rain.jpg) | ![Menus](docs/menus.jpg) |

### 🏎️ V2 cars
- A futuristic **V2 of each of the 25 cars**, chosen beside the original; the original is still there
- LEDs, lit wheels, light under the car, turbo flames, and light trails when braking and boosting
- Each V2 has its own driver, steering wheel and sounds
- Works alone, on split screen and online, where everybody sees it

![V2 cars](docs/v2-cars.jpg)

### 🎨 Your car
- Paint **any of the 25 cars**: body, stripes, finish, number and drawings, on both sides
- Save three favourites and use them online or alone

### 🌍 Online
- **Up to 8 players**, each at their own PC; bots fill the empty places
- **Quick race, Survival** (the last car standing wins) and **Championship** (four races, the points add up)
- Room list, private rooms, friends, invites, messages and a world ranking
- Text and **voice chat**, with mute; the owner of the room can remove a player
- Everybody sees the same weather and each other's paint
- **New in 3.3:** the places are now the same on every screen, also after a car is destroyed; if a connection drops for a moment, they are right again as soon as it is back
- Cars do not drive into each other, five songs to choose from in the room, and titles for your name

| Customize your car | Online |
|---|---|
| ![Customize](docs/customize.jpg) | ![Online menu](docs/online.jpg) |

![Online race](docs/online-race.jpg)

*Names, points and player numbers in the pictures are examples.*

## Status

- Tested on Windows 11 with an RTX 5070. Other cards are little tested, and one AMD card (RX 6600) had a crash at start that is still being looked into.
- This is a hobby project: expect bugs.

## What is in here

| Folder | What it is |
|---|---|
| `game/` | The port's own code: online, weather, physics, menus, space tracks, V2 cars, paint, sound, input, settings |
| `launcher/` | The launcher (C#, WPF) |
| `gpu/` | The bridge to paraLLEl-GS, HD textures, reflections, car paint and the weather shaders |
| `patches/` | The changes made to PS2Recomp and paraLLEl-GS |
| `config/` | The recompiler's configuration for SLUS-21812 |
| `tools/` | Scripts that translate the vector unit programs from your own disc |

Left out on purpose: everything made from the game itself (the translated game code, HD textures, menu pictures, car models and paint, voices and music), the files of the space tracks and the online server.

## Building

There is no one-click build, and what is left out above has to be made from your own disc. In short, for people used to C++:

1. Get [PS2Recomp](https://github.com/ran-j/PS2Recomp) at commit `d21b8ac6cdb50e76e9f5417619cc07d5b4b4dac9`, apply `patches/ps2recomp.patch` and copy `game/` over it.
2. Get [paraLLEl-GS](https://github.com/Arntzen-Software/parallel-gs) at commit `e687f142dfdbe5ce43539528a45496023f74fa2d`, apply `patches/parallel-gs.patch`, copy `gpu/parallel-gs/` over it, and put the rest of `gpu/` beside it as `srgpu/`.
3. Take the program out of your disc, run the recompiler with `config/speed-racer.toml` and the scripts in `tools/`.
4. Build with Visual Studio 2022 (C++), CMake and Ninja. The launcher builds with `launcher/compilar.ps1` and needs a picture of yours at `launcher/imagens/logo.png`.

## Credits

Created by **KAIMODS**, built on the work of others:

- [PS2Recomp](https://github.com/ran-j/PS2Recomp) (GPL v3)
- [paraLLEl-GS](https://github.com/Arntzen-Software/parallel-gs) (LGPL v3) and Granite (MIT)
- raylib, GLFW and SDL (zlib), FFmpeg (LGPL), stb_image (public domain / MIT)
- AMD FidelityFX FSR 1 (MIT), FXAA by Timothy Lottes (NVIDIA)

Speed Racer is a trademark of Speed Racer Enterprises. The game was made by Sidhe Interactive and published by Warner Bros. in 2008. The pictures above are only there to show the project.

## License

The code is under the [GPL v3](LICENSE). The files in `gpu/` and `patches/parallel-gs.patch` follow the LGPL v3 of paraLLEl-GS.
