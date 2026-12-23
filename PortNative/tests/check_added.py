#!/usr/bin/env python3
"""check_added.py CHECK_ADDED: the characters that mods add get numbers from 101, rows in the game's tables, and files."""
import json, pathlib, subprocess, sys, tempfile

MOD = {"schema_version": 4, "id": 304, "name": "Mixed Fighter", "extends": "rb2:characters/007", "forms": [
    {"id": 304, "name": "Base", "model": "rb2:characters/012", "audio": {"voice": "local:voice", "voice_layout": "rb2:voices/012"}}, {"id": 306, "name": "Second Form", "model": "rb2:characters/005"}]}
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
    done = subprocess.run([sys.argv[1], temp, *WANT], capture_output=True, text=True)
assert done.returncode == 0, done.stdout
lines = done.stdout.splitlines()
assert lines[:2] == ["101 from 7: Mixed Fighter/Base", "102 from 7: Mixed Fighter/Second Form"], lines[:2]
assert lines[2:4] == [("7 " * 19)] * 2, lines[2:4]
# Its first form, effect, partner, four forms to turn into, their ki, animations and states: on to the second, and back to the first.
assert lines[4] == "101 0 100 102 100 100 100 30 0 0 0 0 0 0 0 0 8 8 8 ", lines[4]
assert lines[5] == "101 0 100 101 100 100 100 0 0 0 0 0 0 0 0 7 8 8 8 ", lines[5]
for path, have, want in zip(WANT, lines[6:], WANT.values(), strict=True): assert have == want, (path, have)
print("added characters: as expected")
