# Files a mod can have

For people who make mods. How to install mods is in the [README](../README.md). `Modloader/Schemas/character.schema.json` of the original port
describes `character.json`; this page has what goes beside it. The log in `logs` names every file that was not usable, and why.

A character mod is a folder in `Modloader/Characters`, or a `.rb2mod`. Numbers of characters are those of the mods and of the base game; the
port gives added characters their own numbers inside the game by itself. "Form folder" is `Forms/<number>_<any name>/` in the mod's folder. A file
that is not in the form folder is taken from the mod's folder, for all forms.

| File | What it does |
|---|---|
| `CharacterSelect/SuperAttacks/Skill_<n>_US.txt` | Name of an attack, one line of UTF-8. `n` is the number of the attack, or form × 100 + attack for one form only |
| parameters as `.json` | In `character.json`: `"parameters": "local:params.json"`. `schema_version` 1, then `source_id` (the character it starts from), `fields` with names such as `health`, `patches` with `offset` and `bytes`, or all 148 `bytes`. A `.bin` with the 148 bytes works too. A `hit_box` of 2 or more makes a giant: blows land on its whole height, its own reach further, and the camera stands further back |
| `CharacterSelect/<picture>_<id>.png` or `.jpg` | Own pictures, for the form with the number `id`: `chara_up_chips_l_` and `chara_up_chips_r_` (large, left and right side, 1024 × 1024), `versus_chara_` (128 × 512), `sc_chara_` or `character_face_` (beside the health bar, 128 × 128), and the small ones `chara_chips_` (character select and the results of a tournament), `chara_team_chips_` (teams), `sc_chara_s_` (the transformations in a fight) and `tenkaichi_chara_chips_` (the chart of a tournament; without it `chara_chips_`, cut round). In any folder there; `chara_chips_304__tx2d_5.png`, as tools name them, is fine too. Other sizes are scaled. What is missing is the picture of the character that the form looks like. A mod that changes a character of the game can have them too, with its number (`chara_chips_000`). In the form folder or the mod's folder. The game's pictures beside the health bar are round with clear corners; a square one shows its corners |
| `CharacterSelect/Names/CharacterName_<n>_US.txt`, `FormName_<n>_US.txt` | The name of the character `n` or of its form `n`, one line of UTF-8. Wins over the names in `character.json`. The first 30 letters are shown. Works for characters of the game too, for all their forms; without these files such a mod gives the name in its `character.json` |
| `"ui": {"character_select": "local:<folder>"}` in `character.json` | In a form: a folder for this form alone, with the pictures and `Names`. Pictures there can have any number. The form needs a `presentation_id`, which its files can have as their number |
| `Modloader/CharacterSelect/<picture>.png` or `.jpg` | Not a character: another picture in the menus, without a mod. In any folder there, with exactly the name of the game's picture: `chara_chips_004`, `battle_zone_chara_chips_016` (Battle Zone, 256 × 1024), `museum_picture_000` to `_430` (the museum), and any other that the menus show. `<picture>__tx2d_2` is only for number 2 of its file. A mod's own picture of a character wins |
| `sounds.json`, form folder | `"transformation_sound": n` uses the sounds of effect 0 to 10 when it transforms, 11 is silent. `"transformation_sounds": [...]` does that for each effect. `"interactions": {"intro": [[opponent, line, order]], "victory": [[opponent, line]]}` chooses the line said to this opponent; order 2 lets the opponent speak first. `"clips": {"<movement>": n}` plays sound `n` of the common bank when that movement begins |
| `cancels.json`, form folder | `{"cancel": [32 numbers]}`: which action may break off which, as in the game's own table |
| `transformation.json`, form folder | `{"whole_loop": true}`: the waiting part of a transformation plays its animation to the end |
| `studio_resources.json`, form folder or `Forms/Common` | `{"attack_source": n}`: the character of the game (0 to 99) whose rush attacks the mod's own attack files were made from. The game needs its table for their course |
| `loadout.json`, form folder | The row of the menus: `fields` are `aura_type`, `blast_up`, `blast_right`, `blast_down`, `blast_left` and `blast_push`, the numbers of the attacks at the start. `presets` in `character.json` win |
| `move_list.json`, form folder | The Skill List of the pause menu: numbers of the game's texts, `attack_00_name_id` and `attack_00_description_id` to `attack_13_…`. A name from `SuperAttacks` wins |
| `attack_pursuit.json`, form folder | How the fighter follows up a hit: the 128 bytes of a profile, `source_id` 0 to 25 is one of the game's |
| `resident_skill.json`, form folder | The 92 bytes of the special skill; `source_id` is a character |
| `Resident/<table>/<row>.json` or `.bin`, form folder | Changes a row of a table that all fighters share, see [Tables of the fight](#tables-of-the-fight) |
| `start_voice`, `arrival_voice`, `start_face`, `arrival_face` | In a branch of `transformer` in `character.json`. `false` leaves out the game's own line or expression |
| `transformer.partner_id` in `character.json` | Who is seen halfway through movements such as Frieza's. Without it, whoever the form turns into |
| `transformer.fusion` in `character.json` | Fusions with and into characters of mods; the partner has to be in the team, in any of its forms |
| `presets`, `selection_rules` in `character.json` | Attacks and items of the four sets, items 0 to 377; sets 2 to 4 are used when the player chose one for the character it is based on. `category_mask` limits in which restricted selections it may be chosen |
| `costume_names` in `character.json` | In a form: `{"1": "Turtle Gi"}` shows that name in place of "Costume 1" on the select screen, up to 64 characters |
| `Modloader/Overrides/<archive>/<number>__<name>.zpak` | Not a character: single files of the game, which win over every mod. `<archive>` is `Boot`, `Progress`, `BattleCharacter`, `BattleMap` or `BattleOthers` |

## Tables of the fight

The game keeps attacks, cameras, vibration and more in tables for all fighters (`operate_resident_param`). A mod changes row 25 of one with
`Resident/vibration/25.json`, or with a `.bin` that has the bytes of the row. The `.json`, also of the four files above, has `schema_version` 1, then `source_id` (the row it starts
from; left out: the row itself), `fields` with names, `patches` with `offset` and `bytes`, or all `bytes`. If two mods change the same row, the first one
has it, and the log names the other.

| Table | Rows × bytes | Table | Rows × bytes | Table | Rows × bytes |
|---|---|---|---|---|---|
| `animation_info` | 363 × 8 | `velocity_line` | 128 × 64 | `attack_pursuit` + | 208 × 16 |
| `blur` | 50 × 28 | `part_move` + | 89 × 40 | `blast_grapple` + | 22 × 120 |
| `cancel` | 15 × 64 | `blast_animation` + | 57 × 156 | `concentration` + | 51 × 80 |
| `common_camera` + | 63 × 52 | `grapple_camera` | 80 × 52 | `union_animation` + | 9 × 156 |
| `common_grapple` + | 30 × 120 | `skill_animation` + | 59 × 156 | `item_status` | 385 × 72 |
| `common_shot` | 128 × 48 | `skill_attack` + | 79 × 120 | `item_lv` + | 63 × 20 |
| `vibration` | 26 × 44 | `skill_effect` | 32 × 16 | `part_action` + | 111 × 8 |
| `part_animation` + | 188 × 156 | `animation_special` + | 22 × 16 | | |

Tables with + take new rows, up to number 255 (`attack_pursuit` 2047; `common_grapple`, `skill_attack` and `blast_grapple` 127; `part_animation` not 188
and 189). Names for `fields` exist in `animation_info` (`operation_flags`), `cancel` (`action_000` to `action_031`), `item_status` (`operation_flag`,
`group`, `condition_type`, `stat_index_0` to `4`, `stat_amount_0` to `4`, `mask_0` to `11`) and `item_lv` (`positive_limit`, `negative_limit`, `scale_0`,
`scale_1`, `curve_id`, `curve_parameter`).

Five tables have no rows of one size. A mod replaces them as a whole with `Resident/<table>.bin` or `.json`: `common_character`, `common_blast`,
`transform_in`, `transform_loop` and `transform_out`; the last three are animations.

## Models from other games

The original port's author converts characters from Xenoverse 2 and Sparking! ZERO. Such a mod has a normal model for the game, and files beside it that
the original finds by their name alone: `chara_304_1p.xv2face` belongs to costume 1 of character 304, `chara_304_D_1p` to its torn clothes. They may lie
anywhere in the mod. This was made from the original's reader; it was not tried with a real file, because there was none.

| File | What this port does with it |
|---|---|
| `.xv2face` | Moves the bones of the face for each picture of the eyes and the mouth, in fights. A costume without one takes that of another costume, if its model has all the bones |
| `.szface` | Moves the vertices of the face in fights: for the eyes and the mouth that the game shows, with bones of the face, and by its tracks in intros; the eyes of version 4 follow the opponent. `chara_304.szface` is for all costumes without one of their own |
| `.xv2char` | Is turned into a model of the game when the game starts, and shown in place of the normal one. Torn clothes without a file of their own show the whole ones. See below for what is lost |
| `Forms/304_name/costume_glow.json` | `{"no_glow": [1, 3]}`: costumes 1 and 3 of form 304 do not glow in fights |
| `Forms/304_name/tail_physics.json` | The bones `TAIL1`, `TAIL2`... of form 304 swing in fights. As in the original only words in the file count: `daima` and `ape` or `oozaru` are two other kinds of tail |
| `Forms/304_name/sz_physics.json` | The chains of bones in its `nodes` swing in fights, by the numbers of Sparking! ZERO. A chain with `"tail": true` is taken instead of `tail_physics.json`. Giants (`hit_box` 2 or more) keep the game's own movement in both kinds, as in the original. Its `rigs` turn helper bones by others before that |
| `.xv2anim` | Beside an `.xv2char`: its own animations, each shown while the game plays the one that it is named after |
| `.szchar` | A model from Sparking! ZERO, shown like an `.xv2char`. Its own animations are played too |
| `.szshade` | The normal model with the colours of Sparking! ZERO for the meshes that the file names |
| `.utfur` | Fur from Ultimate Tenkaichi on the meshes that the file names |
| `.xv2pack` | Effects from Xenoverse 2, which play in place of the game's effects that name them. See below |
| `.xv2fx` | An effect in the original port's own form: particles, ribbons, cones and small models. See below |
| `.szfx` | An effect from Sparking! ZERO, picture for picture, with its programs. `NAME.tune` beside it has its numbers. See below |

A costume uses one of `.szchar`, `.szshade`, `.xv2char` and `.utfur`, the first that it has in this order. The log says which file is left out.

A chain in `sz_physics.json` has `root` (a bone; all below it belong to the chain, but for those in `exclude`), and may have `damping`, `stiffness`, `radius`, `limit_angle`,
`world_damping_location`, `world_damping_rotation` (each times its list of numbers from root to tip in `curves`, if there is one), `gravity`, `dummy_bone_length`,
`teleport_distance`, `teleport_rotation`, `depth_rate`, `depth_rate_offset`, `strength`, `collide_from_depth`, and `spheres`, `capsules` and `planes` on other bones that stop it. Lengths are in metres,
angles in degrees. `wind` moves a chain with `"tail": true` by its own `curves`, faster while the fighter charges; with `"snake": true` the curves go along the tail.
A chain is a skirt with `"cloth": true` or a root whose name starts with `SKT`: those lie round the body in the order of their names, and legs do not go through.

For all chains of the file: `margin` (added to what stops them), `margin_caps` (the most of it, by bone), `radii` (by bone), `segments` (what lies between
two bones is stopped too), `whole_thighs`, `back_angle_after`, `skirt_passes` (up to 16) and `ring_stretch` (how far apart neighbours of a skirt may get, 1 is as they are at rest).

Forms 233, 234 and 238 swing their tails without such a file, as in the original.

This, the rigs and the tracks of `.szface` were made from the original's reader and tried with files made for the test only: no real file was at hand.

An `.szface` says by number which vertices it moves, so it only fits the model that it was made for: the `_i` file of that costume. One that asks for more than
the file has is ignored; the log says so. Two fighters with the same model also share the face. Its first track plays in the intro. In the original it ends
at once there, because its check only knows the actions of skills; its other code for intros shows that this was not meant, so here it goes on.

The original draws an `.xv2char` with the shaders of Xenoverse 2 that are in it. This port cannot run those, so it draws the model like the game's own
characters: with their light and shadow, their outlines, and the first picture of each material. What is different or lost:

- Materials that take their colours from a palette (`dyt`) show the plain picture, which can have quite other colours. The log says how many there are.
- Glow, moving pictures and other effects of the file's shaders.
- The model moves with the game's own skeleton. Bones that only the file has stay still against the next one that the game has, and the length of its
  bones is that of the normal model.
- Pictures have to be DXT1, DXT5, BC7 or without compression (32 bits), with sides of a power of two. Others are grey. Large ones are made smaller if all
  together have more than 8 MB.
- A model may need up to 8 MB for its triangles, about twice the game's largest. Larger ones are refused, and the normal model is shown.

The other kinds have shaders of their own as well, and lose the same: they have the game's light, and no glow or moving pictures. Besides that:

- `.szchar`, `.szshade`: only the shader knows which picture has the colours. This port takes the largest one that is stored as colours (sRGB); that is a
  guess. A mesh that is drawn several times, as for its outline, is there once. Draws that only darken what is behind them are left out.
- `.szshade` is known to the game's model by the place and the number of a mesh's vertices, so it only fits the model that it was made for.
- `.utfur`: the original draws up to 64 layers, this port at most 6 that stand for them. Each has a picture of its own, so very fine hair is a little thicker.
  The light on the hair (its pictures `root` and `strand_n`) is the game's own.
- Animations move only the bones that the game has. Fingers, hair or a coat with bones that only the file has stay still against the next bone above. An
  animation is found by the end of the name of the game's one: for `anim_BTL_CMN_run.mb` the file may have `CMN_run` or `run`.

An `.xv2pack` has whole effects of Xenoverse 2: a script, particles, trails, models that move, and the shaders for them. It may lie anywhere in `Modloader`. An
effect of the game starts it: some of its particles have a mark and the number of the pack, which is the CRC32 of the file's name without `.xv2pack`. The
mod's own effect file has to have them; the original's converter makes both. The library `RB2Effects` beside the game plays the pack as the original's does,
with the hands, the opponent, the shot and the hit. Only the look is simpler, because the pack's shaders cannot run here:

- Each part shows its first picture times its colours. Distortion, a second picture and a glow around it are missing.
- Parts that take light away are black, as thick as they are bright.
- Pictures have at most 256 x 256 pixels, or 128 x 128 when all packs together already have 8 MB. The formats are DXT1 to DXT5, BC4, BC7 and 32 bits.

`.xv2fx` and `.szfx` files also lie anywhere in `Modloader` and start the same way. Their number is in the file, not made from the name.

- An `.xv2fx` plays as in the original, which was compared part for part. Its models show their picture times their colours instead of using their own
  shaders, and there is no glow over the whole picture.
- The programs in an `.szfx` run on the processor. Each part gets a picture of 64 x 64 pixels from them, again whenever it changes. Overlapping lights look
  a little different from the original's, nothing fades where it meets the ground, and there is no glow over the whole picture. Programs of Direct3D 12's
  newer kind (shader model 6) are left out; the log says so.

All this was made from the original's readers and tried with files made for the test, because there was no real one.

The copies are in `Modloader/Cache/Xv2Models` and are made again when the mod changes.

## Characters of Raging Blast 1

The original port can use what a player took from their own copy of the first game. This port reads the same folders, beside `Modloader`; none of it comes
with this project. It was tested with stand-ins made from Raging Blast 2's own files, because there was no copy of the first game to try.

| Folder | What it is |
|---|---|
| `content/rb1/characters` | Mod folders like those in `Modloader/Characters`, which win over them |
| `content/rb1/maps` | `maps.tsv` and its folders, as in `Modloader/Maps` |
| `content/rb1/shaders/000022__db_font_pad_PS3_s.zpak`, or `Modloader/Shaders/RB1/db_font_pad_PS3_s.zpak` | The first game's way of drawing characters. A form of a character asks for it for each costume, in fights: `"costume_shaders": {"1": "rb1"}` |

A form with `"select_tab": "RB1"` comes before the other added characters on the select screen, in a tab of its own in the Sparking! ZERO look. With
such a form installed, PC Settings has a third look, Raging Blast 1, which opens on these characters. Any number of forms can be installed. The game itself has
room for 27 at a time: with more, they go to the ones that are shown, chosen or in the fight. So one character can have 27 forms at most, a fight
with full teams may not have room for everything that all of them can turn into, and a saved replay may show the base game's character instead.

## New stages

`Modloader/Maps/maps.tsv`, or `Maps/maps.tsv` in a `.rb2mod`. The first line has the names of the columns, separated by tabs, then one line for each stage:

```
slot_id	base_stage_id	directory	display_name	import_mode
0	3	my_stage	My Stage	native
```

`directory` is a folder beside `maps.tsv` with `map_NN`, `map_NN_i` and `map_NN_v` (`.zpak` or `.pak`), where NN is `base_stage_id`, 00 to 13. The stage
keeps the rules, sounds and effects of that stage of the game, and its menu picture unless there is `Maps/Thumbnails/map_<slot_id>.png` or `.jpg` (three digits, as in `map_000.png`). It is shown as it is: 1024 × 512, with the slant and the transparent edge that the game's own pictures have. The parts inside must have its number, too (`map_03.spr`). Unpacked, the
three files have room for 6 MB, 10 MB (`_i`) and 40.6 MB (`_v`). X on Map Select opens the list.

The files may be larger than the game's own. All files of a stage that are larger than what the game keeps for them (scene 5.6 MB, `_i` 9.6 MB, `_v`
38.7 MB) can have 56 MB together, unpacked.

