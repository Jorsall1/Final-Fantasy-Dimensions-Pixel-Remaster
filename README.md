# Final Fantasy Dimensions Pixel Remaster

An unofficial native Windows version of **Final Fantasy Dimensions** with the pixel art of the original Japanese mobile (i-mode) release. You build it on your own PC from your own copy of the Android game (version 1.2.0).

[![Watch the first 30 minutes on YouTube](https://img.youtube.com/vi/FGkd3dp_STo/hqdefault.jpg)](https://www.youtube.com/watch?v=FGkd3dp_STo)

**[Watch the first 30 minutes on YouTube](https://www.youtube.com/watch?v=FGkd3dp_STo)**

| Battle | World map |
|---|---|
| ![A battle against a Red Cap](docs/images/battle.png) | ![Sol on the world map](docs/images/world_map.png) |

## What is i-mode?

i-mode was a mobile internet service for Japanese flip phones, started in 1999, long before smartphones. Final Fantasy Dimensions first came out there in 2010, as *Final Fantasy Legends*, drawn in classic pixel art. The later iPhone and Android version replaced that art. This project brings it back. [More about i-mode](docs/I-MODE.md)

![The eight heroes in their parties' own jobs: Android on the left, i-mode on the right](docs/images/android_vs_imode.png)

*Left: the Android version's sprites. Right: the i-mode sprites this project uses.* [All jobs, and how original the art is](docs/ART.md)

## What it does

- Runs natively on Windows, no emulator
- i-mode pixel art for characters, monsters, maps and menus
- Gamepad and keyboard controls, widescreen, high frame rates
- Battle rules, story and items as in the Android game 1.2.0

## What you need

- Windows 10 (version 1903 or newer) or Windows 11, about 500 MB of free space
- Final Fantasy Dimensions **1.2.0** installed on your Android phone or tablet

## How to get it running

**1. Save the game from your phone**

1. Install [Vadhod APK Extractor](https://play.google.com/store/apps/details?id=com.vadhod.apkextractor) from the Google Play Store. It is free and needs no subscription.
2. Find **Final Fantasy Dimensions** in it and choose the **bundle** option (base + splits).
3. You get one file of about **191 MB**. If it is only about 4 MB, you saved the base part alone: do it again with the bundle option.
4. Copy that file to your PC. Do not unzip it.

**2. Build the game**

![The PC builder](builder.png)

1. Download the zip from **Releases** and unzip all of it.
2. Start `FFD-PC-Builder.exe` and drop your file into the window. Two green ticks appear.
3. Choose where the game should go, press **Build the game**, then **Play**.

The builder works offline and never changes your files. Windows may warn about an unknown program, because it is not signed.

## Good to know

- To update later, choose your existing game folder in a newer builder. Your saves are kept.
- Saves on the phone are not moved over.
- The story has been played from New Game to the credits by an automatic test player. Some optional areas and bosses have not been tested yet.

## How it was made

The game's logic was decompiled from the Android library into C++17 and checked function by function against the original machine code: **2,276 functions verified, none guessed, none left in scope**. The PC parts (graphics, sound, input, menus) are new.

- [How it was made and the decompilation status](docs/HOW_IT_WAS_MADE.md)
- [The pixel art and how original it is](docs/ART.md)
- [Building from source](docs/BUILDING.md)
- [Map of every function](docs/FUNCTION_MAP.md)

| Folder | What |
|---|---|
| `src/` | the game: decompiled logic and the PC layer |
| `builder/` | the PC builder |
| `tools/parity/` | the checks against the original code |
| `tools/` | tests, art and build tools |

## Found a problem?

Please [open an issue](../../issues/new/choose). A screenshot and the place in the game help most.

## Legal

Unofficial fan project, not connected with or endorsed by Square Enix. Final Fantasy Dimensions, its characters, art and music belong to Square Enix. The Android game's data is not included; you need your own copy. The release download does contain the i-mode art, which belongs to Square Enix too. The licence in this repository covers only the authors' own code. SDL2 is used under the zlib licence.
