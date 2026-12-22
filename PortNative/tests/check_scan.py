#!/usr/bin/env python3
"""Fills a Modloader folder with random mod folders, .rb2mod files and Raging Blast 1 characters and compares what the
rebuilt scanner says about them, line by line, with modloader.log of the original (original_scan_results.json).

  check_scan.py PROGRAM INSTALLER       compare builds of scan_main.cpp and install_main.cpp (.exe files are started with wine)
  check_scan.py --record GAMECOPY       ask the original again; GAMECOPY as for check_mod_files.py"""
import json, pathlib, random, re, sys, tempfile, zipfile
sys.dont_write_bytecode = True
from check import clean, run_original, run_program
RESULTS = pathlib.Path(__file__).with_name("original_scan_results.json")
WORLDS, FOLDERS = 60, 150
STATUSES = set("""unsafe_mod_directory invalid_manifest invalid_character_config duplicate_mod_id duplicate_mod_id_numbered disabled invalid_character_folder
folder_id_mismatch folder_form_mismatch missing_character_config character_config_id_mismatch character_config_incomplete pending_costume pending_transformation
invalid_retail_override_id invalid_retail_parameter_record invalid_retail_attack_root pending_retail_definition_override invalid_character_composition invalid_character_form invalid_character_form_model duplicate_character_form_model
incomplete_character_form_model invalid_local_character_layout_source duplicate_local_character_archive incomplete_local_moveset_archives invalid_local_attack_id
incomplete_local_attack_archives duplicate_local_reaction_archive incomplete_local_reaction_archives duplicate_local_aura_archive incomplete_local_aura_archives
duplicate_local_voice_archive incomplete_local_voice_archives pending_addon incompatible_damage_transformation incompatible_costume_transformation
invalid_local_character_archives flat_character_layout no_content unsafe_content_path incomplete_native_package
native_costume_inventory_mismatch registry_rejected unsupported_or_unknown_asset override_candidate conflict_equal_priority ps3_asset_rejected ps3_form_asset_rejected ps3_native_asset_rejected native_ps3_direct native_ps3_ioram native_ps3_vram native_xbox_in_ps3_mod ps3_local_moveset_rejected native_ps3_moveset_pair ps3_local_blast_rejected native_ps3_blast_triplet native_xbox_blast_in_ps3_mod""".split())

def folder_name(rng):
    if rng.random() < .75: return f"{rng.choice([5, 5, 6, 99, 100, 101, 300, 301, 302, rng.randrange(1000)]):03}_{rng.choice(['a', 'b', 'goku', 'son_goku', 'x9'])}_{rng.choice([0, 0, 0, 1, 2, '00', '01', 4294967295, 4294967296])}"
    return rng.choice(["{n}", "{n}_", "{n}_A_0", "{n}_a", "{n}_a_", "{n}__0", "{n}__a_0", "{n}_a__0", "{n}_a_x", "_{n}_a_0", "{n}-a-0", "{n}_\u00e9_0", "{n} a 0", "{n}_a-b_0", "{n}_a_0 (2)", "Goku", "...x", "--", "\u00e9\u00e9", "a  b", "1{n}_a_0", "{n}_a_-1", "{n}_a_+1",
                       "{n}_1_2_3", "{n}_a.b_0", "{n}_a_0.old"]).format(n=f"{rng.randrange(300, 310)}")

def number(rng, near): return rng.choice([near, near, near, near, 5, 6, 100, 300, rng.randrange(1000)])

PARTS = {"extends": "characters", "parameters": "characters", "moveset": "movesets", "attacks": "attacks", "aura": "auras", "aura_layout": "auras", "model": "characters",
         "character_select": "ui/characters", "hud": "ui/characters", "name": "ui/characters", "voice": "voices", "voice_layout": "voices", "reaction": "reactions"}
def reference(rng, part):
    if rng.random() < .3: return "local:" + rng.choice(["sub", "sub", "content", "p.bin", "p.bin" if part == "parameters" else "sub", "missing", "sub/a.txt"])
    catalog = PARTS[part] if rng.random() < .95 else rng.choice(["characters", "auras", "voices", "zz"])
    return f"rb2:{catalog}/" + (f"{rng.randrange(26):03}" if rng.random() < .95 else rng.choice(["026", "099", "100", "03", "003/x", "003_x", "003x", "0a3"]))

def references(rng, parts):  # voice_layout and aura_layout mostly together with a local voice or aura
    out = {part: reference(rng, part) for part in parts if rng.random() < .15}
    for part in ("aura", "voice"):
        if part in parts and (out.get(part, "").startswith("local:") or rng.random() < .02) and rng.random() < .8: out[part + "_layout"] = reference(rng, part + "_layout")
        elif rng.random() < .95: out.pop(part + "_layout", None)
    return out