The three files can be from the PS3 game. They are converted once, when the game starts, into `Modloader/Cache/PS3Maps`. The disc's own stage with that number
gives the shaders and every part that the mod leaves out; parts and shaders that the disc does not have are refused with a message in the log. For such a stage
`import_mode` `paired` takes the light (`.dat`) from the disc, too; `native` and `converted` keep the mod's. For others `import_mode` only matters for the files below.

Beside its three files the folder of a stage can have:

| File | What it does |
|---|---|
| `Textures/<name>.png` or `.jpg` | Replaces the stage's texture with this name (without its ending; capitals count). If several textures have the name, `<name>__tx2d_<number>.png` is for the one with that number in the file, from 0. Sides become powers of two, 2048 at most, and smaller if the stage's textures would need more than 48 MB. Only with `converted` |
| `vertex_streams.bin`, `vertex_streams.tsv` | Vertices for a stage larger than the console allowed. The table starts with the line `vbuf_name`, `offset`, `size`, then has a line for each list of vertices. Only with `converted`; a list whose size is not that in the stage is left out |
| `water_region.txt` | `center_x`, `center_z` and `radius`, each with a number behind it: the middle of the sea and how far it goes |

## Props

The things that attacks use beside the fighters, such as Gotenks' ghosts, are models with a number of their own. The game has 100 to 107: chocolate, rock,
two ghosts, tree trunk, capsule, ring and spear. A mod adds others up to 255, or replaces these, with a folder `Props/<number>_<any name>`, such as
`Props/108_sword`, that holds the three files of the model: `<name>_s.zpak`, `<name>_i.zpak` and `<name>_v.zpak`. `Props` can be in `Modloader`, in a
`.rb2mod` or in the folder of a character. If two mods use the same number, the first one counts, and the log names the other.
A prop of a mod glows softly, as in the original, unless its folder has a file called `no_glow`.
Props from 120 up are drawn without the dark outline, and only from the front, also where a material has two sides.

