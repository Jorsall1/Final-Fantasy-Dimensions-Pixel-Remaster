# Final Fantasy Dimensions Pixel Remaster

An unofficial native Windows and Android version of **Final Fantasy Dimensions** (Japanese: **Final Fantasy Legends**, ファイナルファンタジー レジェンズ) with the pixel art of the original Japanese mobile (i-mode) release. You build it on your own PC from your own copy of the Android game (version 1.2.0).

**[Join our Final Fantasy Dimensions Discord](https://discord.gg/6HrKvaS52U)** to talk about this project.

[![Watch the first 30 minutes on YouTube](https://img.youtube.com/vi/FGkd3dp_STo/hqdefault.jpg)](https://www.youtube.com/watch?v=FGkd3dp_STo)

**[Watch the first 30 minutes on YouTube](https://www.youtube.com/watch?v=FGkd3dp_STo)**

| Battle | World map |
|---|---|
| ![A battle against a Red Cap](docs/images/battle.png) | ![Sol on the world map](docs/images/world_map.png) |

## What is i-mode?

i-mode was a mobile internet service for Japanese flip phones, started in 1999, long before smartphones. Final Fantasy Dimensions first came out there in 2010, as *Final Fantasy Legends*, drawn in classic pixel art. The later iPhone and Android version replaced that art. This project brings it back. [More about i-mode](docs/I-MODE.md)

![The eight heroes in their parties' own jobs: Android on the left, i-mode on the right](docs/images/android_vs_imode.png)

*Left: the Android version's sprites. Right: the i-mode sprites this project uses.* [All jobs, and how original the art is](docs/ART.md)

## New in 1.0.3: Spanish, and full-width effects

- **Spanish (Español)** is the seventh language: **Settings > Display > Language**. The Spanish version uses the **fan translation by joseas** ([ferrervicente14-creator](https://github.com/ferrervicente14-creator)).
- **Wide screens (16:9 and most of all 21:9):** flashes, tints, fire, clouds and water fill the whole screen in battles and cutscenes. The ending's credits do too.
- **Battles:** the long beams of some summons, abilities and enemy attacks start at whoever fires them.
- **At the edge of the screen,** characters in tall grass and big objects on the world map no longer disappear.
- **Random Encounters: Half** is a new choice under **Settings > Cheat**.

[All changes in 1.0.3](../../releases/tag/v1.0.3)

**Playing with touch controls?** Set **Settings > Battle > Party Position** to **Original**. Your party then stands clear of the buttons.

## The Android version

Tick **"Also build the Android version (APK)"** in the builder and it makes an APK for your phone or handheld too. The app sits beside the original game, with the same pixel art, languages and settings as on the PC.

- Play with the **touch controls** or a **controller**: a clip-on or Bluetooth one, or a handheld with built-in controls.
- Android 8 or newer, 64-bit.
- Saves are kept in `Documents/FFD Pixel Remaster`, also when the app is deleted, and `save.bin` works on the PC and on Android.
- The builder signs the APK with a key made on your own PC. **Back it up** (there is a button): Android only accepts an update signed with the same key.

It was tested in an emulator and on one phone. Reports from other devices are very welcome.

## Seven languages

English, Japanese, French, Spanish, Simplified Chinese, Traditional Chinese and Korean. Change it in the game under **Settings > Display > Language**, at any time. English is the default.

![The same talk in all seven languages](docs/images/languages.png)

In six of them, story, items and names are the original game's own texts, with their own chapter cards; Japanese also has its own title.

**The Spanish version (only that one)** uses the fan translation by **joseas** ([ferrervicente14-creator](https://github.com/ferrervicente14-creator)), from the language pack of [FFDimensions-Recomp](https://github.com/ogdanimal/FFDimensions-Recomp) by ogdanimal. Six of its texts were shortened a little to fit their windows. Pictures with words in them, such as the chapter cards, stay in English.

The texts this project added (settings, controls, some help lines) were translated by AI and not yet read by native speakers. If something sounds wrong, please [open an issue](../../issues/new/choose).

## Every job for every hero

In the original, the two parties each have five jobs of their own, and nobody can use the other side's:

- **Sol, Aigis, Dusk and Sarah:** Dragoon, Bard, Memorist, Paladin and Seer
- **Nacht, Alba, Diana and Glaive:** Ranger, Dark Knight, Dancer, Ninja and Magus

An option lets everyone use all of them. That makes **40 new combinations**, and i-mode never had sprites for them. We made them from i-mode's own job sprites, recoloured to fit each hero.

![All eight heroes in all their jobs](docs/images/jobs.png)

The new ones are in the last group. They are complete jobs, not just looks: levels, abilities and equipment work, and all 40 were played in battle by the tests.

Turn it on in the game under **Config > Cheat > Characters Can Use All Jobs**. It is off by default, so the game starts as the original does.

## What it does

- Runs natively on Windows and Android, no emulator
- i-mode pixel art for characters, monsters, maps and menus
- Gamepad, keyboard and (on Android) touch controls, high frame rates
- Widescreen and ultrawide, or 16:9 with black bars (**Settings > Display > Screen Shape**)
- Seven languages, changed in the settings
- Battle rules, story and items as in the Android game 1.2.0

## What you need

- Windows 10 (version 1903 or newer) or Windows 11, about 500 MB of free space (750 MB with the Android version)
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

**3. The Android version (only if you want it)**

1. Before you press **Build the game**, tick **Also build the Android version (APK)**. The APK lies beside the game folder when it is done.
2. Copy it to your phone, open it there and allow the installation.
3. Start the game and allow the file access it asks for once: it keeps your saves safe. Play with the buttons on the screen, or connect a controller.

The builder works offline and never changes your files. Windows may warn about an unknown program, because it is not signed.

## Your saves
Updating keeps your saves, but make a copy first, just in case.

- **PC:** close the game and copy the `save` folder from inside your game folder.
- **Android:** close the game and copy `save.bin` from `Documents/FFD Pixel Remaster`.
- **To update on Android, do not delete the app.** Just open the new APK. If Android says "App not installed", it was signed with a different key: copy `save.bin` first, then delete the app and install the new one.
- **Allow the file access** the app asks for at the first start. Without it, your saves are only inside the app and are lost if you delete it.
- **Played without file access?** [How to update and keep your save](docs/ANDROID_SAVES.md)
- **PC and Android use the same `save.bin`**, so you can move your progress between them.
- Saves from the original Android game use the same `save.bin` format, so they can be moved over, but it is not easy: the original app keeps its save in private storage that Android does not normally let you open.

## Good to know

- To update later, choose your existing game folder in a newer builder.
- The story has been played from New Game to the credits by an automatic test player.

## How it was made

The game's logic was decompiled from the Android library into C++17 and checked function by function against the original machine code: **2,276 functions verified, none guessed, none left in scope**. The PC and Android parts (graphics, sound, input, menus) are new.

- [How it was made and the decompilation status](docs/HOW_IT_WAS_MADE.md)
- [The pixel art and how original it is](docs/ART.md)
- [Building from source](docs/BUILDING.md)
- [Map of every function](docs/FUNCTION_MAP.md)

| Folder | What |
|---|---|
| `src/` | the game: decompiled logic and the PC layer |
| `builder/` | the builder for PC and Android |
| `tools/parity/` | the checks against the original code |
| `tools/` | tests, art and build tools |

## Found a problem?

Please [open an issue](../../issues/new/choose). A screenshot and the place in the game help most. For questions and everything else, come to [our Discord](https://discord.gg/6HrKvaS52U).

## Legal

Unofficial fan project, not connected with or endorsed by Square Enix. Final Fantasy Dimensions, its characters, art and music belong to Square Enix. The Android game's data is not included; you need your own copy. The licence in this repository covers only the authors' own code; the Spanish texts are joseas's work. SDL2 is used under the zlib licence.

## Sources and references

**Software**

- [SDL2](https://www.libsdl.org/), [Fusion Pixel Font](https://github.com/TakWolf/fusion-pixel-font) (SIL Open Font License) for Japanese, Chinese and Korean, [stb](https://github.com/nothings/stb) by Sean Barrett, and [Unicorn](https://www.unicorn-engine.org/) and [Capstone](https://www.capstone-engine.org/) for checking against the original code

## Special thanks

- **Spindaboy** (Discord) for the i-mode asset dump
- **stibium** (Discord) for playtesting
- **Luccax** (Discord) for the idea and a first version of the touch controls
- **joseas** ([ferrervicente14-creator](https://github.com/ferrervicente14-creator)) for the Spanish translation
- **ogdanimal** for the reference projects and the Spanish language pack
- **Keitai World** and everyone who saves these games from old phones
