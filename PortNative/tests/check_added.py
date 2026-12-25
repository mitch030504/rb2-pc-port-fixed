#!/usr/bin/env python3
"""check_added.py CHECK_ADDED: the characters that mods add get numbers from 101, rows in the game's tables, and files."""
import base64, json, pathlib, re, shutil, struct, subprocess, sys, tempfile, zlib

MOD = {"schema_version": 4, "id": 304, "name": "Mixed Fighter", "extends": "rb2:characters/007", "forms": [
    {"id": 304, "name": "Base", "model": "rb2:characters/012", "audio": {"voice": "local:voice", "voice_layout": "rb2:voices/012"}}, {"id": 306, "name": "Second Form", "model": "rb2:characters/005", "attacks": "rb2:attacks/012"}]}
MOD["forms"][1].update(ui={"character_select": "local:pics"}, presentation_id=77, select_tab="RB1", costume_shaders={"1": "rb2", "2": "rb1_sz"})
MOD["forms"][0]["transformer"] = {"branches": [{"destination_id": 306, "ki_cost": 30, "animation": 0, "state": 0, "start_voice": False, "arrival_face": False}],
    "fusion": {"trigger_partner_id": 306, "visual_partner_id": 306, "branches": [{"destination_id": 17, "ki_cost": 0, "animation": 0}]}}
MOD["forms"][0].update(power_battle={"default": 17}, selection_rules={"category_mask": 5}, presets=[{"name": "P", "items": [3, *[None] * 8, 377], "skills": [2, 6, 3, 7, 9]}] * 4)
MOD["forms"][1]["transformer"] = {"branches": [{"destination_id": 304, "ki_cost": 0, "animation": 0, "state": 7}],
    "fusion": {"trigger_partner_id": 999, "visual_partner_id": 999, "branches": [{"destination_id": 17, "ki_cost": 0, "animation": 0}]}}  # not installed
# A changed base game character with a form more: its own rows get the mod's values, the new form is added.
EDIT = {"schema_version": 4, "id": 5, "name": "Changed", "extends": "rb2:characters/005", "parameters": "local:p.json", "forms": [{"id": 5, "name": "Base", "model": "rb2:characters/005", "power_battle": {"default": 4}}, {"id": 310, "name": "New Form", "model": "rb2:characters/011", "parameters": "local:bad.json"}]}
TOML = 'schema_version = 1\nid = "own.{id}"\nname = "x"\nkind = "override"\n[character]\nname = "c"\nrequested_id = {id}\n'
PARAMETERS = {"schema_version": 1, "source_id": 5, "fields": {"health": 0x01020304, "height": 1.5, "voice_profile": 9}, "patches": [{"offset": 146, "bytes": [1, 2]}]}
WANT = {
    r"battle\character\model\chara_101_1p_model_m.pak": r"battle\character\model\chara_012_1p_model_m.pak|",
    r"battle\character\model\chara_102_1p_model_m.pak": r"battle\character\model\chara_005_1p_model_m.pak|",
    r"battle\character\common\chara_102_common_m.pak": r"battle\character\common\chara_007_common_m.pak|",
    r"battle\character\model\chara_012_1p_model_m.pak": "|",  # the base game's own
    r"sound\US\character\cv_101502_us.adx": r"sound\US\character\cv_012502_us.adx|Krillin_0_502_US.adx",
    r"sound\US\character\cv_101503_us.adx": r"sound\US\character\cv_012503_us.adx|",
    r"battle\character\screen\character_face_101_v.pak": "|character_face_304_#_v.pak",
    r"battle\character\screen\character_face_101_m.pak": r"battle\character\screen\character_face_012_m.pak|",
    r"progress\versus_chara\versus_chara_102_v.pak": "|versus_chara_306_#_v.pak",
    r"progress\chara_up_chips\chara_up_chips_l_101_v.pak": r"progress\chara_up_chips\chara_up_chips_l_012_v.pak|",  # its picture was broken
    r"sound\US\bgm\BTL_101_us.adx": "|",  # a number, but not of a character
}
def png(width, height, rows, bits=8):  # with 16 bits each pixel is written as the difference to the one at its left
    part = lambda kind, data: struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))
    return b"\x89PNG\r\n\x1a\n" + part(b"IHDR", struct.pack(">IIBBBBB", width, height, bits, 6, 0, 0, 0)) + part(b"IDAT", zlib.compress(b"".join((b"\1" + bytes((b - a) % 256 for a, b in zip(bytes(8) + row, row)) if bits == 16 else b"\0" + row) for row in rows))) + part(b"IEND", b"")