## Music

`.adx` files in `Modloader/Music`, or in `Music` of a `.rb2mod`, are at the end of the list of songs on Map Select (Y); the name of the file is
the title. One or two channels, not encrypted.

## Auras

`.json` files of the original's aura editor in `AuraCreator` (beside the game, in `Modloader` or in a `.rb2mod`) replace the game's aura for the characters they name:

```json
{"characters": [304, 0], "look": {"Name": "Gold", "Shape": "Classic", "Heart": "Flame", "Edge": [1, 0.7, 0], "Body": [1, 0.85, 0.3], "Core": [1, 1, 0.8], "Tips": 0.5}}
```

- `characters`: IDs from the mods, or of the base game. Of two files for the same character the later one counts: the game's folder, then `Modloader`, then `.rb2mod` files, each by file name.
- `Shape`: `Classic`, `Tongues`, `Fire`, `Spikes`, `Strokes`, `None`. `Heart`: `Cloud`, `Flame`, `None`.
- Colours are three numbers from 0 to 1 (or `X`, `Y`, `Z`): `Edge`, `Body`, `Core`, `Bolt`, `BoltGlow`, and `Outline`, which takes the place of the edge when `OutlineSize` is above 0.
- Factors, 1 is normal: `Width`, `Height`, `Reach`, `Density`, `Opacity`, `Fill`, `EdgeLight`, `Saturation`, `Tips`, `TipCount`, `TipVariety`, `Ragged`, `Rise`, `OutlineSize`, `Speed`, `Flicker`, `Pulse`, `PulseSpeed`, `Trail`,
  `FrontFlames`, `OuterGlow`, `OuterGlowSize`, `Glow`, `GroundLight`, `Lightning`, `BoltSize`, `BoltSpread`, `BoltTime`, `Sparks`, `Motes`, `MoteSize`.