def add_references(rng, d, parts):
    d.update(references(rng, parts))
    for group, inside in (("ui", ["character_select", "hud", "name"]), ("audio", ["voice", "voice_layout", "reaction"])):
        if found := references(rng, inside): d[group] = found

def character(rng, near):
    version = rng.choice([1, 2, 3, 4]); cid = number(rng, near); d = {"schema_version": version, "id": cid, "name": "N"}
    if rng.random() < .8: add_references(rng, d, ["parameters", "moveset", "attacks", "aura"])
    if version > 1:
        d["forms"] = [{"id": i if version == 2 else cid + i, "name": "F"} for i in range(rng.choice([1, 1, 2]))]
        for form in d["forms"]:
            if rng.random() < .95: form["model"] = reference(rng, "model") if rng.random() < .5 else "rb2:characters/003"
            if rng.random() < .5: form["presentation_id"] = 5
            if rng.random() < .8: add_references(rng, form, ["parameters", "moveset", "attacks", "aura"])
    if rng.random() < .5: d["extends"] = reference(rng, "extends") if rng.random() < .2 else "rb2:characters/000"
    if rng.random() < .02: d["skills"] = ["rb2:skills/001"]
    if rng.random() < .02: d["ultimate"] = "rb2:skills/001"
    if rng.random() < .1: d["zz"] = 1
    return json.dumps(d) if rng.random() < .95 else "{"

def character_with_files(rng, near):
    """Only correct references, and folders that are complete except for a random change now and then."""
    version = rng.choice([2, 3, 3, 4]); d = {"schema_version": version, "id": near, "name": "N", "forms": []}; out = {}
    if rng.random() < .9: d["extends"] = "rb2:characters/001"
    def fill_part(where, part, folder, number, form):
        if part == "model": names = [f"{number}_goku_{x}{c}p_{s}" for c in form.get("costumes", [1]) for x in rng.choice([[""], ["", "d_"]]) for s in "isv"]
        elif part == "moveset": names = [f"operate_character_{number}_m", f"effect_chara_{number}_v"]
        elif part == "attacks":
            skills = form["presets"][0]["skills"] if "presets" in form else range(14)
            names = [n for k in skills for n in (f"operate_blast_chara_{number}_{k:02}", f"effect_blast_chara_{number}_{k:02}_i", f"{rng.choice(['effect', 'ffect'])}_blast_chara_{number}_{k:02}_v")] if rng.random() < .9 else []
        elif part == "reaction": names = [f"se_chara_{x}_{number}_m" for x in rng.sample(["us", "jp", "fr"], 2)]
        elif part == "aura": names = [f"effect_aura_type_{number}_m", f"effect_aura_type_{number}_v"]
        else: names = ["VOICE_1", "voice_2"]
        extension = ".adx" if part == "voice" else ".pak"
        if names and rng.random() < .3:
            i = rng.randrange(len(names)); what = rng.randrange(7)
            if what == 0: names.pop(i)
            elif what == 1: names.append("x/" + names[i].upper())
            elif what == 2: names[i] = "000123__" + names[i]
            elif what == 3: names[i] = names[i].replace("_", "__", 1)
            elif what == 4: names[i] = names[i][:-1] + rng.choice("isvm")
            elif what == 5: head, _, tail = names[i].rpartition("_"); names[i] = f"{head}_{rng.choice(['pc', 'x360', 'ps3'])}_{tail}"
            else: names.append(names[i].replace(number, "001"))
        for name in names: out[f"{folder}/{name}{extension if rng.random() < .97 else rng.choice(['.zpak', '.PAK', '.ADX', '.bin'])}"] = "x"
        out[f"{folder}/readme.txt"] = "x"; reference = "local:" + folder
        if part == "aura": where["aura"], where["aura_layout"] = reference, "rb2:auras/003"
        elif part == "voice": where.setdefault("audio", {}).update(voice=reference, voice_layout="rb2:voices/003")
        elif part == "reaction": where.setdefault("audio", {})["reaction"] = reference
        else: where[part] = reference
    for i in range(rng.choice([1, 1, 1, 2])):
        form = {"id": i if version == 2 else near + i, "name": "F", "model": "rb2:characters/003"}; d["forms"].append(form); number = f"{form['id'] if version > 2 else near:03}"
        if rng.random() < .3: form["costumes"] = rng.choice([[1, 2], [1, 2], [2], [1, 3]])
        if version == 4 and rng.random() < .5: form["presets"] = [{"name": "p", "items": [None] * 10, "skills": [0, 1, 2, 3, rng.choice([4, 27, 28])]}] * 4
        for part in ("model", "moveset", "attacks", "reaction", "aura", "voice"):
            if rng.random() < .3: fill_part(form, part, f"f{i}/{part}", number, form)
            elif i == 0 and part != "model" and rng.random() < .1: fill_part(d, part, part, number, form)
            elif part in ("moveset", "attacks") and rng.random() < .1: form[part] = f"rb2:{part}{'s' if part == 'moveset' else ''}/003"
    if version == 4 and rng.random() < .4:
        for form in d["forms"]:
            if rng.random() < .7: form["transformer"] = {"branches": [{"destination_id": x, "ki_cost": 1, "animation": 1, "state": 1} for x in rng.sample([near, near + 1, near + 2], rng.randrange(3))]}
    return {"character.json": json.dumps(d), **out}