with tempfile.TemporaryDirectory() as temp:
    folder = pathlib.Path(temp, "Characters/304_mixed_0")
    (folder / "voice").mkdir(parents=True)
    (folder / "voice/Krillin_0_502_US.adx").write_bytes(b"\x80\0")
    (folder / "character.json").write_text(json.dumps(MOD))
    texts = folder / "CharacterSelect/SuperAttacks"
    texts.mkdir(parents=True)
    # for one form, for all forms, one that the form's own replaces, another character's, broken text, nothing
    for name, text in (("30402", b"\xef\xbb\xbfHi \xc3\xa9\r\nmore"), ("0003", b"All"), ("0002", b"no"), ("30502", b"no"), ("0004", b"\xff\xfe"), ("0005", b"")):
        (texts / f"Skill_{name}_US.txt").write_bytes(text)
    # Names that win over those in character.json, for a form that is added and for one of the game's.
    for name, text in (("Characters/304_mixed_0/Forms/306_second/CharacterSelect/Names/FormName_077_US.txt", "Third Form"), ("Characters/005_changed_0/CharacterSelect/Names/FormName_005_US.txt", "New")):
        pathlib.Path(temp, name).parent.mkdir(parents=True)
        pathlib.Path(temp, name).write_text(text)
    # A form's own folder of pictures: any number, in any folder there.
    (folder / "pics/deep").mkdir(parents=True)
    (folder / "pics/deep/chara_up_chips_r_012__tx2d_4.png").write_bytes(b"\x89PNG")
    # Files for one form, and for all of them where the form has none. The second form's cancels are too short.
    form = folder / "Forms/306_second"
    form.mkdir(parents=True, exist_ok=True)
    (folder / "sounds.json").write_text(json.dumps({"transformation_sound": 4, "clips": {"12": 40}, "interactions": {"intro": [[1, 20, 2], [306, 21], [555, 1]], "victory": [[310, 30]]}}))
    (form / "sounds.json").write_text(json.dumps({"transformation_sounds": [-1, 11]}))
    (folder / "studio_resources.json").write_text('{"attack_source": 18}')
    (folder / "transformation.json").write_text('{"whole_loop": true}')
    (folder / "cancels.json").write_text(json.dumps({"cancel": [258, *[0] * 30, 7]}))
    (form / "cancels.json").write_text(json.dumps({"cancel": [1]}))
    # Rows of the fight's tables: changed ones, one behind the game's, whole tables; then what the game could not read.
    animation = struct.pack(">IIIf8I", 0, 48, 5, 30, 1, 52, 0, 0, 0, 0, 0, 0) + b"abc\0" + struct.pack(">12I", 48, 0, 1, 0, 0, 100, 0, 0, 104, 0, 0, 0) + bytes(20)
    for name, data in {"Resident/item_lv/2.json": {"schema_version": 1, "fields": {"negative_limit": -2, "scale_1": 1.5, "curve_id": -1}}, "attack_pursuit.json": {"schema_version": 1, "source_id": 25, "patches": [{"offset": 127, "bytes": [3]}]}, "Forms/306_Second/move_list.json": {"schema_version": 1, "fields": {"attack_01_name_id": 291}},
                       "loadout.json": {"schema_version": 1, "source_id": 3, "fields": {"blast_push": 11}}, "resident_skill.json": {"schema_version": 1, "patches": [{"offset": 91, "bytes": [6]}]}, "Forms/306_Second/loadout.bin": bytes(55),
                       "Resident/skill_attack/80.json": {"schema_version": 1, "source_id": 7, "patches": [{"offset": 1, "bytes": [9]}]},
                       "Resident/animation_special/5.bin": bytes(16), "Resident/transform_in.bin": animation, "Resident/common_character.json": {"schema_version": 1, "fields": {"threshold_821D5348_u8_11c": 50}},
                       "Resident/transform_out.bin": animation[:-8], "Resident/common_blast.bin": bytes(28096), "Resident/skill_attack/128.bin": bytes(120), "Resident/item_status/385.bin": bytes(72), "Resident/part_animation/188.bin": bytes(156),
                       "Resident/blur/x.bin": bytes(28), "Resident/blur/1.bin": bytes(27), "Resident/blur/2.txt": b"", "Resident/skill/1.bin": bytes(92), "Resident/blur.bin": bytes(1400), "Resident/part_move/90.json": {"schema_version": 1},
                       "Resident/item_lv/3.json": {"schema_version": 1, "fields": {"positive_limit": 40000}}, "Resident/transform_loop/0.bin": bytes(64), "Forms/306_Second/Resident/animation_special/5.bin": bytes([1] * 16)}.items():
        (folder / name).parent.mkdir(parents=True, exist_ok=True)
        (folder / name).write_bytes(data if isinstance(data, bytes) else json.dumps(data).encode())
    # Pictures, stored in tiles of 32 x 32, so the 65th pixel is still at the left: red over half clear blue, 2 x 2. One of the form, one for the game's name of the picture, one that is broken.
    (form / "CharacterSelect/versus_chara_306.png").write_bytes(png(2, 2, [bytes([255, 0, 0, 255] * 2), bytes([0, 0, 255, 128] * 2)]))
    (folder / "CharacterSelect/sc_chara_304.png").write_bytes(png(2, 2, [bytes([1, 77, 2, 77, 3, 77, 255, 77, 9, 0, 9, 0, 9, 0, 255, 0])] * 2, 16))
    (folder / "CharacterSelect/chara_up_chips_l_304.png").write_bytes(b"\x89PNG")
    (form / "CharacterSelect/sc_chara_306.jpg").write_bytes(base64.b64decode("/9j/4AAQSkZJRgABAQAAAQABAAD/2wBDAA0JCgsKCA0LCgsODg0PEyAVExISEyccHhcgLikxMC4pLSwzOko+MzZGNywtQFdBRkxOUlNSMj5aYVpQYEpRUk//wAALCAAIAAgBAREA/8QAFAABAAAAAAAAAAAAAAAAAAAABP/EABQQAQAAAAAAAAAAAAAAAAAAAAD/2gAIAQEAAD8AY//Z"))  # 8 x 8, all of one grey
    other = pathlib.Path(temp, "Characters/005_changed_0")
    other.mkdir(exist_ok=True)
    (other / "character.json").write_text(json.dumps(EDIT))
    (other / "mod.toml").write_text(TOML.format(id=5))
    bare = pathlib.Path(temp, "Characters/009_bare_0")
    bare.mkdir()
    (bare / "mod.toml").write_text(TOML.format(id=9) + 'parameter_record = "row.bin"\n')
    (bare / "row.bin").write_bytes(bytes([9] * 147 + [77]))
    (other / "p.json").write_text(json.dumps(PARAMETERS))
    (other / "bad.json").write_text('{"schema_version": 1, "patches": [{"offset": 147, "bytes": [1, 2]}]}')
    # Songs: two that work, a wave file, three channels, an encrypted one.
    adx = lambda channels=2, encrypted=0: bytes([0x80, 0, 7, 0xFC, 3, 18, 4, channels, *[0] * 10, 4, encrypted])
    for name, data in {"Music/b.adx": adx(), "Cache/Rb2Mods/x/Music/A.ADX": adx(1), "Music/wave.adx": b"RIFF" + b"\0" * 20, "Music/three.adx": adx(3), "Music/locked.adx": adx(2, 8), "Music/note.txt": b"x"}.items():
        path = pathlib.Path(temp, name)
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(data)
    # Auras: one that works, a word for a number, a shape that does not exist.
    auras = pathlib.Path(temp, "AuraCreator")
    auras.mkdir()
    for name, look in {"red": {"Name": "Red", "Shape": "Spikes", "Heart": "Flame", "Edge": [1, 0.2, 0], "Tips": 0.5, "RagingSize": 2, "Unknown": "x", "InnerBody": {"X": 1, "Y": 0, "Z": 0.25}, "OuterGlowOwn": True}, "word": {"Speed": "fast"}, "shape": {"Shape": "Round"}}.items():
        (auras / f"{name}.json").write_text(json.dumps({"characters": [304, 5], "look": look}))
    # A way for the camera of the planet: from (0, 0, 10) to (4, 0, 10) in 100 ticks, with a quarter of a turn, seen 1 and then 0.5 radians wide.
    def space_path():
        out = bytearray(40 + 2 * 48 + 16)
        def add(data):
            out.extend(bytes(-len(out) % 16)); out.extend(data)
            return len(out) - len(data)
        half = 1048575 // 2 + 1  # 0, of the numbers from -0.7 to 0.7
        turn = lambda y: struct.pack(">Q", 3 << 60 | half << 40 | y << 20 | half)
        bones = [(b"UTILITY", [(0, (1, 2, 3))], [(0, half)]), (b"|camera1", [(0, (0, 0, 10)), (100, (4, 0, 10))], [(0, half), (100, 1048575)])]
        for i, (name, places, turns) in enumerate(bones):
            at = [add(name + b"\0"), 3, len(places), len(turns), 0, add(b"".join(struct.pack(">f", t) for t, _ in places)), add(b"".join(struct.pack(">f", t) for t, _ in turns)), 0,
                  add(b"".join(struct.pack(">4f", *p, 1) for _, p in places)), add(b"".join(turn(y) for _, y in turns)), 0, 0]
            struct.pack_into(">12I", out, 40 + i * 48, *at)
        struct.pack_into(">4I", out, 136, add(b"|camera1\0"), 2, add(struct.pack(">2f", 0, 100)), add(struct.pack(">2f", 1, .5)))
        struct.pack_into(">3If5I", out, 0, 0, 0, 5, 100, 2, 40, 0, 0, 1)
        struct.pack_into(">I", out, 36, 136)
        return bytes(out)
    # Looks of the rain and the planet: a file at half the rate of the game, and in a later mod one line that is wrong, so its whole file counts for nothing.
    wave = struct.pack("<4sI4s4sIHHIIHH4sI", b"RIFF", 0, b"WAVE", b"fmt ", 16, 1, 1, 24000, 48000, 2, 16, b"data", 8) + struct.pack("<4h", 0, 16384, 0, -16384)
    for name, data in {"Features/raging_rain/raging_rain.ini": b"\xef\xbb\xbfspeed = 30\r\nwind=-1, 2\r\nunknown = x\r\nmiddle = 0.5, 100, 0.03, 2\r\n", "Features/raging_rain/rain.wav": wave,
                       "Features/planet_destruction/planet_destruction.ini": b"hp_percent = 30\nimpact_tint = 0:10=0.5,0.8,1.0 34:5=0,0,0\nfreeze_at = 50\nexplosion_skills = 0:10@47, 51:9\noff_skills =\nown_beam = 5:9\nut_beam_colors = 34:5=10, 0:3\neffect_sizes = 19:6=0 0:10=1.5\nroll_sign = -3\nscale = 0.5\nrush = beam\n[beam]\nhp_percent = 1\nsounds = one.wav@30x0.5\nplanet_radius = 24\n[explosion]\nfreeze_at = 62\nimpact_color = 1,0.5,0.15\nut_blast_size = 2\nplanet_offset = 20\n",
                       "Features/planet_destruction/one.wav": wave, "Features/planet_destruction/impact_space_beam.spa": space_path(), "Cache/Rb2Mods/x/Features/planet_destruction/impact_space_beam.spa": space_path()[:-6],
                       "Cache/Rb2Mods/x/Features/planet_destruction/planet_destruction.ini": b"[beam]\nsounds = ../../../../../out.wav\n", "Cache/Rb2Mods/x/Features/planet_destruction/space_atlas.png": b"no picture",
                       "Cache/Rb2Mods/x/Features/raging_rain/raging_rain.ini": b"speed = 50\ncolor = 1, 2\n", "Cache/Rb2Mods/x/Features/raging_rain/rain.wav": b"RIFF"}.items():
        path = pathlib.Path(temp, name)
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(data)
    # Items for Ultimate Customize: a package that works, where one row is taken by an item that is gone, and three where one mistake makes all of it count for nothing.
    def ultimate(folder, items, rules=None):
        files = {"Categories/a": {"category.json": {"schema_version": 1, "id": 10, "key": "t:cat", "menu": "etc"}, "Name_US.txt": "Powers", "Description_US.txt": "Strong"}, "Categories/b": {"category.json": {"schema_version": 1, "id": 6, "key": "t:accessory"}, "Name_US.txt": "Things"}}
        for n, item in enumerate(items): files[f"Items/{n}"] = {"item.json": {"schema_version": 1, "category": "t:cat", "cost": 1, **item}, "Name_US.txt": f"Item {n}\r\n", "Description_US.txt": "What it does"}
        if not folder: files |= {"RetailText/007": {"Name_US.txt": "Seven"}, "Presentation/Original/custom_skill_l": {"Title_Base.PNG": "", "other.txt": ""}, "Presentation/Original/another": {"a.png": ""}}
        if folder.endswith("d"): files["RetailText/378"] = {"Name_US.txt": "None"}
        if rules: files["Characters/x"] = {"rules.json": {"schema_version": 1, **rules}}
        for name, parts in files.items():
            pathlib.Path(temp, folder, "UltimateCustomize", name).mkdir(parents=True)
            for part, data in parts.items(): pathlib.Path(temp, folder, "UltimateCustomize", name, part).write_text(data if isinstance(data, str) else json.dumps(data))
    boost, none = {"type": "attribute_boost", "melee": 10, "power": -5, "defense": 60}, [0] * 12
    ultimate("", [{"key": "t:late", "id": 384, "order": 2, "show_cost": False, "exclusive_groups": ["g"], "effects": [boost]},
                  {"key": "t:early", "id": 385, "order": 1, "cost": -3, "exclusive_groups": ["g"], "conflicts_with": ["retail:007"], "display_values": [1, 2, 3, 4],
                   "effects": [{"type": "raw_battle_aggregate", "score_components": [9, 9, 9, 9], "masks": [255] + none[1:]}, {"type": "raw_status_operation", "operation": 1, "group": 3, "condition": 65535, "stats": [{"index": 56, "amount": -7}, {"index": -1, "amount": 1}], "masks": none}]},
                  {"key": "retail:364", "id": 364, "category": "t:accessory", "activate_hidden": True, "effects": []}, {"key": "t:unseen", "id": 386, "visible": False, "effects": [boost]}],
             {"identity": "retail:005", "base_point_limit": 9, "allowed_items": ["t:early"], "blocked_items": ["retail:001"]})
    ultimate("Cache/Rb2Mods/a", [{"key": "a:aura", "id": 390, "effects": [{"type": "aura_override", "selector": 0, "resource_key": "x", "exclusive_group": "x"}]}])
    ultimate("Cache/Rb2Mods/b", [{"key": "b:fine", "id": 391, "effects": [boost]}, {"key": "b:reserved", "id": 380, "effects": [boost]}])
    ultimate("Cache/Rb2Mods/c", [{"key": "t:late", "id": 392, "effects": [boost]}])
    ultimate("Cache/Rb2Mods/d", [])
    pathlib.Path(temp, "rows.txt").write_text("365 gone:item\n367 t:late\n5 not:free\nx\n")
    # Stages: one in Modloader/Maps, one of a .rb2mod, and three that cannot be used.
    small = b"STPK" + struct.pack(">III", 1, 1, 16) + struct.pack(">IIII", 64, 40, 0, 0) + b"map_03.spr".ljust(32, b"\0") + b"x" * 40
    # Props: two that work, one in a character's folder; then the same number again, a file missing, not a packed file, a number out of range.
    for folder, files in {"Props/108_sword": "siv", "Props/200_half": "si", "Props/99_low": "siv", "Characters/005_changed_0/Props/110_staff": "siv", "Cache/Rb2Mods/x/Props/108_again": "siv", "Props/201_text": "sivx"}.items():
        folder = pathlib.Path(temp, folder)
        folder.mkdir(parents=True)
        for letter in files: (folder / f"thing_{letter if letter != 'x' else 's'}.zpak").write_bytes(b"text" if letter == "x" else small)
    for maps, rows in {"Maps": ["0\t3\tnight\tNight Plains\tnative", "1\t14\tnight\tToo High\tnative", "2\t3\t../Maps/none\tNo Folder\tnative", "3\t3\tempty\tNo Files\tnative"], "Cache/Rb2Mods/x/Maps": ["0\t3\tnight\tFrom a Package\tnative", "1\t7\tnight\tWrong Base\tnative", "2\t3\tlarge\tToo Large\tnative"]}.items():
        for name in ("map_03.zpak", "map_03_i.zpak", "map_03_v.pak", "map_03_2p.zpak"):
            path = pathlib.Path(temp, maps, "night", name)
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(small)
        pathlib.Path(temp, maps, "empty").mkdir()
        shutil.copytree(pathlib.Path(temp, maps, "night"), pathlib.Path(temp, maps, "large"))
        pathlib.Path(temp, maps, "large/map_03_i.zpak").write_bytes(b"STPZ" + bytes(12) + b"SCD0" + struct.pack(">I", 0x4000001) + bytes(8))
        pathlib.Path(temp, maps, "maps.tsv").write_text("slot_id\tbase_stage_id\tdirectory\tdisplay_name\timport_mode\r\n" + "\r\n".join(rows) + "\r\n")
    (pathlib.Path(temp, "Maps/Thumbnails")).mkdir()
    (pathlib.Path(temp, "Maps/Thumbnails/map_000.png")).write_bytes(b"x")
    done = subprocess.run([sys.argv[1], temp, *WANT], capture_output=True, text=True)
    done.stdout = re.sub(r"(_30[46]_)\d+(_v\.pak)", r"\1#\2", done.stdout)  # from where the picture is
