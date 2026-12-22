# .xv2pack format

Worked out from the parser in `RB2Effects.dll`. All numbers are little-endian.

| Offset | Type | Meaning |
|---|---|---|
| 0 | 4 bytes | `XV2P` |
| 4 | i32 | Version, must be 1 |
| 8 | i32 | Entry count |
| 12 | 4 bytes | Not read by the parser |
| 16 | entries | One after another |

Each entry: u16 name length, UTF-8 name, i64 offset from the start of the file, i64 size.

- `script.json` is required; see below.
- `program/NAME.vs` counts as a program only if `program/NAME.ps` exists too.
- `texture/NAME` entries are read as DDS: BC1-BC7, common RGB and float formats, and DX10 headers.
  24-bit, luminance and alpha-only textures are expanded to BGRA8. At most 16 mip levels are read,
  and a file that ends early keeps the levels that fit.
- Program indexes follow the full entry names in ordinal order, not file order.

`Xv2Pack/` is an independent reader for the container and every file type below. `EffectRun.cs` plays the timing of `effect` items only; it draws nothing.

A damaged file inside a pack does not make `xv2fx_open` fail. The DLL opens the pack and lists the problem,
along with any missing files, in `xv2fx_last_error`.

Entry names ignore case.

# script.json

Plain JSON without comments, trailing commas or a byte order mark. Unknown keys are ignored. A wrong value type refuses the pack.

| Key | Meaning |
|---|---|
| `id2` | Required integer |
| `anchors` | Required list of `{"bit", "frame"}`, both required integers |
| `items` | Required list of things to play, see below |
| `skill`, `entry`, `followTarget`, `timeScale` | Text, integer (0), true/false (true), number (1; 0 or less also becomes 1) |
| `eepks`, `notes` | Lists of text |
| `skillEepk`, `charaEepk`, `skillBsa`, `commonBsa` | File names; anything that is not text is ignored |
| `commonEepks` | Object from a number, written as text, to a file name |
| `skeleton` | List of `[bone name, parent index]` |

An item needs `kind` (text), `bit` and `delay` (integers). The kinds are `effect`, `projectile`, `impact` and `function`.
`xv2fx_event(bit)` queues every item with that `bit`, to start `delay` frames later. Optional keys and their defaults:

- Integers: `frame` (-1), `index`, `effect`, `start`, `duration`, `flags` (0), `skip` and `stop` (0, never negative).
- Text: `eepk`, `bone`, `note`, `fromBone` (ignored when it is not text), and `bac`, one projectile entry of a `.bac` file as base64.
- Numbers: `param` (0), `size` and `speed` (1; 0 or less also becomes 1). True/false: `off`.
- Lists of three numbers: `position`, `move`, `turn`.

`effect` is the slot number in the `.eepk`, not the id stored with the effect.

# .eepk effect lists

Offsets inside a record are relative to the start of that record. A name offset of 0 means no name.

| Header offset | Type | Meaning |
|---|---|---|
| 0 | 4 bytes | `#EPK` |
| 8 | i32 | Version |
| 12, 14 | u16 | Container count, effect slot count |
| 16, 20 | i32 | Offset of the containers, offset of the effect table |

- Container, 48 bytes: u16 asset type at 16, u16 asset count at 30, i32 assets offset at 32,
  three i32 shared-file name offsets at 36.
- Asset, 12 bytes: u8 file count at 3, i32 offset at 8 to a table of i32 name offsets.
- Effect table: one i32 file offset per slot, 0 for an unused slot.
- Effect: u16 id at 0, u16 part count at 10, i32 parts offset at 12.
- Part, 100 bytes: u16 asset index at 0, u8 asset type at 2 (0 model, 1 particles, 2 trail, 3 light), i32 bone name offset at 96.
  The rest is listed under "How a part plays".
  The other fields are kept as raw bytes because their meaning is not confirmed.

The three shared files of a container are a texture bank, a material bank and a second texture bank, in that order.
They are looked up in the folder of the `.eepk`. An `.eepk` at the top level of a pack never finds its shared files,
because the DLL then looks for `/NAME`.

Names in `.eepk`, `.emb` and `.emm` files are ASCII. Other bytes become `?`.

## How a part plays

Read from the DLL and tested on every kind of part. Names are mine.