def independent_character(rng, near):
    """Takes nothing from the base game: complete, except for a random change now and then."""
    costumes = rng.choice([[1], [1], [1, 2], [2, 3]]); d = {"schema_version": 1, "id": near, "name": "N"}; number = f"{near:03}"
    if costumes != [1] or rng.random() < .2: d["costumes"] = costumes
    names = [f"{number}_goku_{x}{c}p_{s}" for c in costumes for x in rng.choice([[""], ["", "d_"]]) for s in "isv"]
    names += [f"operate_character_{number}_m", f"effect_chara_{number}_v", f"character_face_{number}_s", f"character_face_{number}_v", f"se_chara_us_{number}_m"]
    for k in rng.sample(range(28), rng.choice([1, 3])): names += [f"operate_blast_chara_{number}_{k:02}", f"effect_blast_chara_{number}_{k:02}_i", f"ffect_blast_chara_{number}_{k:02}_v"]
    for _ in range(rng.choice([0, 0, 0, 1, 2])):
        i = rng.randrange(len(names)); what = rng.randrange(6)
        if what < 2: names.pop(i)
        elif what == 2: names.append(rng.choice(["x/", "Z/", "000123__"]) + names[i])
        elif what == 3: names[i] = names[i].upper()
        elif what == 4: names[i] = names[i].replace(number, "001")
        else: names.append(f"{number}_goku_{rng.choice(['', 'd_'])}{rng.choice([1, 4])}p_{rng.choice('isv')}")
    out = {"character.json": json.dumps(d)}; top = ""
    if rng.random() < .3:
        top = rng.choice(["content/", "content/", ""])
        out["mod.toml"] = f'schema_version = 1\nid = "own.{rng.randrange(10**6)}"\nname = "x"\nkind = "addon"\n[character]\nname = "c"\nrequested_id = {near}\ncontent_mode = "independent"\ncostumes = [{{id = {rng.choice([1, 2])}}}]\n' + rng.choice(["", "", "form_id = 1\n", "form_id = 0\n", f"clone_from_id = {rng.choice([5, 100, 300, 500])}\n"])
    return {**out, **{f"{top}{name}{rng.choice(['.pak', '.pak', '.zpak'])}": "x" for name in names}}

def competing_mod(rng):
    """Mods that want the same few IDs: edited base game characters, characters with several forms, transformations and costumes."""
    kind = rng.choice(["override", "override", "addon", "addon", "transformation", "costume"]); form = rng.choice([0, 1, 1, 2])
    near = rng.randrange(10, 40) if kind == "override" else rng.randrange(400, 430) if kind == "addon" or rng.random() < .8 else rng.choice([5, 6]); out = {}
    lines = ["schema_version = 1", f'id = "{rng.choice("abc")}.{rng.randrange(10**6)}"', 'name = "x"', f'kind = "{kind}"', f"priority = {rng.choice([0, 0, 0, 1, 2, -1, -20])}", "[character]", 'name = "c"']
    if kind in ("override", "addon"):
        version = rng.choice([2, 3, 3, 3, 4]); others = range(10, 40) if kind == "override" else [*range(400, 430), 0, 5, 12]
        ids = [0, *rng.sample([1, 2], rng.choice([0, 0, 0, 1, 2]))] if version == 2 else [near, *rng.sample([x for x in [*others, 700, 701] if x != near], rng.choice([0, 0, 1, 2]))]
        d = {"schema_version": version, "id": near, "name": "N", "extends": "rb2:characters/001", "forms": [{"id": i, "name": "F", "model": "rb2:characters/003"} for i in ids]}
        lines += [f"requested_id = {near}", 'content_mode = "composed"', "costumes = [{id = 1}]"]
        if rng.random() < .2: del d["extends"]; lines[-2] = 'content_mode = "independent"'; lines.append(f"clone_from_id = {rng.choice([5, 99, 100, near, 410, 411])}")
        for f in d["forms"] if version == 4 else []:
            if rng.random() < .5: f["transformer"] = {"branches": [{"destination_id": x, "ki_cost": 1, "animation": 1, "state": 1} for x in rng.sample(sorted({*ids, near, near + 1, 5}), rng.choice([0, 1, 1, 2]))]}
        out["character.json"] = json.dumps(d)
    else: lines += [f"base_character_id = {near}", f"form_id = {form}"] + ([f"costume_id = {rng.choice([1, 2])}"] if kind == "costume" else [])
    if kind != "addon" or rng.random() < .5 or "extends" not in out["character.json"]: out["mod.toml"] = "\n".join(lines) + "\n"
    return f"{near:03}_{rng.choice('abcxyz')}{rng.randrange(1000)}_{form}", out