assert done.returncode == 0, done.stdout
lines = done.stdout.splitlines()
ignored = [line for line in lines if line.startswith("name_ignored")]
assert len(ignored) == 2, done.stdout
lines = [line for line in lines if line not in ignored]
props = [line for line in lines if line.startswith("prop")]
assert props[:2] == ["prop 108: thing_s.zpak thing_i.zpak thing_v.zpak", "prop 110: thing_s.zpak thing_i.zpak thing_v.zpak"], props
assert [line.split(":")[0] for line in sorted(props[2:])] == ["prop_ignored 108_again", "prop_ignored 200_half", "prop_ignored 201_text", "prop_ignored 99_low"], props
lines = [line for line in lines if line not in props]
songs = [line for line in lines if line.startswith("song")]
assert songs[:2] == ["song A.ADX", "song b.adx"], songs
assert sorted(songs[2:]) == ["song_ignored locked.adx: it is encrypted", "song_ignored three.adx: it has more than two channels", "song_ignored wave.adx: it is not an ADX sound"], songs
lines = [line for line in lines if line not in songs]
auras = [line for line in lines if line.startswith("aura")]
assert auras == ["aura Red for 2, first 304: shape 1, heart 1, edge 1 0.2 0, speed 2.5, tips 0.5, raging size 2, inside 0.25, glow 1, ki edge -1",
                 "aura_ignored shape.json: Shape Round is unknown", "aura_ignored word.json: Speed must be a number from 0 to 16"], auras
