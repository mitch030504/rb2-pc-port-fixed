# Raging Blast 2 PC Port: recovered mod source, with Linux support

Recovered from the shipped binaries. This is not the author's original text: comments,
some local names and the original file layout were not in the binaries.

| Folder | From | State |
|---|---|---|
| `RB2ModCore/` | `Mod Manager/RB2ModCore.dll` | C#, builds |
| `ModManager/` | `Mod Manager/Raging Blast 2 Mod Manager.dll` | C#, builds; `--cli list` and `--cli map` match the shipped build |
| `Launcher/` | .NET bundle inside `Raging Blast 2 Launcher.exe` | C#, builds; passes its own `--self-test` |
| `ModManagerStub/` | `Raging Blast 2 Mod Manager.exe` | C++ rewritten from the disassembly; matches the shipped one in 3 launch tests under Wine (error boxes not tested) |
| `RB2Effects/` | `RB2Effects.dll` | C#, rewritten from the disassembly; all 14 exports, every file type, playback and draw calls. The game loads it to play `.xv2pack` files. Output matches the original on 393 generated files; `xv2fx_open_data` is new |
| `PortNative/` | `Raging Blast 2.exe` | C++, the mod loader up to the point where it adds characters: see below. Everything else in the exe is only mapped |
| `native-map/` | `Raging Blast 2.exe` | Maps only, no source: see below |

Not recovered as source:

- The author's text of `RB2Effects.dll`: C# compiled with NativeAOT, so there is no IL to decompile. `RB2Effects/` is an
  independent rewrite with the same behaviour. `native-map/DumpC.java` regenerates Ghidra's pseudo-C of the original.
- Most of the port's C++ in `Raging Blast 2.exe` (all but `PortNative/`): optimized, no PDB. `native-map/port_functions.tsv`
  lists the functions that reference a first-party string. It is a lower bound.
- The recompiled retail game in the same exe: left out on purpose. It is the game, not the mod.

## Linux

The game (`Game/`), launcher and mod manager run natively. `Game/` is a new program and not in the original: `src/mods.cpp` joins it to
`PortNative/`, and `RB2ModCore/RB2ModCore/NativeGame.cs` is how the launcher and mod manager start it and write its settings (`rb2.toml`).
Without `rb2` in their folder, the two work with the original port instead and start its `Raging Blast 2.exe` through `RB2_RUNNER` if set,
otherwise `umu-run`, otherwise `wine`. The tests of the C# parts: `dotnet run --project tests`.

Changes from the original, mostly in `RB2ModCore/RB2ModCore/HostShell.cs`:

- Finds a game running under Wine, so mods and updates are not changed while it is open.
- The launcher looks for updates in this repository's releases, and never replaces itself with the original port's launcher.
- Folders open with `xdg-open`; `rb2mm:` links are registered with a desktop entry.
- The logo, background and icon of the launcher and mod manager are the game's own, taken from the player's disc (`Launcher/RB2Launcher/DiscArt.cs`)
  and kept in the folder `artwork`. No download has them.
- Controllers in the launcher's menus are read from evdev (`Launcher/RB2Launcher/LinuxPads.cs`).

## The game's code

`rexglue` translates the code in `default.xex` to C++. The program (`Game/src`) does not contain any of it. It is built into a library of its own,
`librb2_game.so` or `rb2_game.dll`, which the program loads at the start:

- `Game/src/game_code.h` is the border between the two. Only plain types cross it.
- `Game/gamecode/include` has the few standard functions that the translated code uses. With these it needs no headers of the system.
- `Game/gamecode/build.sh` compiles it with clang and lld only.

So a release has everything except that library, and each player builds it from their own disc: `Launcher/RB2Launcher/GameCodeBuilder.cs` does
the same as `build.sh`, with the compiler in the folder `compiler`. From the command line: `"Raging Blast 2 Launcher" --prepare --game GAME.iso`.

`Game/release.sh` makes the downloads. It needs no game. It takes clang and lld from LLVM's official releases of version 20.1.8:
`LLVM-20.1.8-Linux-X64.tar.xz` and `clang+llvm-20.1.8-x86_64-pc-windows-msvc.tar.xz`, both unpacked. `Game/pack.sh` picks the few files that are needed.