def manifest(rng, near, form):
    ids = rng.choice(["mod.a", "mod.b", "mod.c", f"mod.{rng.randrange(10**6)}", f"mod.{rng.randrange(10**6)}", "mod.a-300", "mod.a-005", "mod.a-5"])
    lines = ["schema_version = 1", f'id = "{ids}"', 'name = "x"', f'kind = "{rng.choice(["override", "override", "addon", "addon", "transformation", "costume"])}"']
    if rng.random() < .1: lines.append("enabled = false")
    if rng.random() < .3: lines.append(f'content_root = "{rng.choice(["content", ".x", "other", "content/a", "sub"])}"')
    if rng.random() < .05: lines.append("priority = 4294967296")
    elif rng.random() < .4: lines.append(f"priority = {rng.randrange(-2, 3)}")
    lines += ["[character]"] + (['name = "c"'] if rng.random() < .95 else [])
    for key, value, chance in (("requested_id", number(rng, near), .8), ("base_character_id", number(rng, near), .9), ("form_id", rng.choice([form, form, 0, 1]), .9), ("costume_id", rng.choice([0, 1, 2, 2, 2]), .9),
                               ("content_mode", rng.choice(['"legacy"', '"composed"', '"independent"', '"independent"']), .7), ("costumes", "[{id = 1}]", .8), ("parameter_record", rng.choice(['"p.bin"', '"content/a.pak"', '"sub"', '"no"']), .2), ("attack_root", rng.choice(['"sub"', '"content"', '"p.bin"', '"no"']), .2)):
        if rng.random() < chance: lines.append(f"{key} = {value}")
    return "\n".join(lines) + "\n"

GAME_FILES = ["304_goku_1p_i.pak", "304_goku_1p_x360_i.pak", "000123__304_goku_1p_i.pak", "304_GOKU_1P_I.PAK", "304_goku_1p_i.zpak", "a.pak", "a_.pak", "A0.pak", "a!.pak", "b_pc_ps3_i.pak",
              "b_i.pak", "B_x360_i.pak", "000001__b_i.pak", "_pc_i.pak", "123456__.pak", "00000a__b.pak", "\u00e9.pak", "c.zpak", "c.pak.txt", "c"]
def container(rng):
    if rng.random() < .75: return "STPZ....name_x360.dat...."
    marks = "".join(rng.sample(["_x360.", "_X360_", "_ps3.", "_ps3_", "SPRP", "zz"], rng.choice([0, 1, 1, 2])))
    return rng.choice(["STPZ", "stpk", "STPK", "STP", "", "XXXX"]) + "." * rng.choice([0, 5, 65500, 65526, 65527, 70000]) + marks

def files(rng, name):
    m = re.match(r"\D*(\d{3})", name); near = int(m[1]) if m else 5; m = re.search(r"_(\d)$", name); form = int(m[1]) if m else 0; out = {}
    if near > 99 and rng.random() < .4: return character_with_files(rng, near)
    if near > 99 and rng.random() < .15: return independent_character(rng, near)
    if rng.random() < .6: out["mod.toml"] = manifest(rng, near, form)
    if rng.random() < (.4 if out else .7): out["character.json"] = character(rng, near)
    for f in rng.sample(GAME_FILES, rng.choice([0, 0, 1, 3, 8])): out[f"{rng.choice(['content', 'content', 'content/sub', 'other', '.'])}/{f}"] = container(rng)
    for f in ("p.bin", "content/a.pak", "sub/a.txt", "a.pak", "b.ZPAK", "c.txt", "other/x/a.pak"):
        if rng.random() < .2: out[f] = "x" if rng.random() < .8 else ""
    return out

