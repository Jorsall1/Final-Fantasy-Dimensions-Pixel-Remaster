# How it was made

## In short

The Android version of Final Fantasy Dimensions (1.2.0) runs on a native C++ library, `libjniproxy.so`. Its ARM64 machine code was read function by function and
written again as portable C++17. Each ported game function was then compared with the original by running the original machine code in an emulator on the same inputs.
On top of that verified game logic sits a new PC layer: window, graphics, sound, gamepad, keyboard and menus.

The work was done with [Claude Code](https://claude.com/claude-code), Anthropic's coding agent, directed and playtested by the project's owner.

## Decompilation status

| | |
|---|---|
| Functions in the original library | 3,401 |
| Ported functions checked against the original | **2,276** (about 34,600 lines) |
| Ported but unchecked | 0 |
| Guessed game logic | 0 |

Part of the original by class, counted in machine instructions:

| Class | Verified | Left to do | Left out on purpose |
|---|---:|---:|---:|
| Battle | 39,675 | 0 | 2,850 |
| Field and events | 38,266 | 0 | 2,401 |
| Menus | 24,060 | 0 | 3,486 |
| Game core | 23,503 | 0 | 5,989 |
| Other | 11,590 | 0 | 57,849 |

**Left out on purpose:** the Android shell, in-app purchases, downloads, the touch-screen layout, Android's own menu drawing, and third-party libraries. The PC version
has its own code for what it needs of these. So this is a complete port of the game's logic, not a byte-matching decompilation of the whole library.

The list of every function, with its address and state, is in [FUNCTION_MAP.md](FUNCTION_MAP.md) (a long working document).

## How it was checked

- **Against the original code.** `tools/parity/` runs the original ARM64 functions in the Unicorn emulator and compares results and memory with the C++ port: damage,
  turn order, enemy scripts, events, menus, saves and drawing decisions.
- **Deliberately broken versions.** Most checks also run with a fault put in on purpose. If the check does not notice, the check itself fails.
- **Replays.** Scripted button presses play scenes and battles, and the state is compared with the original tick by tick.
- **A verified lock.** A hash of every verified function is stored, so none can change without being checked again.
- **An automatic player.** It played the story from New Game to the credits with gamepad input only. It had level 99 characters and strong equipment, so this shows
  that the story can be finished, not that the balance is right.

## What was added for PC

Native Windows program, widescreen, frame rates above the original's 30 logic steps per second (drawing is interpolated, the logic stays at 30), gamepad and keyboard
control, new menus in the i-mode style, saving anywhere, a dash button and other options, and fixes for some bugs of the original.

## The pixel art

The characters, monsters, map tiles, effects and menu parts come from the original Japanese i-mode version (*Final Fantasy Legends*, 2010). Where i-mode had no picture,
a recoloured or newly drawn one in the same style is used and labelled as such. **The art is not in this source code, but it is included in the release download.**

## Known gaps

- 178 optional places have not been visited by a test. Eight optional bosses have not been beaten in one: Talos, Bahamut, Soul Eater, Diabolos, Eligor, Adamantoise,
  Gigantuar and Omega Weapon.
- The largest comparison of all battles and events with the original last ran in full early in the project (milestone 119 of 220). Smaller versions ran after that.
- The story was not finished in one single unbroken automatic run.