lines = [line for line in lines if line not in auras]
tables = [line for line in lines if line.startswith(("table ", "resident_ignored"))]
assert tables == ["table 2: 1024 of 960 bytes, 960=1 961=2 1023=7", "table 5: 288 of 288 bytes, 284=50", "table 19: 9720 of 9480 bytes, 9600=7 9601=9 9602=7 9603=7 9604=7 9605=7", "table 21: 352 of 352 bytes, 80=0 81=0 82=0 83=0 84=0 85=0",
                  "table 22: 3584 of 3328 bytes, 3328=200 3329=200 3330=200 3331=200 3332=200 3333=200", "table 23: 120 of 64 bytes, 7=48 11=5 12=65 13=240 19=1 23=52", "table 30: 1260 of 1260 bytes, 42=255 43=254 48=63 49=192 50=0 51=0"] + ["resident_ignored " + why for why in (
                  "it must have 28 bytes", "it must be .json or .bin", "its name must be the number of a row", "only single rows of this table can be changed", "it is not a table of attacks that the game can read",
                  "positive_limit is not a number that fits", "the game cannot use a row of this number", "the game cannot use a row of this number", "it needs source_id, the row that the rest comes from",
                  "the game has no table of this name that mods can change here", "the game cannot use a row of this number", "this table can only be replaced as a whole", "it is not an animation that the game can read",
                  "another file has this already")], tables