## The graphics library

`Game/graphics/build.sh`, which `Game/build.sh` runs, builds one library of ReXGlue from its source with `Game/graphics/clears.patch` and `Game/graphics/fsr/fsr.patch`. The second one enlarges the finished picture to the window with AMD's FSR 1 (EASU only, MIT licence). It holds the shader already compiled; the sources beside it need `ffx_a.h` and `ffx_fsr1.h` from [AMD's repository](https://github.com/GPUOpen-Effects/FidelityFX-FSR), `glslc -O` for Vulkan and `D3DCompile` with `ps_5_1` for Direct3D. The game clears
its pictures by drawing over them with 4x anti-aliasing. ReXGlue copied the whole picture to another format for that, and back, four times a frame.
With the patch it clears the picture where it is. At 3x resolution on an Intel Iris Xe that gave 42 instead of 31 pictures a second on Linux, and 27
instead of 22 with the Windows version in Proton. On Windows the patch also makes Intel chips use the same way of drawing as others: it is the faster one now.
`fill_cleared_edram = false` under `[gpu]` in `rb2.toml` turns it off. The patch has a test, which runs with those of ReXGlue.
The idea to look there came from [dbz4](https://github.com/LBFury/dbz4), a recompilation of the first Raging Blast.

## Windows

The Windows programs are built on Linux too. The game needs Microsoft's Windows SDK and C++ libraries. [xwin](https://github.com/Jake-Shadle/xwin)
downloads them and asks you to accept Microsoft's licence:

    xwin --arch x86_64 splat --output msvc --use-winsysroot-style --preserve-ms-arch-notation
    MSVC_ROOT=msvc Game/build.sh YOUR_GAME.iso
    dotnet publish Launcher -c Release -r win-x64 --self-contained -o Game/out-windows
    dotnet publish ModManager -c Release -r win-x64 --self-contained -o Game/out-windows

## PortNative

Parts of the exe rewritten as standalone C++20. `Game/` uses them; each also has a small program to test it.

| Files | Does | Compared with the original exe |
|---|---|---|
| `zip`, `rb2mod_install` | Unpacks `.rb2mod` files and settles conflicts | 218 cases: log, output and unpacked files. Known differences: 3 on Linux, about Windows file names |
| `character_config`, `mod_manifest` | Read `character.json` (schema 1 to 4) and the older `mod.toml` | 36,000 good and broken files: accepted, or the same error text. The values they read are not compared |
| `character_folders` | Goes through all mod folders: names, IDs, duplicates, settings | 60 random `Modloader` folders, packed mods included: the same 12,060 log lines in the same order, for these five rows together |
| `character_sources` | Where each part of a character comes from: `rb2:` and `local:` references, for the character and its forms | as above |
| `asset_name`, `character_archives` | What archive names mean; whether a character's own model, move, attack, sound and aura folders are complete; whether its forms fit together; whether a character that takes nothing from the base game has everything | as above |
| `container` | Which `.pak` and `.zpak` files the game can use and for which console they are; which mod wins when several replace the same file | as above; also the same verdict on 600 real files from the game |
| `packed_file`, `ps3_files`, `ps3_convert`, `ps3_effects` | Mods made from PS3 files: unpacks them and rewrites textures, materials, movesets and attacks for the game | 620 random characters, many damaged: the same log lines, and all converted files identical byte for byte but those with textures whose small sizes the original puts where the console does not look for them. Those are checked on their own, and in 60 models of the real PS3 game every size of every texture (without normal maps) is the same as in the Xbox 360 game. Files that are surely from the PS3 are converted too, which the original leaves to its graphics code |
| `ps3_stages` | Stages made from PS3 files: vertex colours, textures and shaders, the last from the player's own disc | `check_stages.py`. The 14 stages of the real PS3 game: textures the same as in the Xbox 360 game but for normal maps, which are compressed again, vertices the same but for rounding of normals. A fight on some of them, next to the Xbox 360's |
| `patched_archive` | Shows the game its archives with the files of mods in them, without writing anything | `check_archive.py`, and costumes from both consoles seen in a fight |
| `../Game/src/pc_menu`, `pad.h` | The PC Settings menu, and what its control settings change in what the game reads from a controller. It is new: the copy of the original that this source is from does not have such a menu yet | `check_pad.cpp`, and tried in the main menu and a fight with the keyboard, which the program turns into a controller. Not tried with a real controller |
| `../Game/src/fps120`, `matrix.h`, `frame_skip.h` | A second picture for every tick of the game, with the camera, the objects, the fighters and what else has a place of its own (energy balls) half way. The way of the original port (a changed graphics driver) is not used | `check_fps120.cpp` for the arithmetic, and compared pictures of a fight |
| `button_icons` | PlayStation symbols in place of the Xbox ones. The disc has them, unused, among the pictures of its loading screen; they are read when the game starts and put into each texture package once it is complete | `check_button_icons.cpp` with files 22 and 23 of the boot archive; seen in menus and in a fight on Linux. A pressed button has no glow |
| `../Game/src/unlock.h` | What is unlocked in the save file. The original copies a completed save over the player's; here the game adds the same unlocks to the player's own, right after checking the save on loading and right before the checksum on saving | Seen with an old and with a new save: all 100 characters, and the save loads again. Attacks, stages and the museum were compared as numbers, not looked through one by one |
| `added_characters` | Gives added characters their place in the game's tables, writes the values that mods change for the game's own ones, and says for each file the game asks for whether it comes from the mod or from which base game character | `check_added.py`, and three added characters seen on the select screen and in a fight, with a transformation and the Skill List. Not compared with the original |
| `../Game/src/form_extras` | What `sounds.json`, `cancels.json` and `transformation.json` change in a fight | `check_added.py` for the reading; a fight with a transformation, a win and its replay, with the game's calls logged |
| `../Game/src/tag_team`, `tag_team_fight` | Tag Team and Battle Royale. The game only knows one fighter for each side, so everything that belongs to a partner changes places with what the side's own fighter has there, whenever the game works on that partner. The way of the original port; replays, the menu entry and full speed for a crowd are new | By hand: whole fights of 2, 3 and 50 a side, again, left, as a replay, and with fusions |
| `../Game/src/online_packets.h` | What two PCs send each other in online modes, how it is read, and the number for "the same mods". `online.cpp` answers the game's calls to Xbox LIVE with it. Raise `kVersion` when a change makes fights go another way | `check_online`: cut off and 200,000 damaged packets. Fights between two copies, with 40 to 55 ms of delay and 2% loss, 60 against 120 FPS, Linux against Windows (GE-Proton): every place of the fighters the same to the bit, as far as it was sampled |
| `../Game/src/tag_team_replay.h` | What each partner pressed, by picture, and whom the players chose: the game does not keep that for a replay. A text file for each saved replay | `check_tag_replay`; fights of 2, 3 and 38 a side, saved and shown again after a new start: everybody stands in the same place in each picture |
| `../Game/src/skinning` | The bodies follow their bones: the game's busiest loop, with the processor's own vector instructions | 2.8 million calls compared with the game's own code, the same to the last bit |
| `../Game/src/moveset_events`, `clip_camera` | Events and cameras in movesets that the game itself does not follow, and effects that their file puts elsewhere | By hand, with borrowed data: the camera of one of the game's own ultimate attacks |
| `auras`, `../Game/src/auras` | Reads the files of the original's aura editor and draws them with the game's own renderer. The original uses programs for the graphics card that exist only compiled, so the shape is new | `check_added.py` for the reading; fights with charging, dashes and a change of fighter |
| `other_model`, `xv2_model`, `sz_model` | Turns an `.xv2char` or `.szchar` into the game's own kind of model, on the bones of the one that it goes with. `sz_file` reads the files of Sparking! ZERO's models, `game_structure` reads and writes the game's. Made from the original's readers; not tried with a real file | `check_xv2_models.py` and `check_more_models.py` with made-up files, 1200 of them damaged; both seen in fights with files made for the test |
| `model_looks` | Only changes the look of the game's model: the colours of an `.szshade`, the fur of an `.utfur`. Made and tried like the others | `check_more_models.py`, 800 of them damaged; both seen in fights with files made for the test |
| `own_clips` | The animations of `.xv2anim` and `.szchar`: finds the one for an animation of the game and says where the game's bones are at a moment of it. `model_extras` puts them there | `check_more_models.py`, 500 of them damaged; both seen in a fight with files made for the test |
| `block_pictures` | Reads pictures in BC7, DXT1 and DXT5, and makes DXT1 and DXT5 | `check_more_models.py`; all eight ways of BC7 once compared with another decoder, no difference |
| `model_files`, `face_poses`, `../Game/src/model_extras` | What lies beside models that were converted from other games: finds the files, moves the faces of `.xv2face` and takes the glow of `costume_glow.json` away. Also the shaders of Raging Blast 1 for costumes that ask for them | `check_models.py` with made-up files, 500 of them damaged; no real file was at hand |
| `../Game/src/moveset_events`, `second_looks` | Events in movesets that the game does not know: teleport, own effects, sounds, props that hide, tracks of the face and the second look of a model, whose materials glow | A fight in which an event of the running moveset was changed into each kind |
| `face_shapes` | Faces of `.szface`: how much each shape shows, what it moves, its tracks and the eyes that follow. `model_extras` writes that into the game's vertices. Made from the original's reader; not tried with a real file | `check_models.py` with made-up files on made-up bones, 500 of them damaged; seen in a fight with a file made for the test |
| `effect_packs`, `../Game/src/effect_packs` | Finds the effects of mods; draws what `RB2Effects` plays from an `.xv2pack` | `check_effect_packs.cpp`; seen in a fight with a made-up pack |
| `own_effects`, `../Game/src/other_effects` | Plays `.xv2fx` files | `check_own_effects.cpp`; 2,600 random files gave the same corners, colours and pictures as the original's own functions. Seen in a fight with a made-up file |
| `sz_effect`, `shader_code` | Plays `.szfx` files. `shader_code` runs programs for graphics cards (DXBC, shader model 5) on the processor | `check_sz_effects.cpp`; the camera's numbers and the tone curve against the original's own code. Seen in a fight with a made-up file, not with a real one |
| `spring_bones` | Bones that swing (`sz_physics.json`, `tail_physics.json`), by the steps of KawaiiPhysics as in the original, with its wind, skirts and rigs. Made from the original's reader; not tried with a real file | `check_models.py` with made-up files on a made-up model, 500 of them damaged; seen in a fight on the game's own tails and capes |
| `space_path` | Reads the path of a camera from an animation of the game, for Planet Destruction | `check_added.py` |
| `features` | Reads the settings and the sound that a mod has for the rain and for Planet Destruction | `check_added.py` |
| `ultimate_items`, `../Game/src/ultimate_items` | Items for Ultimate Customize from mods. They take rows of the game's own tables that it does not use, so its menu, save file and fights know them. The original has its own editor for this | `check_added.py` for the reading; an item seen in the menu, chosen, saved, and its values read in a fight |
| `../Game/src/custom_sets` | Own sets of attacks and items for added characters. The game's menu edits the character that the added one starts from, whose words are exchanged only while the menu runs | sets made in the menu, saved, and read in a fight; the other character's save record compared |
| `../Game/src/character_select`, `character_list`, `select_fighters` | The select screen: pages with added characters, the list of the Sparking! ZERO look, and the fighters and the stage in 3D | seen in Single, Team, Power Battle, Training, Battle Zone, World Tournament and Ultimate Customize |
| `../Game/src/small_pictures` | The small pictures of added characters, their names in the results of a tournament, and the pictures in `Modloader/CharacterSelect` | seen with made-up pictures: character select, Battle Zone, museum, teams, transformations, and tournaments of 4 and 16 up to the results |
| `mod_file` | Reads every file of a mod, also from protected `.rb2mod` files, whose unpacked files stay encrypted | `check_protected.py INSTALLER`; the original program opens a file that was made the same way |
| `stages`, `picture` | Reads `maps.tsv` and the stages of mods; reads and scales the pictures of a mod | `check_added.py`; a fight on such a stage; the pictures on character select, the versus screen and in a fight |
| `character_registry` | Which mod gets which character ID, form number and costume when several want the same one | as above, with the number of characters, transformations and costumes accepted |

    PortNative/tests/all.sh

For Windows use `x86_64-w64-mingw32-g++ -static`. `scan_mods GAME_FOLDER` is useful by itself: it says which mod folders
are fine and what is wrong with the others. Like the game, it puts converted PS3 files in `Modloader/Cache`.

For mods made from PS3 files, the game's own rules apply here too: `mod.toml` should say `platform = "ps3"`, because movesets and attacks
of the PS3 game carry no mark that shows where they are from. Only the effects of a PS3 attack come
from its file, its program is that of the Xbox 360 version. The game takes it from the disc; `scan_mods` looks for the unpacked files in
`content/characters/blasts`, as the original does, and refuses such a mod without them.

The test compares messages only. Which base game character a part falls back to is taken from the exe's code and not checked.
Files of the Xbox 360 version are judged by name and markers only, as the original does at this point; their content is not checked.

The game's code asks at 15 places whether a character's number is below 100. `Game/rb2_manifest.toml` lists them, and `CompareCharacter` in
`Game/gamecode/game_code.cpp` gives them the limit 128, so that added characters use their own rows of the tables. Without it the signature
skill of an added character never ended.

Mods of the kinds `transformation` and `costume` are only
registered, which is all the original does with them.

More than the original: four attacks of the PS3 game (015_01, 047_00, 051_01, 077_06) also have an object, such as a rock.
The original refuses those, and with them the whole character; here they are converted.
Stages of the PS3 game: the original accepts only some layouts of vertices, swaps red and blue in the vertices' colours, and leaves plain textures larger
than 16 × 16 scrambled. Here the colours and textures are as in the Xbox 360's own files.

Stricter than the original: `local:C:/x` in `character.json` and paths like `/x` in `mod.toml` are refused, because on Windows
they leave the mod's folder. On Linux, file names in a mod must match in upper and lower case.
`third_party` holds the JSON and TOML libraries (MIT) and stb_image (public domain), versions close to those in the exe.

## Native map

- `source_map.tsv`: functions tied to the original source file, with nearby line numbers and names.
  File attribution comes from path strings in the code; lines and names are nearest-match guesses.
- `non_game_functions.tsv`: every function outside the recompiler's game table, libraries included.
- `port_functions.tsv`: functions that reference an `rb2::` or `RB2_` string.
- `classes.tsv`: the port's C++ classes, their base classes and virtual functions, from the exe's type information.
- The `.py` files regenerate these from the exe.

The runtime is a modified rexglue. Its file layout best matches the public v0.1.0-v0.1.2 releases
(87 of 93 paths named in the exe): https://github.com/rexglue/rexglue-sdk
Files named in the exe but not in v0.1.2 include `external_character_renderer.cpp`,
`external_vfx_renderer.cpp`, `placed_texture_heaps.cpp` and `frame_skip.cpp`.

## Build

    dotnet build ModManager -p:EnableWindowsTargeting=true
    dotnet build Launcher -p:EnableWindowsTargeting=true
    x86_64-w64-mingw32-g++ -std=c++20 -O2 -municode -mwindows -static ModManagerStub/main.cpp -o "Raging Blast 2 Mod Manager.exe"

The effects library, for both systems on Linux (`Game/release.sh` does it too). It belongs beside the game, which only says so in its log when it is not there:

    RB2Effects/build.sh linux Game/out
    MSVC_ROOT=msvc RB2Effects/build.sh windows Game/out-windows

`RB2Effects/compare.sh` compares its code with the original DLL, `RB2Effects/check_library.sh` checks the built library.

## Hand edits to the decompiled C#

- `ModLibrary.cs`: object initializer rejoined.
- `GamepadInput.cs`: `LibraryImport` methods restored to `partial` declarations.
- `MainWindow.cs` (Launcher): explicit base constructor call removed.
- Project files: NuGet versions taken from the shipped `deps.json`; image assets unpacked.
