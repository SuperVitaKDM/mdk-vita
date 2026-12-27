# MDK Vita (unofficial)

A free fan port of the 1997 PC game MDK to the PlayStation Vita. It's built on
[mdk-sdl](https://github.com/nautilusbits/mdk-sdl) by Marek Draškaba, with the graphics, sound,
buttons and file handling redone for the Vita.

> **You need your own legal copy of MDK, from Steam or GOG.**
> This port contains nothing from the original game: no levels, art, sounds, music or movies. It
> doesn't start without the files from your own copy.
> Please don't ask for game files here, and don't post them.

- Made to play like the original: the same levels, enemies, weapons, skydives and movies
- Up to 60 fps, on the whole Vita screen
- Save anywhere in a level, with as many saves as you like
- No overclocking plugin needed. The game sets the Vita to its built-in top speed (444 MHz) by itself

## What you need

- A PS Vita that can run homebrew, with VitaShell
- **Enable Unsafe Homebrew** turned on in HENkaku Settings, for the setup step. The game uses it only to
  change its own bubble and start page
- MDK for PC, from Steam or GOG
- `libshacccg.suprx` in `ur0:data`. Many Vita homebrew games use it, so you may already have it. It
  isn't included here.
  [How to install it](https://consolemods.org/wiki/Vita:Installing_Libshacccg.suprx)

## Install

1. Download `MDK_Vita.vpk` from **Releases**, copy it to your Vita and install it with VitaShell.
2. On your computer, open your MDK folder. In Steam, right-click MDK, then **Manage** >
   **Browse local files**.
3. Copy these four folders, with everything in them, to `ux0:data/MDK` on your Vita:

   ```
   ux0:data/MDK/FALL3D
   ux0:data/MDK/MISC
   ux0:data/MDK/STREAM
   ux0:data/MDK/TRAVERSE
   ```

4. Start MDK Vita and press Cross on **Press X to finish setup**. It makes the bubble and start page
   from your own files, then restarts your Vita once. After that, just play.

   You can also press Circle to skip this and play with the plain bubble.

You don't need anything else from your MDK folder. Keep the folder names as they are.

If something is missing, the game shows a list of what it found and what it still needs.

**Updating:** install the new version over the old one. Your saves and settings stay.

The plain bubble comes back at first. If you did the setup before, open the game once: it says **Files
verified**, puts your bubble and start page back, and restarts the Vita by itself. This happens once per
update. If you skipped the setup, the plain bubble stays and the Vita doesn't restart.

**If your Vita loses its hack when it restarts,** turn the hack back on before you open the game again.

## Controls

| Button | In the game |
|---|---|
| Left stick | Move |
| Right stick | Look |
| R | Shoot |
| Triangle | Sniper mode on and off |
| D-pad up / down | Zoom in and out in sniper mode |
| Cross | Jump. Hold it in the air to open the parachute |
| Circle | Turbo |
| L | Always run, on and off |
| Square | Use the selected item |
| D-pad left / right, Select | Choose an item |
| Start | Pause menu |

In menus, Cross accepts and Circle goes back.

## Saves

- **Between levels**, the game asks if you want to save.
- **During a level**, press Start and choose **Quick save**.

Pick **New save** or one of your saves from the list. For a new one, press Cross to keep the name it
suggests. Picking an old one asks before it's overwritten.

To change the name of a new save, use the D-pad: up and down change the letter or number, left and right
move. A name can have 8 characters.

To load one, choose **Saved Game** in the main menu. To delete one, highlight it there, press Triangle
and choose **Yes**.

Saves and settings are in `ux0:data/MDK/real`.

## What's different from the PC game

The aim is to play like the original. These things were changed on purpose:

- The sniper scope's frame reaches the edges of the Vita's wide screen. To turn that off, go to
  **Options** > **Display** > **Wide scope**.
- Start doesn't skip the tunnel slides or the ending movies.
- Kurt can walk onto the platforms that carry him, like the flying gun in the second level, and he
  can't jump while they fly.
- Saves are named with the D-pad, as there's no keyboard.
- Triangle deletes a save in the main menu's list.
- Saving shows a list of your saves with their dates, and a progress bar.

## If something goes wrong

- **The game shows a list instead of starting.** Copy whatever has a red circle, then open the game
  again.
- **It closes right away.** Check that `libshacccg.suprx` is in `ur0:data`.
- **It doesn't offer the setup.** Turn on **Enable Unsafe Homebrew** in HENkaku Settings. The game plays
  the same without it.
- **You pressed circle to skip the setup and the red logo is missing.** Delete `ux0:data/MDK/real/bubble.txt` and open the
  game again and press x to finish setup
- **The bubble or start page shows an old picture after an update.** Restart the Vita once.

**Known issue:** in sniper mode, the background may look wrong on mirror-like surfaces.

Found something else? Please open an issue. Say which level you were in and what happened, and attach
`ux0:data/MDK/real/start.txt`. If the game crashed and you've opened it again since, attach
`last_start.txt` instead. Please don't attach any of the game's own files.

## Building it yourself

You need [VitaSDK](https://vitasdk.org) with vitaGL and vitaShaRK.

```
mkdir build && cd build
cmake ../vita
make
```

This makes `MDK_Vita.vpk`. The Vita's own code is in `vita/`, `src/vita/` and
`src/engine/render/RendererGl.cpp`.

## Credits

- **Shiny Entertainment**, who made MDK
- **Marek Draškaba** (nautilusbits), for mdk-sdl and the work on the original game's files that this
  port depends on
- **Rinnegatamante**, for vitaGL and vitaShaRK
- **The VitaSDK team**, for the tools

The Vita version was made with the help of AI (Claude, by Anthropic) and tested by hand on a real
Vita.

## Use at your own risk

This is free fan-made software, provided as is, with no warranty of any kind. As far as the law allows,
the people who made it aren't responsible for any damage, data loss or other problems that come from
installing or using it. Back up anything important on your Vita first. The setup step changes the
game's own bubble pictures in `ur0:appmeta` and restarts the Vita. You can skip it with Circle.

## Licence and legal

The code is under the MIT licence, the same as mdk-sdl. See [LICENSE](LICENSE).

It uses [vitaGL](https://github.com/Rinnegatamante/vitaGL) and
[vitaShaRK](https://github.com/Rinnegatamante/vitaShaRK), both under the GNU LGPL version 3, and
[miniz](https://github.com/richgel999/miniz) and
[JSON for Modern C++](https://github.com/nlohmann/json), both under the MIT licence.
The full licence texts are in [licenses](licenses).

This is a non-commercial fan project. It isn't connected to, or approved by, the owners of MDK or
Sony. MDK and its characters, art and names belong to their owners. If you hold rights to MDK and have
a concern, please open an issue and it will be dealt with quickly.