lines = [line for line in lines if line not in tables]
rows = [line for line in lines if line.startswith(("skill of", "move list", "pursuit of"))]
assert rows == ["skill of 101: 91=6", "skill of 102: 91=6", "pursuit of 101: 26", "pursuit of 102: 27", "move list of 102: c0000 1230001 c000d"], rows
lines = [line for line in lines if line not in rows]
features = [line for line in lines if line.startswith("feature")]
assert features == ["features: speed 30, wind -1 2, colour 0.75 0.82 0.92 0.35, sound 8: 0.25 0.5 0.25, health 30, tint 0:10 0.8, drops 1 100 0.03 2",
                    "feature planet: cut 50, impact 55 180, size 1, planet 2, colour 0.55, sounds 1", "feature planet: cut 62, impact 20 180, size 1, planet 1, colour 0.5, sounds 0",
                    "feature path: eye 2 0 10, forward 0.707 0.000 0.707, up 1.000, angle 0.75, from 1 2 3, other 0, scale 0.5, own 1, colour 5=10, blast 2, offset 11 20, particles 0 1.5, signs -1 1",
                    "feature explosion 0:10@47", "feature explosion 51:9@0", "feature sound at 30 x0.5, off 0, rush 1, sky 0",
                    "feature_ignored raging_rain.ini: color must be 4 number(s) from 0 to 1", "feature_ignored rain.wav: must be a wave file with 16 bits and one or two channels",
                    "feature_ignored planet_destruction.ini: sounds names a sound that is not in the folder", "feature_ignored impact_space_beam.spa: ends too early", features[-1]], features