- By situation: `Charge…` and `Dash…` (`Spikes`, `Count`, `Length`, `Size`, `Speed`), `ChargePulse`, `DashTail`; `Full…` and `Raging…` (`Size`, `Height`, `Spikes`, `Count`, `Length`, `Speed`, `Pulse`, `Glow`, `Lightning`);
  `CalmSize`, `CalmLight`, `MoveSize`, `StandSize`. By ki: `OffKi` (below it there is no aura), `LowKiAura`, `LowKiSize`, `MidKiSize`, `HighKiSize`.
- Flames: `ReachWithKi`, `TipCurve`, `TipClimb`, `TipBreak`, `Whip`, `WhipSpeed`, `HighKiSpikes`, `Chaos`, `Softness`, `SeeThrough`, `GroundFade`, `Hot`, `HeldFrames` (each picture of the flames stays for so many ticks), `StandTail`, `ChargeTail`, `DashTurn`, `DashTailWidth`, `DashTailHeat`, `LowKiOutline` (the outline that is left with little ki).
- Pieces that break off: `TearCount`, `TearSize`, `TearRise`, `TearLast`, `TearVariety`, `TearLarge`, `TearLargeSize`, `TipBits`, `BitSize`, `BitRise`, `BitLast`; also `Smoke` and `Streams`.
- Inside and light: `InnerEdge`, `InnerBody` and `InnerLightColour` (colours), `InnerSize`, `InnerLight` (with `Classic`), `CloudBlur`, `CloudDepth`, `GlowSpread`, `OuterGlowWidth`, `OuterGlowOwn` with the colour `OuterGlowNear`, `BoltTwist`, `BoltLight`, `Contrast`.
- Only with `Classic`: `KiHeight`, `KiWaves`, `KiSpeed`, `KiOpacity`, `KiLight`, `KiEdgeLight` and the colour `KiCore`.
- The burst when full power or Raging Soul begins: `FullBurst`, `RagingBurst`, `BlastSize`, `BlastDome`, `BlastFlash`, `BlastPillar`, `BlastArcs`, `BlastLines`.
- `"game": {"SpeedBlur": 0.22}`: how much is left of the game's own haze.
- Left out without a message: effects over the whole screen (`Heat`, `Bloom`, `Darken`, `Tint`, `Shock`, `Shake`, `BlastDark`) and a few details of the original's drawing (such as `Gaps`, `Veil`, `TwoColours`, `Volume`, `Rays`, `HandPoint`, `TipFollow`). The original draws auras with programs that exist only compiled, so the look is close, not the same.