| Byte | Meaning |
| --- | --- |
| 3 | Placement: 0 stays where the effect started, 2 uses its bone (unless the bone is called `TRS`), 3 is for facing the camera |
| 4 | Turn of a model: 0 a quarter turn about Y, 1 along the character, 3 towards the camera, others as placed |
| 5 | When the script turns the effect off: 0 plays on, 1 stops, 2 finishes its loop: trails fade out, particles stop making new ones, models and lights just stop |
| 6 | Quarter turn used with byte 4 = 1: 0 about Y, 1 about X, others none |
| 28, 30 | u16 frames to wait, u16 animation slot |
| 32 | Bits: 1 follow the bone's position, 2 follow its turn, 0x20 aim at the next bone, 0x40 random turn |
| 36 | Bit 1: loop |
| 40 | Offset, three floats |
| 52 | Limits of the random turn: low and high for X, Y and Z, in radians |
| 76, 80 | Limits of the random scale |
| 92, 94 | u16 loop start and end. For a light, equal values mean the end of the animation. For a model, an end of 0 does |

- Aiming goes from `b_r_arm2` to `b_R_Hand`, `b_l_arm2` to `b_L_Hand`, `b_r_leg2` to `b_R_Foot` and `b_l_leg2` to `b_L_Foot`.
  Other bones aim at their first child in the script's `skeleton`.
- Random values come from .NET's `Random` with a seed made from the script item, so an effect looks the same every time.
- A model with no animation lasts 1000 frames.
- Trail and particle files are not loose files of the pack. They are entries of the `.emb` that is the first shared file of
  their container. An entry that cannot be read is skipped. The second shared file of trails is the `.emm`.

## How a trail plays

Offsets in the 176-byte trail record of an `.etr`:

| Offset | Meaning |
| --- | --- |
| 0, 32 | Bones of the two edges. Empty or `TRS` is the place where the effect started |
| 64, 76, 104 | Position, turn in radians and extra Z of the outline |
| 90 | u16 frames to wait |
| 93 | u8 tenths of a frame between points, 0 for one frame |
| 94 | i16 frames in which it grows. Negative never ends, 0 makes two points |
| 96 | Bits: 1 face the camera, 4 one colour, 0x200 no ageing while it grows, 0x10000 fully aged after that, 0x60000 points of an endless trail do not expire |
| 108 | u16 material slot. `TexScrl0U`, `0V`, `1U` and `1V` of that material move the texture |
| 160 | u16 life of a point in frames |

A trail has at most 512 points. Its path has per point the width (X + Y), a shift along the third axis (Z) and the place
along the trail (W).

## How particles play

The nodes of an `.emp` form a tree. Each living node counts its own age, and its animated values run from 0 to 1 over its life.
`ParticlePart.cs` has the rules. Offsets in a node:

| Offset | Meaning |
| --- | --- |
| 32 | u16 bits: 2 loop, 8 no spin, 0x1000 own width and height, 0x4000 second colour |
| 34 | u8 bits: 0x10 emit in order (emitters) or mirror at random (particles), 0x40 random axis |
| 35 | u8 facing of quads (sub types 0 and 1): 0 the camera, 1 the place of the part, else its own turn. On an upright plane 0 also stands it on its position |
| 38 | i16 most children of this node at a time, 0 for no limit |
| 40, 42 | u16 life and random extra |
| 44, 45 | u8 frames to wait and random extra |
| 46, 47 | u8 frames between bursts and random extra |
| 52 | u16 children per burst. The random extra at 54 has no effect |
| 64, 80 | Position and random extra |
| 96, 112 | Turn in degrees and random extra |

| 164 | Particles: distance to move away from the camera |
| 176 | Particles: u16 material slot |
| 288 | Particles: spin axis (sub types 2 and 4) |

Particles by sub type: 0 a quad, 1 an upright plane, 2 a quad with its own axis, 3 a cone, 4 a mesh, 5 a line. The DLL reads
meshes but never draws them. For a line, 290 is the u16 facing (2 is its own turn) and the bits at 34 choose the ribbon: 2 slanted
(upright with facing 1), else 1 or no bits at all flat, else a wall. For a cone, 272 and 274 are the frames it grows and the random
extra, 276 the step, 278 the last point and 280 is 1 to swap its sides.

Emitters by sub type: 0 a cone from one point, 1 a sphere, 2 the border of a shape, 3 its whole area. At 160 is the distance, at 168
the speed per second and at 176 the tilt in degrees, each followed by its random extra. For 2 and 3, 184 and 192 are the size,
200 the shape (0 circle, 1 rectangle) and 204 the step of ordered emission.

- An empty node or a particle makes its children when it ends. An emitter makes them while it lives.
- An empty node at the top of the file never plays, and the DLL then also skips the top nodes after it.
- A point exactly in the middle of an emitter has no direction to tilt in, so the DLL gives that particle an undefined place.
- Frame times of a texture's frame list are integers.