assert features[-1].startswith("feature_ignored space_atlas.png"), features[-1]
lines = [line for line in lines if line not in features]
items = [line for line in lines if line.startswith("item")]
assert items == ['item text 7 "Seven" ""', 'item picture custom_skill_l/title_base', 'item list t:cat "Powers" "Strong" in Etc.', 'item 366 t:early "Item 1" in 5, cost -3, scores 1 2 3 4, mask ff, against 7 367; 1.3.-1 56-7', 'item 367 t:late "Item 0" in 5, cost 1 (hidden), scores 10 -5 60 0, mask 0, against 366; 0.0.-1 0+10 1+10 2+10 3+10 4+10; 0.0.-1 5-5 6-5 7-5 8-5; 0.28.15',
                 'item 364 retail:364 "Item 2" in 6, cost 1, scores 0 0 0 0, mask 0, against', "item rules 5: points 9, without 1 367 364",
                 "items_ignored a: Items/0: aura_override is not an effect that works", "items_ignored b: Items/1: item IDs 378..383 are reserved", "items_ignored c: t:late is there twice", "items_ignored d: RetailText/378: must be the number of an item from 0 to 377"], items
lines = [line for line in lines if line not in items]
stages = [line for line in lines if line.startswith("stage")]
assert stages == [f"stage Night Plains like 3, picture map_000.png, {len(small)} bytes: map_03.zpak map_03_i.zpak map_03_v.pak", f"stage From a Package like 3, picture , {len(small)} bytes: map_03.zpak map_03_i.zpak map_03_v.pak",
                  "stage_ignored Too High: base_stage_id must be 0 through 13", "stage_ignored No Folder: its folder is missing or not inside Maps",
                  "stage_ignored No Files: it needs map_NN, map_NN_i and map_NN_v (.zpak or .pak)", "stage_ignored Wrong Base: map_03.zpak has no map_07.spr, so it does not fit base_stage_id 7",
                  "stage_ignored Too Large: it is too large: the game has room for 56 MB of files larger than its own, and this has 65 MB"], stages