This port draws them in its own way, so they resemble the original's but are not the same picture. The editor's other fields are left out without a message.

## Rain and planet

A mod can change two of the extras with files in `Features` (in `Modloader` or in a `.rb2mod`). The original's own files work, too: with a copy of its folder `content/features` as `Modloader/Features`, the rain and the planet have their sounds, and the planet is the Earth.

- `raging_rain/raging_rain.ini`: `rise_seconds`, `fall_seconds`, `speed`, `wind` (two numbers), `density` (0 to 4), `brightness`, `color` (red, green, blue, opacity), `splashes`, `splash_size`, `splash_seconds`, `splash_color`, `volume` (0 to 2), and the drops `near`, `middle` and `far`: the size of the box round the camera, how many (up to 30,000), width and length, all lengths in metres.
- `raging_rain/rain.wav`: the sound, as a loop. 16 bits, one or two channels.
- `planet_destruction/planet_destruction.ini`: `hp_percent` (health below which it happens), `freeze_at` (percent of the attack's film where it cuts to space), `resume_speed`, `flash_frames`, `sky_brightness` and `planet_brightness` (0 to 1),
  `beam_skills`, `explosion_skills` and `off_skills` (`character:attack`, or `character:attack@percent` for an own cut), `rush` (`off`, `beam` or `explosion`, for attacks with blows), `impact_tint` (`character:attack=red,green,blue`, with spaces between them).
  Below `[beam]` or `[explosion]`, for one of the two kinds: `freeze_at`, `impact_start`, `impact_frames`, `impact_size`, `impact_color`, `planet_radius`, `sounds` (`name.wav@tick`, or `name.wav@tickx0.5` with a volume; 60 ticks are a second).
- `planet_destruction/space_atlas.png`: 2048 x 1536 pixels with the sky in the first 1024 x 1024 and the planet beside it.

With these files of the original the scene is the original's: the camera flies its path, and its beam or explosion is there instead of this port's own drawing. All of them are in its folder `planet_destruction`; without them the scene looks as before.

- `impact_space_beam.spa` and `impact_space_explosion.spa`: the path of the camera, as an animation in the game's own form with the bones `|camera1` and `UTILITY` (where the beam starts, and where it goes).
- `ut_impact_0_00.efdr` and `ut_impact_0_00_param.dat` (the beam), `ut_impact_1_00.efdr` and `ut_impact_1_00_param.dat` (the explosion), with their pictures in `ut_effect.spr` and `ut_effect.vram`: effects in the game's own form.
- In the `.ini` they also read `scale`, `anchor_height`, `sky_tiles`, `own_beam` (`character:attack` of those that keep their own effect), `ut_beam_colors` (`character:attack=number`: 0 yellow, 1 red, 3 violet, 4 light blue, 5 pink, 6 cyan, 7 blue, 8 green, 9 orange-red, 10 orange; else the one nearest to `impact_tint`),
  and below `[beam]` or `[explosion]` `scale`, `reference_frame`, `planet_offset`, `planet_screen_angle`, `effect_size` (of an attack's own effect) and `ut_blast_size`.
- `effect_sizes` (`character:attack=size`) shows an attack's own particles beside the effect in space, 0 to 10 times as large. `roll_sign` and `right_sign` (1 or -1) turn the camera and the planet's place around.

Each line is `name = value`. Other names are left out without a message. So are the original's `ut_beam_…` (settings and pictures), `ring_tint` and `cloud_tint`, which it only needs when the effect does not start, and `ut_sky_light`.

## Items for Ultimate Customize

Folders in `UltimateCustomize` (in `Modloader` or in a `.rb2mod`), as in the original port, whose guide and schemas describe every field:

- `Categories/<name>/category.json`, `Name_US.txt` and, if you like, `Description_US.txt`. An `id` from 0 to 8 is one of the game's own lists: melee, ki, super, defense, special, ability down, accessory, CPU, galaxy. Any other `id` is a category of its own, below the game's six (`"menu": "top_level"`) or in "Etc." (`"menu": "etc"`), and the menu scrolls to it.
- `Items/<name>/item.json`, `Name_US.txt` (up to 40 letters fit) and `Description_US.txt` (up to 200, two lines). `activate_hidden` brings back an item 0 to 377 that the game has but does not show.
- `RetailText/<number>/Name_US.txt` and `Description_US.txt`: other words for the game's own item 0 to 377.
- `Characters/<name>/rules.json`: `identity` (`retail:000` is Goku), `base_point_limit`, `allowed_categories`, `allowed_items` (both for added items), `blocked_items` (also the game's own, as `retail:123`).

The effects `attribute_boost`, `raw_battle_aggregate` and `raw_status_operation` work. A package with one mistake in it is left out as a whole, and the log says why.

What is different here:

- "Item List" shows the items of an added category under "Special Item" or "Ability Down Item", always with their cost.
- There is room for 24 added items at once. `Modloader/UltimateCustomize/rows.txt` remembers which item has which place, because the save file only has numbers. Keep it with your save.
- The sets that you make for an added character are in `Modloader/UltimateCustomize/sets.txt`, not in the save file, which has room for the game's own characters only. LB and RB do not turn to another form there.
- `Presentation/Original/<part>/<name of the game's texture>.png` or `.jpg` is another picture for one part of the menu; other menus keep theirs. The parts are `custom_power_plate` and
  `custom_item_list_2` (both make the page Item List) and `custom_skill_l` (the character's name and the choice of the set). Names are for example `item_plate`, `rb2_window_small`,
  `limit_count_007` and `title_base`. The picture may have any size up to 2048 x 2048 and is shown as large as the game's.
- `icon`, `layout` and `page_size` do nothing. The menu has no place for the picture of an item, and scrolls by itself.
- `aura_override` and `replace_bound_skill` are refused. The original knows their names, but refuses them as well.

## Events in movesets

Beside the game's own kinds of events, these work, for either player:

| Kind | Value | Data |
|---|---|---|
| 20 | bone | Starts an effect of the moveset file: slot 0 to 7 (banks 17: 0 to 2, 18: 0 and 1, 19: 0 to 2), flags (1: goes on until a signal, 2: ends with the action), size, height |
| 21 | slot 0 to 7, or 255 for the effects of the attack itself, or 256 + bone | Signal 0 to 31; 2 ends an effect of kind 20 |
| 24 | 253 | Ticks (up to 120), and how many of the first ones (up to 10) without any movement: the opponent stays at least so long in the reaction to a hit. 1 ends it |
| 25 | 254 | 0 leaves the camera of this movement to the game, another number takes the movement's own again |
| 29 | 0 behind and 1 in front of the opponent, 2 and 3 the effect of vanishing | Distance (3 if left out), or seconds for value 3. Only in special attacks |
| 33 | | Sound of the character's own bank, in the intro too |
| 47 | | 0 hides the props of both players, 1 shows them again. A prop that comes within 5 seconds after is hidden too |
| 49 | | 1 turns the fighter's second look on and 0 off, seconds it takes (0 to 10) |
| 50 | | Number of a track of the fighter's `.szface`, which starts |
| 52 | | The voice of the intro starts now. With a track for the intro it waits for this event, and is not heard without it, as in the original |

The second look is in the model itself, by name: while it is on, a material `BODY` looks like the material `BODY#alt`, and a picture `body.tga` like
`body.tga#alt`. `body.tga#fade` is the other way round: at first it shows `body.tga`, then itself. Pictures only change into one of the same size and
format; they do it in small blocks. While it is on, the changed materials glow in a pulse. This is made from the original's reader and was
tried with a model made for the test, not with one of a real mod.

A movement with a camera of its own (track kind 1 or 2, as the game's films have it) is seen through that camera in every attack and in the intro, and the camera shakes
with the attack. Auras are not drawn then, and in the first steps of an attack the opponent is not either.

The description of an effect in a file has room for its place: how much larger it is (at 0x64; 1 is twice as large), how far it is moved in metres (three numbers at 0x68)
and turned in degrees (three at 0x74). The game leaves them alone, and they are 0 in its own files.

## Drawing

A material whose name ends in `twosided` is drawn from both sides, for capes and hair.