## How models play

`ModelPose.cs` has the rules.

- Curve parameters of a type 3 bank: 0 position, 1 turn in degrees, 2 size. The target is a bone of the bank's own skeleton, matched
  by name (case matters) to a bone of the model. The fourth component is not used.
- What has no curve comes from the bone's matrix in the bank. The bone then moves by the difference between the animation and that
  matrix, applied to its matrix in the model. A flat matrix cannot be undone, so there the animation replaces the bone's matrix.
- Parameters of a type 8 bank: 0 to 3 the colours `MatCol0` to `MatCol3`, 4 and 5 the offsets `TexScrl0` and `TexScrl1`. The
  target is the name of a material in the model's `.emm`.
- Without a curve the material's own value is used: `MatCol` or `MatCol0` for all components at once, or else `MatCol0R`, `MatCol0G`
  and so on. The default is white, except 0, 0, 1, 1 for `MatCol3`.
- When a loop starts again, the bones are one frame behind the materials.

## How projectiles play

A `projectile` item starts an entry of a `.bsa` file, through the 64-byte record in `bac` (`Projectile.cs`):

| Offset | Meaning |
| --- | --- |
| 8 | u16 skill id. Used with the kind at 44; it must be the script's `id2` unless the kind is 0 |
| 12 | i32 `.bsa` entry |
| 16 | u16 bone number, out of 25 |
| 18 | u8, 1 starts at the target instead of the character |
| 19 | u8 facing: 0 and 1 follow the bone until the first movement, as does 3. 1 and 3 face like the character, the others like the bone |
| 20, 32 | Position, and turn in radians |
| 44 | u8 kind of `.bsa`: 0 `commonBsa`; 3, 5, 6, 7 and 9 `skillBsa` |

- Each item starts only once per run, however often its event comes.
- An entry can start others when its life ends, when it hits, or when a `function` item has called a number (`param`). They start where
  it is and then move on their own, up to 16 deep. At most 100 effects fly along with projectiles.
- With `followTarget`, projectiles stay at the target and do not hit or run out.
- A projectile hits within 1.5 of the target or once it is past it, but only if an `impact` item asked for it. A script without an
  `impact` item hits 240 frames after its first projectile. A hit shows the impact effects of every flying entry at the target.

Kinds of `.eepk` in `.bsa` files: 0 `commonEepks` by skill id, 2 `charaEepk`, and 3, 5, 6, 7, 9 and 12 `skillEepk` if the skill id is `id2`.

## How things are drawn

`xv2fx_draw` makes a list of draw calls and `xv2fx_command` returns one of them. `Drawing.cs` has the rules, `TrailShape.cs` and
`ParticleShape.cs` make the triangles.

- Order: materials with `LowRez` after the others and `LowRezSmoke` last, then the group of the material, then depth.
- A piece of a model is one call, or two when its material has both `BackFace` and `TwoSidedRender`. The DLL moves the vertices
  itself, with at most 24 bones.
- Trails, lines and cones are one call each. Quads of one effect that come from the same node and the same glare setting are
  joined into one call.
- Constants stay as they are until something writes them again, also in the next frame. A piece without a second texture
  keeps the one of the piece before it.
- Texture -2 is the picture behind the effect and -3 its depth. Materials without a program or a first texture are not drawn.
- In the texture records of trails and particles, byte 1 is the texture number (255 none), 4 and 5 the filters for smaller
  and larger, 6 and 7 what happens outside the texture for U and V.

One difference on purpose: a trail with a path whose points all have the same place along it makes the DLL fail with
`IndexOutOfRangeException`, and then nothing of the run is drawn in that frame. Here only that trail is left out.

The DLL also reads environment variables that look meant for its developer: `XV2_DRAW_DUMP`, `XV2_FX_ONLY`, `XV2_FX_PIECES`,
`XV2_GAME_PART`, `XV2_NO_CAMERA_FADE` and `XV2_NO_REFRACT`. They are not rebuilt.

# .emb texture banks

| Header offset | Type | Meaning |
|---|---|---|
| 0 | 4 bytes | `#EMB` |
| 12 | i32 | Entry count |
| 24 | i32 | Offset of the entries |
| 28 | i32 | Offset of the name table, or 0 |

- Entry, 8 bytes: i32 data offset relative to the entry, i32 size.
- Name table: one i32 file offset per entry. A missing or blank name becomes `NULL`.
  Without a name table the entries are called `DATA0.dds`, `DATA1.dds` and so on.