def fill(root, world):
    rng = random.Random(world); seen = set()
    def folders(count):
        for _ in range(count):
            name = folder_name(rng); content = files(rng, name)
            if rng.random() < .3: name, content = competing_mod(rng)
            if name.lower() not in seen: seen.add(name.lower()); yield name, content  # Windows cannot hold two names that differ in case only
    def write(top, count):
        for name, content in folders(count):
            (top / name).mkdir(parents=True)
            taken = set()  # Windows cannot hold two names that differ in capitals only
            for f, text in content.items():
                if str(pathlib.PurePosixPath(f)).lower() in taken: continue
                taken.add(str(pathlib.PurePosixPath(f)).lower()); (top / name / f).parent.mkdir(parents=True, exist_ok=True); (top / name / f).write_text(text, encoding="utf-8")
    write(root / "Modloader/Characters", FOLDERS)
    if world % 3 == 1: write(root / "content/rb1/characters", 20)
    if world % 3:
        for i in range(8):
            with zipfile.ZipFile(root / f"Modloader/Mods/m{i}.rb2mod", "w") as z:
                z.writestr("rb2mod.json", '{"format": "rb2mod"}')
                for name, content in folders(rng.choice([1, 1, 1, 3])): [z.writestr(f"Characters/{name}/{f}", text) for f, text in content.items()]

LINE = re.compile(r'^(?:\d+ \S+ \S+ )?status=(\S+) (?:mod=(\S*) )?message="(.*?)"(?: path="(.*)")?$')
COUNTS = re.compile(r"(?:active_overrides|pending_addons|pending_transformations|pending_costumes)=\d+")
def short(path): return re.sub(r"^.*?/(?:Modloader|content(?=/rb1/))/", "", "/" + path.replace("\\", "/")).strip("/")
def lines(text):
    out = []
    for line in text.splitlines():
        m = LINE.match(line)
        if m and m[1] == "startup_summary": out.insert(0, " ".join(COUNTS.findall(m[3])))  # the original writes it first
        if not m or m[1] not in STATUSES: continue
        said, unsafe, path = m[3].partition("missing or unsafe: ")
        out.append(f"{m[1]} {m[2]} {said}{unsafe}{short(path) if path else ''} | {short(m[4] or '')}")
    return out

def main():
    if len(sys.argv) == 3 and sys.argv[1] == "--record":
        root, found = pathlib.Path(sys.argv[2]).resolve(), []
        for world in range(WORLDS):
            clean(root); fill(root, world); run_original(root)
            log = root / "Modloader/Cache/Logs/modloader.log"
            if not log.exists(): found.append(None); print(world, "stopped before writing its log", flush=True); continue
            log = log.read_text(encoding="utf-8", errors="replace")
            assert "status=startup_summary" in log and "were omitted" not in log, world
            found.append(lines(log)); print(world, len(found[-1]), flush=True)
        clean(root); RESULTS.write_text(json.dumps(found, ensure_ascii=False, indent=0))
    elif len(sys.argv) == 3:
        program, installer = (str(pathlib.Path(p).resolve()) for p in sys.argv[1:]); wrong = total = skipped = 0
        for world, wanted in enumerate(json.loads(RESULTS.read_text())):
            if wanted is None: skipped += 1; continue
            with tempfile.TemporaryDirectory() as temp:
                root = pathlib.Path(temp); (root / "Modloader/Mods").mkdir(parents=True); (root / "content").mkdir(); fill(root, world)
                run_program(installer, root)
                got = lines(run_program(program, root))
            total += len(wanted)
            if got != wanted:
                wrong += 1; print(f"world {world}:", *[f"  only original: {l}" for l in wanted if l not in got][:8], *[f"  only rebuilt:  {l}" for l in got if l not in wanted][:8], sep="\n")
        # Links are not in the recorded worlds: Wine shows them as normal folders.
        if not program.endswith(".exe"):
          with tempfile.TemporaryDirectory() as temp:
            top = pathlib.Path(temp) / "Modloader/Characters"; (top / "real").mkdir(parents=True); (top / "link").symlink_to(top / "real")
            (top / "real/content").mkdir(); (top / "real/content/a.pak").symlink_to("/dev/null")
            log = run_program(program, temp)
            assert "status=unsafe_mod_directory mod=legacy.link " in log and "status=unsafe_reparse_point mod=legacy.real " in log
        print(f"{WORLDS - skipped - wrong} of {WORLDS - skipped} worlds the same ({total} lines)")
        sys.exit(bool(wrong))
    else:
        sys.exit(__doc__)


if __name__ == "__main__": main()
