# Dragon Ball: Raging Blast 2 - PC Port (open source)

Dragon Ball: Raging Blast 2 as a native Linux program, built from your own Xbox 360 disc. No emulator, no Wine.
With the source code of the PC port's launcher, mod manager and other parts, recovered from its programs.

> **[Download the preview](https://github.com/mitch030504/rb2-pc-port-fixed/releases/latest)** for Linux or Windows. It is a preview because
> it was tried on few computers, and not on Windows itself yet. You can also [build it yourself](#build).

## Install

1. Unpack it into a folder where you may write, such as `Games` in your own folder.
2. Start `Raging Blast 2 Launcher`, press **Select ISO** and choose your disc image.
3. The launcher makes the game's program from your disc. It does this once, and again after an update. It takes a few minutes and about 250 MB of memory for each processor thread it uses.
   The game's logo and artwork in the launcher come from your disc too, so they appear after this step.
4. Press **PLAY**.

To update, unpack the new version over the old folder. Your saves, settings and mods stay.
On Windows you need Microsoft's [Visual C++ runtime](https://aka.ms/vs/17/release/vc_redist.x64.exe), which most PCs with games already have.

## What works

| Part | State |
|---|---|
| Game (`Game`) | Runs natively on Linux and Windows: videos, menus, saves, sound, and all modes for one player: Galaxy Mode, Battle Zone, Tutorial, Training, the Battle modes, World Tournament with its prizes, and the Museum with replays. Two players on one screen was only tried with a simulated second controller |
| Online play | The game's own online modes between two PCs, without Xbox LIVE: see [Playing online](#playing-online). New, and so far only tried with two and three copies of the game on one PC |
| Mods that replace game files | Work: Xbox 360 files (`.zpak` or `.pak`) and characters, movesets, attacks and stages from the PS3 game, which are converted by themselves |
| Mods that add characters | Work in fights against the computer. On the select screen LB and RB turn to the pages with added characters. They are also among the forms of the character that the mod is based on. |
| Mods that change a character of the game | Work: files, parameters (`.bin` or `.json`), attacks on the buttons, Power Battle costs and transformations. Forms that such a mod adds are chosen like added characters |
| Small files of a mod | Pictures for the menus and the health bar, names of attacks, sounds and lines, cancels and more: see [Files a mod can have](docs/MODS.md) |
| Mods with models and effects from Xenoverse 2, Sparking! ZERO and Raging Blast 1 | Their models, faces, animations, fur, swinging parts and effects are shown with the game's own drawing, so they look close to the original port, not the same. Most were only tried with files made for the test. See [Models from other games](docs/MODS.md) |
| Mods that only add a transformation or costume to another character | Skipped, as in the original port. Transformations between the forms of an added character do work |
| Languages | English, French, Spanish, German, Italian and Japanese menus, texts and subtitles: choose on the launcher's EXTRAS page. All six are on the disc, but the American edition only let you have the first three, by the language of the console. The added settings and the launcher stay English |
| PC Settings menu | Press F1, or Back and Start on a controller, at any moment: texture filtering, internal resolution (540p for weak graphics cards, up to 2880p), sharp enlarging to the window with AMD FSR 1 (on by default), VSync without tearing, the buttons of Budokai Tenkaichi 3 in fights, instant triggers, Super Rise by pressing Ascend and Descend together, a sharper picture without the outline around fighters, softer bloom, and PlayStation button pictures (after a restart). |
| Character select | PC Settings has two looks: the game's own grid, and one like Sparking! ZERO, with a list at the side and the fighters in 3D on a stage of your disc. Y (or Triangle) changes the stage and how they stand. The menu of costumes starts with the one that a character wore last. Online keeps the game's own. What moves on the stages stands still there or is missing |
| Auras from mods | Files of the original's aura editor work: see [Auras](docs/MODS.md#auras). They are drawn in this port's own way, so they look similar, not the same |
| Song list | On Map Select, Y (or Triangle) opens a list of all unlocked songs. Stay on one to hear it. Your own `.adx` files in `Modloader/Music` are at its end. |
| Stages from mods | On Map Select, X (or Square) opens a list of them. See [New stages](docs/MODS.md#new-stages) for making one and for how large it can be. Training has Map Select too, as in the original port |
| Rising Rocks and Raging Rain | Off until you switch them on in PC Settings or on the launcher's EXTRAS page. Stones and dust rise round a fighter who charges ki, and it rains during Raging Soul. The rain has a sound only with [a file for it](docs/MODS.md#rain-and-planet). |
| Planet Destruction | Off until you switch it on in the same places. An ultimate attack on an opponent with less than 45% health is seen from space for five seconds. It uses the planet and the stars that your disc has for the screen before a fight, or the original port's own scene if you have [its folder](docs/MODS.md#rain-and-planet). The damage stays the same. The beam has the colour, the course and the sound of the attack. Off online. |
| Tag Team | The mode that the original port hides. Off until you choose 2 against 2, 3 against 3 or Battle Royale (50 against 50) in PC Settings or on the launcher's EXTRAS page; then all members of a team fight at once in Team Battle and Power Battle, led by the computer. The teams can have different sizes, such as you alone against three. Left and right on the D-pad choose your opponent, and when you fall, a partner takes over. A saved replay has the partners too: they are in `Modloader/UltimateCustomize/replays`, and it needs Tag Team switched on. Fusing works as in an ordinary team fight: the partner you fuse with leaves the field, and is back when you fight again. Partners do not fuse with each other, and nobody does in Battle Royale. Battle Royale needs a strong processor: only the nearest fighters move at full speed, the crowd has an eighth of the health, and nobody transforms. With large characters or large stages there are fewer than 50. Off online |
| 120 pictures a second | Off until you choose it as the frame rate in PC Settings or on the launcher's EXTRAS page. Between two pictures of the game it shows one more with the camera, the fighters, the objects and energy balls half way; the game itself keeps its speed. Health bars and text stay at 60, as in the original port, and so do sparks, trails and auras. It needs a screen with 120 Hz and a graphics card that can draw the game twice as often: when it cannot, the extra picture is left out for a while. |
| Photo Mode | In Training, press Back (Select, or Backspace) to stop the fight and move the camera freely or around the head, chest or waist of a fighter. You can zoom, roll, go on by a single frame, hide effects, blur what is out of focus, and change the light (the sun angle only turns the light on the stage), and choose the expression, eyes, mouth and pupils of both fighters. B leaves it. In other fights Back hides and shows the health bars. |
| Everything unlocked | The launcher asks before the first start, and has the button Unlock All. It adds all characters, attacks, stages and extras to your own save and keeps a copy of the old one. Galaxy Mode stays yours to play. |
| Launcher | Builds the game from your disc, starts it, sets the picture and keys, and says when there is a new version. To give a controller's buttons other tasks, use Options, Controller in the game's main menu |
| Mod manager | Runs natively on Linux and Windows |
| Weak graphics cards | Pictures are left out so that the game keeps its speed, as long as the card manages about 30 a second. `frame_skip = false` below `[rb2]` in `rb2.toml` turns that off |

The Windows version was tried in GE-Proton only, not on Windows itself.

## Playing online

The original port has no online play. Here the menu Xbox LIVE works again, for two or more PCs: Standard and Freestyle, as Ranked or Player Match, and World Tournament. Between a Windows and a Linux PC too.

1. Both switch on **Online play** on the launcher's EXTRAS page, choose a name there and start the game.
2. In the same network nothing else is needed. Over the internet, whoever creates the match opens **UDP port 3074** in their router for their PC and tells the others their public address. The others write it into **Friend's address** on the EXTRAS page.
3. One chooses Create Match, the others Quick Match or Custom Match, in the same mode.

- Both need the same version of the port and the same mods. The game says so if the mods differ. Resolution, frame rate, effects and buttons can differ.
- Added characters are not in the online character select. Tag Team, Planet Destruction and Super Rise Assist are off online.
- There is no server: no list of all matches, no leaderboards beyond your own row, no voice, invitations or Xbox LIVE Party.
- What the PCs send each other is not encrypted, and the game was not made for strangers without Xbox LIVE in between. Play with people you know, and close the port again afterwards.
- Another port: `online_port = NUMBER` below `[rb2]` in `rb2.toml`, and `address:NUMBER` as the friend's address.

## Better than the original port

- The game, launcher and mod manager are native Linux programs and use Wayland directly, or X11 where there is no Wayland. The launcher's menus work with a controller.
- The game reads your disc image directly. Nothing is unpacked, which saves about 5.5 GB.
- It works with the first release of the disc. The original port needs Rev 1.
- Four attacks of the PS3 game that the original refuses are converted.
- The game's online modes work between PCs.
- Mods cannot point to files outside their own folder.
- `scan_mods GAME_FOLDER` says which mods are fine and what is wrong with the others.

## Your own copy of the game

No game files are included. You need your own copy of **Dragon Ball: Raging Blast 2 (USA)** for Xbox 360, as a disc image (`.iso`)
or a folder with `default.xex` in it. It must be the first release (media ID 04AE7616). Other versions, such as Rev 1, are not supported.

## Build

On Linux with Podman or Docker. It takes a few minutes and about 2 GB of space:

    Game/build.sh YOUR_GAME.iso
    Game/out/rb2

That is the whole game. For the launcher and mod manager you also need the [.NET 9 SDK](https://dotnet.microsoft.com/download/dotnet/9.0):

    dotnet publish Launcher -c Release -r linux-x64 --self-contained -o Game/out
    dotnet publish ModManager -c Release -r linux-x64 --self-contained -o Game/out
    "Game/out/Raging Blast 2 Launcher"

`Game/out` can be moved or renamed. The disc image must stay where it is, or be chosen again in the launcher.
The build makes C++ code out of your `default.xex` and puts it in `librb2_game.so` (`rb2_game.dll` on Windows). That is the game itself, so do not share it.
The other files have nothing of the game in them.

For Windows, the other parts and the tests, see [docs/SOURCE.md](docs/SOURCE.md).

## Mods

Install `.rb2mod` files with the mod manager, or put them in `Modloader/Mods` yourself. Protected ones, which their author locked, work too, and what the game unpacks from them stays locked.

Any other mod goes in a folder of its own in `Modloader/Characters`, next to the game program. The log in `logs` says what was used.

If a mod's file is for a game file whose name occurs more than once, put its number in front to choose one: `000005__aura_3_m.zpak`.
The numbers are the line numbers in `Game/names`, counted from 0.

## Launchers

`recomplauncher.json` describes the game for [RecompLauncher](https://recomplauncher.com).
[Quiver Launcher](https://quiverlauncher.com) installs from GitHub releases. RecompLauncher builds the game from your disc through this port's launcher.

## Credits

- The original PC port, launcher and mod manager: [Castlesea](https://github.com/Castlesea/rb2-pc-port)
- The recompiler and Xbox 360 runtime: [ReXGlue](https://github.com/rexglue/rexglue-sdk), based on [Xenia](https://xenia.jp)
- The first open recompilation of this game: [WistfulHopes/RB2](https://github.com/WistfulHopes/RB2)
- JSON for Modern C++, toml++ and stb_image, included in `PortNative/third_party`

The C# of the launcher and mod manager was decompiled, so it is not the author's original text. `PortNative` and `RB2Effects` were rewritten.

Fan project, not affiliated with or endorsed by Bandai Namco Entertainment or Spike. Dragon Ball belongs to its rights holders.