- A file under 32 bytes counts as an empty bank.
- `#EMZ` is a deflated bank: i32 size at 8, i32 offset of the raw deflate data at 12.

# .emm material banks

- Header: `#EMM`, then the i32 offset of the material table at 12.
- Table: i32 count, then one i32 offset per material, relative to the table. 0 is an unused slot.
- Material: 32-byte name, 32-byte shader name, u16 parameter count at 64, parameters from 68.
- Parameter, 40 bytes: 32-byte name, i32 type at 32, value at 36. The value is a float for types 0 and 0x20002,
  otherwise an integer. A repeated name replaces the earlier value.
- Material names ignore case. A repeated name replaces the earlier material.
- A file without the `#EMM` mark counts as an empty bank, and materials cut off by the end of the file are skipped.

# .ema animation banks

Offsets inside an animation are relative to its start. The DLL does not check the `#EMA` mark. Names are UTF-8.

| Header offset | Type | Meaning |
|---|---|---|
| 8 | i32 | Version |
| 12 | i32 | Skeleton offset, or 0 |
| 16 | u16 | Animation slot count |
| 18 | u16 | Type. A model keeps one bank of type 8 and one of type 3 |
| 32 | i32 each | Animation offsets, 0 for an unused slot |

- Animation: u16 curve slot count at 2, i32 value count at 4, u16 value precision at 10 (1 is half float, 0 and 2 are
  float), i32 name offset at 12, i32 values offset at 16, i32 curve offsets from 20. The name starts 11 bytes after its offset.
- Curve: u16 target bone at 0, u8 parameter at 2, u8 flags at 3, u16 key count at 4, u16 index offset at 6, key times from 8.
  The low two flag bits are the component. Times are u16 with flag 0x20, otherwise u8.
- Value index, one per key: with flag 0x40 it is a u32 with the blend type in the top byte, otherwise a u16 with the blend
  type in the top two bits. Blend 0x40 adds one tangent and 0x80 adds two, stored after the value.
- For u16 indexes the DLL looks up tangents with only the low byte of the index plus one, so an index of 255 or more gets
  the wrong tangent. The reader does the same.
- Two curves with the same bone, parameter and component: the later one replaces the earlier one.

# Skeleton block

Used by `.ema` animations and `.emo` models. Offsets are relative to the block.

- Header: u16 bone count at 0, u16 at 2 that must be 0, i32 IK chain count at 4, i32 offsets of the bones at 8, the name
  table at 12, a second matrix per bone at 28 (optional) and the IK chains at 32.
- Bone, 80 bytes: six u16 links, i32, then a 4x4 float matrix at 16. The first link is the parent (i16, -1 for none) and
  the fourth is the mesh number in a model. The matrix is relative to the parent.
- IK chain: u16 type (1), u16 size of the record, u8 kind, u8 bone count minus one, u16 bone numbers, padding to a
  multiple of 4 in the file, one float weight per bone.

# .emo models

- Header: `#EMO`, i32 version at 8, i32 offsets of the part list at 12 and the skeleton at 16.
- Part list: u16 part count, i32 offset at 4 of a table of name offsets, i32 part offsets from 8. All relative to the list.
- Part: i32 mesh set count, then i32 offsets relative to the part. A bone whose fourth link is this part's number
  attaches to it, and the part takes the bone's name.
- Mesh set: `#EMG`, u16 at 4, u16 mesh count at 6, i32 mesh offsets from 8 relative to the set.
- Mesh, offsets relative to the mesh:

| Offset | Type | Meaning |
|---|---|---|
| 0 | i32 | Vertex flags |
| 4, 12 | i32 | Texture list count, offset of the table of texture list offsets |
| 16, 18, 20 | u16, u16, i32 | Vertex count, vertex size, vertices offset |
| 26, 28 | u16, i32 | Piece count, offset of the table of piece offsets |

- Texture list: i32 count, then 12 bytes per texture.
- Piece: four floats, u16 texture list at 16, u16 index count at 18, u16 bone count at 20, 32-byte material name at 22,
  indices from 54, then bone numbers. Pieces with the same material and texture list form one group.
- Vertex, in this order: position (flag 1, 3 floats), normal (2), UV (4), second UV (8), tangent (0x80), colour (0x40,
  4 bytes), then 4 bone numbers and 3 weights (0x200). The fourth weight is 1 minus the others. With flag 0x8000 everything
  but the position is half float, and 3-value vectors are padded to 8 bytes. The size must match the flags.

# .bsa skill timelines

