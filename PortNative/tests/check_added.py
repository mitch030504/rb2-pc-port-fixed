#!/usr/bin/env python3
"""check_added.py CHECK_ADDED: the characters that mods add get numbers from 101, rows in the game's tables, and files."""
import json, pathlib, subprocess, sys, tempfile

MOD = {"schema_version": 4, "id": 304, "name": "Mixed Fighter", "extends": "rb2:characters/007", "forms": [
    {"id": 304, "name": "Base", "model": "rb2:characters/012", "audio": {"voice": "local:voice", "voice_layout": "rb2:voices/012"}}, {"id": 306, "name": "Second Form", "model": "rb2:characters/005"}]}
MOD["forms"][0]["transformer"] = {"branches": [{"destination_id": 306, "ki_cost": 30, "animation": 0, "state": 0, "start_voice": False, "arrival_face": False}]}
MOD["forms"][0].update(power_battle={"default": 17}, presets=[{"name": "P", "items": [None] * 10, "skills": [2, 6, 3, 7, 9]}] * 4)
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
    r"sound\US\bgm\BTL_101_us.adx": "|",  # a number, but not of a character
}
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
    # Files for one form, and for all of them where the form has none. The second form's cancels are too short.
    form = folder / "Forms/306_second"
    form.mkdir(parents=True)
    (folder / "sounds.json").write_text(json.dumps({"transformation_sound": 4, "interactions": {"intro": [[1, 20, 2], [306, 21], [555, 1]], "victory": [[310, 30]]}}))
    (form / "sounds.json").write_text(json.dumps({"transformation_sounds": [-1, 11]}))
    (folder / "transformation.json").write_text('{"whole_loop": true}')
    (folder / "cancels.json").write_text(json.dumps({"cancel": [258, *[0] * 30, 7]}))
    (form / "cancels.json").write_text(json.dumps({"cancel": [1]}))
    other = pathlib.Path(temp, "Characters/005_changed_0")
    other.mkdir()
    (other / "character.json").write_text(json.dumps(EDIT))
    (other / "mod.toml").write_text(TOML.format(id=5))
    bare = pathlib.Path(temp, "Characters/009_bare_0")
    bare.mkdir()
    (bare / "mod.toml").write_text(TOML.format(id=9) + 'parameter_record = "row.bin"\n')
    (bare / "row.bin").write_bytes(bytes([9] * 147 + [77]))
    (other / "p.json").write_text(json.dumps(PARAMETERS))
    (other / "bad.json").write_text('{"schema_version": 1, "patches": [{"offset": 147, "bytes": [1, 2]}]}')
    done = subprocess.run([sys.argv[1], temp, *WANT], capture_output=True, text=True)
assert done.returncode == 0, done.stdout
lines = done.stdout.splitlines()
ignored = [line for line in lines if line.startswith("attack_name_ignored")]
assert len(ignored) == 2, done.stdout
lines = [line for line in lines if line not in ignored]
extras = [line for line in lines if " extras: " in line or line.startswith("form_file_ignored")]
assert extras == ["form_file_ignored cancel must have 32 numbers",
                  "101 extras: sounds" + " 4" * 12 + ", intro 1 20 2, intro 102 21 1, victory 103 30 1, to 102 quiet 1001, loop 1, cancels 15 of 16: 258 7",
                  "102 extras: sounds -1 11, loop 1, cancels 0"], extras
lines = [line for line in lines if line not in extras]
assert lines[:3] == ["101 from 7: Mixed Fighter/Base", "102 from 7: Mixed Fighter/Second Form", "103 from 5: Changed/New Form"], lines[:3]
# Parameters: bytes that a mod changes in rows of the base game, then the start of the added rows.
assert lines[3:5] == ["5: 0=1 1=2 2=3 3=4 4=63 5=192 6=0 7=0 140=9 146=1 147=2", "9: 147=77"], lines[3:5]
assert lines[5:8] == ["7 " * 19] * 2 + ["5 " * 19], lines[5:8]
# Transformations. The first form: effect, partner, four forms to turn into, their ki, animations and states: on to the second, and back.
assert lines[8:10] == ["5:", "9:"], lines[8:10]
assert lines[10] == "101 0 100 102 100 100 100 30 0 0 0 0 0 0 0 0 8 8 8 ", lines[10]
assert lines[11] == "101 0 100 101 100 100 100 0 0 0 0 0 0 0 0 7 8 8 8 ", lines[11]
assert lines[13:18].count("parameters_ignored the bytes do not fit") == 1, lines[13:18]
# The menus' words: the five attacks behind the aura, and the cost in Power Battle.
assert lines[18:23] == ["5: 10=4", "9:", "101: 1=2 2=6 3=3 4=7 5=9 10=17", "102:", "103:"], lines[18:23]
# The names of attacks: UTF-16 behind the game's 353.
names = [line for line in lines if " = text " in line]
assert names == ["101 attack 2 = text 353: feff 48 69 20 e9", "101 attack 3 = text 354: feff 41 6c 6c", "102 attack 2 = text 355: feff 6e 6f", "102 attack 3 = text 356: feff 41 6c 6c"], names
for path, have, want in zip(WANT, lines[-len(WANT):], WANT.values(), strict=True): assert have == want, (path, have)
print("added characters: as expected")
