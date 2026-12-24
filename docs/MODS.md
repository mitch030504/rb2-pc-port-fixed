# Files a mod can have

For people who make mods. How to install mods is in the [README](../README.md). `Modloader/Schemas/character.schema.json` of the original port
describes `character.json`; this page has what goes beside it. The log in `logs` names every file that was not usable, and why.

A character mod is a folder in `Modloader/Characters`, or a `.rb2mod`. Numbers of characters are those of the mods and of the base game; the
port gives added characters their own numbers inside the game by itself. "Form folder" is `Forms/<number>_<any name>/` in the mod's folder. A file
that is not in the form folder is taken from the mod's folder, for all forms.

| File | What it does |
|---|---|
| `CharacterSelect/SuperAttacks/Skill_<n>_US.txt` | Name of an attack, one line of UTF-8. `n` is the number of the attack, or form × 100 + attack for one form only |
| parameters as `.json` | In `character.json`: `"parameters": "local:params.json"`. `schema_version` 1, then `source_id` (the character it starts from), `fields` with names such as `health`, `patches` with `offset` and `bytes`, or all 148 `bytes`. A `.bin` with the 148 bytes works too |
| `CharacterSelect/<picture>_<id>.png` | Own pictures, for the form with the number `id`: `chara_up_chips_l_` and `chara_up_chips_r_` (large, left and right side, 1024 × 1024), `versus_chara_` (128 × 512), `sc_chara_` or `character_face_` (beside the health bar, 128 × 128). Other sizes are scaled. 8 bits per colour, not interlaced. In the form folder or the mod's folder. The game's pictures beside the health bar are round with clear corners; a square one shows its corners |
| `sounds.json`, form folder | `"transformation_sound": n` uses the sounds of effect 0 to 10 when it transforms, 11 is silent. `"transformation_sounds": [...]` does that for each effect. `"interactions": {"intro": [[opponent, line, order]], "victory": [[opponent, line]]}` chooses the line said to this opponent; order 2 lets the opponent speak first. `"clips": {"<movement>": n}` plays sound `n` of the common bank when that movement begins |
| `cancels.json`, form folder | `{"cancel": [32 numbers]}`: which action may break off which, as in the game's own table |
| `transformation.json`, form folder | `{"whole_loop": true}`: the waiting part of a transformation plays its animation to the end |
| `start_voice`, `arrival_voice`, `start_face`, `arrival_face` | In a branch of `transformer` in `character.json`. `false` leaves out the game's own line or expression |
| `transformer.fusion` in `character.json` | Fusions with and into characters of mods; the partner has to be in the team, in any of its forms |
| `presets`, `selection_rules` in `character.json` | Attacks and items of the four sets, items 0 to 377; sets 2 to 4 are used when the player chose one for the character it is based on. `category_mask` limits in which restricted selections it may be chosen |
| `Modloader/Overrides/<archive>/<number>__<name>.zpak` | Not a character: single files of the game, which win over every mod. `<archive>` is `Boot`, `Progress`, `BattleCharacter`, `BattleMap` or `BattleOthers` |

## New stages

`Modloader/Maps/maps.tsv`, or `Maps/maps.tsv` in a `.rb2mod`. The first line has the names of the columns, separated by tabs, then one line for each stage:

```
slot_id	base_stage_id	directory	display_name	import_mode
0	3	my_stage	My Stage	native
```

`directory` is a folder beside `maps.tsv` with `map_NN`, `map_NN_i` and `map_NN_v` (`.zpak` or `.pak`), where NN is `base_stage_id`, 00 to 13. The stage
keeps the rules, sounds, effects and menu picture of that stage of the game. The parts inside must have its number, too (`map_03.spr`). Unpacked, the
three files have room for 5.9 MB, 10 MB (`_i`) and 40.6 MB (`_v`). X on Map Select opens the list. `slot_id` and `import_mode` are not looked at.

## Music

`.adx` files in `Modloader/Music`, or in `Music` of a `.rb2mod`, are at the end of the list of songs on Map Select (Y); the name of the file is
the title. One or two channels, not encrypted.

## Events in movesets

Beside the game's own kinds of events, these work, for either player:

| Kind | Value | Data |
|---|---|---|
| 20 | bone | Starts an effect of the moveset file: slot 0 to 7 (banks 17: 0 to 2, 18: 0 and 1, 19: 0 to 2), flags (1: goes on until a signal, 2: ends with the action), size, height |
| 21 | slot 0 to 7, or 255 for the effects of the attack itself, or 256 + bone | Signal 0 to 31; 2 ends an effect of kind 20 |
| 29 | 0 behind and 1 in front of the opponent, 2 and 3 the effect of vanishing | Distance (3 if left out), or seconds for value 3. Only in special attacks |
| 33 | | Sound of the character's own bank, in the intro too |

## Drawing

A material whose name ends in `twosided` is drawn from both sides, for capes and hair.

Not supported: own auras drawn by the program (`AuraCreator`), stages from the PS3 game, `Thumbnails`, `Textures`, `vertex_streams` and `water_region.txt` of stages.