lines = [line for line in lines if line not in stages]
pictures = [line for line in lines if line.startswith("picture")]
assert pictures == ["picture 101 chara_up_chips_l_304.png", "picture 101 sc_chara_304.png 65536 bytes: ff010203 ff010203 ff090909", "picture 102 chara_up_chips_r_012__tx2d_4.png", "picture 102 versus_chara_306.png 262144 bytes: ffff0000 ffff0000 800000ff", "picture 102 sc_chara_306.jpg 65536 bytes: ff949494 ff949494 ff949494"], pictures
lines = [line for line in lines if line not in pictures]
extras = [line for line in lines if " extras: " in line or line.startswith("form_file_ignored")]
assert extras == ["form_file_ignored cancel must have 32 numbers",
                  "101 extras: sounds" + " 4" * 12 + ", intro 1 20 2, intro 102 21 1, victory 103 30 1, to 102 quiet 1001, clip 12 sound 40"
                  + ", preset 2 items 8 2000000" * 4 + ", rules 5, rushes of 18, loop 1, cancels 15 of 16: 258 7",
                  "102 extras: sounds -1 11, rushes of 18, loop 1, cancels 0"], extras
lines = [line for line in lines if line not in extras]
assert lines[:3] == ["101 from 7: Mixed Fighter/Base", "102 from 7: Mixed Fighter/Third Form RB1 shaders", "103 from 5: Changed/New Form"], lines[:3]
# Parameters: bytes that a mod changes in rows of the base game, then the start of the added rows.
assert lines[3:5] == ["5: 0=1 1=2 2=3 3=4 4=63 5=192 6=0 7=0 140=9 146=1 147=2", "9: 147=77"], lines[3:5]
assert lines[5:8] == ["7 " * 19] * 2 + ["5 " * 19], lines[5:8]
# Transformations. The first form: effect, partner, four forms to turn into, their ki, animations and states: on to the second, and back.
# Then the partner of a fusion by its first form (67: nobody), how that one looks, and into whom.
assert lines[8:10] == ["5:", "9:"], lines[8:10]
assert lines[10] == "101 0 100 102 100 100 100 30 0 0 0 0 0 0 0 0 8 8 8 101 102 17 ", lines[10]
assert lines[11] == "101 0 100 101 100 100 100 0 0 0 0 0 0 0 0 7 8 8 8 67 100 17 ", lines[11]
assert lines[13:18].count("parameters_ignored the bytes do not fit") == 1, lines[13:18]
# The menus' words: the five attacks behind the aura, and the cost in Power Battle. The first form has a loadout.json, but its own set wins.
assert lines[18:23] == ["5: 10=4", "9:", f"101: 0={0x03030303} 1=2 2=6 3=3 4=7 5=9 " + " ".join(f"{i}={0x03030303}" for i in range(6, 10)) + " 10=17 " + " ".join(f"{i}={0x03030303}" for i in range(11, 14)), "102:" + "".join(f" {i}={0x0C0C0C0C}" for i in range(1, 6)), "103:"], lines[18:23]
# The base game's names: the texts behind its 137. All forms of a character get it, a form that is not the first one only for itself.
names = [line for line in lines if line.startswith("name ")]
assert names == ["name 5+4 = 137 Changed", "name 5+8 = 138 New", "name 6+4 = 137 Changed", "name 9+4 = 139 c"], names
# The names of attacks: UTF-16 behind the game's 353.
names = [line for line in lines if " = text " in line]
assert names == ["101 attack 2 = text 353: feff 48 69 20 e9", "101 attack 3 = text 354: feff 41 6c 6c", "102 attack 2 = text 355: feff 6e 6f", "102 attack 3 = text 356: feff 41 6c 6c"], names
for path, have, want in zip(WANT, lines[-len(WANT):], WANT.values(), strict=True): assert have == want, (path, have)
print("added characters: as expected")