- Header: `#BSA`, u16 entry slot count at 18, i32 offset at 20 of a table with one i32 file offset per slot, 0 for unused.
- Entry, 52-byte head: u16 counts of impact effects at 4 and expiry records at 6, their u16 offsets at 8 and 12, u16 life in
  frames at 22, i16 next entry at the end of its life at 26 and on impact at 30 (or -1), u16 item block count at 34 and u16 offset at 36. Offsets are relative to the entry.
- Impact effect, 24 bytes: u16 kind of `.eepk`, u16 skill id, u16 effect id. An expiry record is 8 bytes.
- Item block, 16 bytes: u16 type at 0, i16 count at 6, i32 offset of the times at 8 (u16 start, u16 end each) and of the
  data at 12, relative to the block. Data sizes per type are in `SkillTimeline.cs`; other types are skipped.
- Type 0 starts another entry: i16 entry at 4, function number (float) at 8.
- Type 1 moves: i32 flags at 0 (2 not used, 0x200000 along the character's axes), speed per second at 4 and acceleration at 20, both in
  the order forward, right, up.
- Type 6 is an effect: u16 kind, skill id and effect id, u16 at 8 (1 stops that effect), position at 12.

# .emp particles

| Header offset | Type | Meaning |
|---|---|---|
| 0 | 4 bytes | `#EMP` |
| 8 | u16 | Version. 0x9300 has wider texture records |
| 12, 14 | i16 | Node count, texture count |
| 16, 20 | i32 | Offsets of the first node and the textures |

- Node, 160-byte head: 32-byte name, sub type at 36, type at 37 (0 empty, 1 emitter, 2 emission), u16 curve count at 138 and
  offset at 140 (from 136), u16 modifier count at 144 and offset at 148, next sibling at 152, first child at 156.
  Type data follows; its size depends on the sub type.
- Fixed values sit in the node. Parameter 0 is at 64 and parameter 1 at 96, three floats each. The other parameters depend
  on the node type; `ParticleFile.AddValues` has the full list.
- Texture, 28 bytes (36 in version 0x9300): i16 type at 10 (0 fixed, 1 scrolling, 2 frame list), then its values from 12.
- Curve, 16 bytes: u8 parameter, u8 component (low 4 bits) and interpolation (high 4 bits), u8 loop, u8, f32 default, u16 length,
  u16 key count, i32 key offset. Keys are u16 times, padding to 4 bytes, then f32 values.
- Modifier, 8 bytes: u8 kind, u8, u16 curve count, i32 curve offset.

The DLL merges the curves of one value into a single table with one row per key time. `AnimatedValue.cs` has the rules.
It refuses a file when a looping curve has a single key that already sits on the last frame of that table, and so does the reader.

# .etr trails

- Header: `#ETR`, i32 version at 8, i16 trail count at 12, i16 texture count at 14, i32 offsets of the trails and textures at 16.
- Trail, 176 bytes: 32-byte name, 32-byte bone name, position and rotation (three floats each) at 64, colour and alpha at 120,
  second colour and alpha at 136, width at 152. Counts and offsets are in `TrailFile.cs`.
- Points, 16 bytes each, are followed by the outline across the trail, 8 bytes per point. An outline that goes past 1 is scaled
  down to fit and the width is scaled up by the same amount.
- Curves do not loop. Their times and values have separate offsets. Textures are the 28-byte `.emp` kind.

# Checking the readers

`compare.sh PATH/RB2Effects.dll` generates good and damaged samples of every format above, reads them with these readers
and with the DLL's own parsers under Wine, and compares every value it prints. The samples are generated, so real game
files may still use something they do not cover.

`EffectRun` is compared after every step: the text of `xv2fx_run_info`, and for every playing part its state and place,
read from the DLL's memory: colours of lights, bones and materials of models, points of trails, place, size, colour and texture frame of particles, and
projectiles. In a few lines a value differs by one in the last printed digit; `compare.sh` counts those.

The `draw_` samples also call `xv2fx_draw` every tenth step and compare every field of every command: programs, textures,
samplers, all constants, vertices, indices and state. They compare what is sent to the graphics card, not pictures.

`check_library.sh` builds the library in `Library/` and calls it through its C interface. What it reports and draws must equal
the output that `compare.sh` checks.

Most rules were also broken on purpose to see that the comparison notices. It did not notice these, so they rest on reading the
DLL only: movements of a projectile that start in the middle of a step, a projectile that stops effects of its parents, a
target closer than 0.0001 to the start, what happens to a trail that points at the camera, the scale of freely turning
particles, and lines or cones without length or with infinite values.

The texts of `xv2fx_last_error` have the same form as those of the DLL but not the same words.
