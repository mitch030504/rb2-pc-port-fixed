"""Compares how PS3 character files are judged and converted with what the original game program does.

  python3 tests/check_ps3.py ./scan_mods             compare with the recorded results
  python3 tests/check_ps3.py --record GAME_FOLDER    record them again, from a copy of the game that writes a log
"""
import hashlib, json, pathlib, random, shutil, struct, sys, tempfile

import check_scan
from check import clean, run_original, run_program
from ps3_cases import blocks, character_files, entries_of, numbers, pack, parts_of, structure, texture, turned
from ps3_effect_cases import attack_files, moveset_files

RESULTS = pathlib.Path(__file__).with_name("original_ps3_results.json")
CHARACTERS, ADDED, EFFECTS = 300, 120, 200


def fill(root):
    for number in range(CHARACTERS):
        folder = root / f"Modloader/Characters/{number:03}"
        (folder / "content").mkdir(parents=True)
        (folder / "mod.toml").write_text(f'schema_version = 1\nid = "ps3.{number}"\nname = "x"\nkind = "override"\nplatform = "ps3"\n')
        for name, data in character_files(random.Random(number), f"{number}_a").items(): (folder / "content" / name).write_bytes(data)
    for number in range(300, 300 + ADDED): added_character(root / f"Modloader/Characters/{number}_goku_0", number, random.Random(number))
    own = root / "content/characters/blasts"  # the base game's attacks
    own.mkdir(parents=True)  # must not exist: clean_all() removes it
    for number in range(500, 500 + EFFECTS): effects_character(root / f"Modloader/Characters/{number}_goku_0", number, random.Random(number), own)


def effects_character(folder, number, rng, own):
    numbers, moves = [number] + rng.choice([[], [], [number + 300]]), rng.random() < .5
    forms, platform = [], rng.choice(["", 'platform = "ps3"\n'])
    for n in numbers:
        form = {"id": n, "name": "F", "model": "rb2:characters/003", "moveset" if moves else "attacks": f"local:f{n}"}
        files = moveset_files(rng, n) if moves else {}
        if not moves:
            form["presets"] = [{"name": f"p{k}", "items": [None] * 10, "skills": [0, 1, 2, 3, 4]} for k in range(4)]
            for attack in range(5):
                made, base = attack_files(rng, n, attack)
                files |= made
                for name, data in base.items(): (own / name).write_bytes(data)
        if rng.random() < .05: files.popitem()
        if rng.random() < .1: files[rng.choice(list(files))] = b"nothing"
        (folder / f"f{n}").mkdir(parents=True)
        for name, data in files.items(): (folder / f"f{n}" / name).write_bytes(data)
        forms.append(form)
    (folder / "character.json").write_text(json.dumps({"schema_version": 4, "id": number, "name": "N", "extends": "rb2:characters/003", "forms": forms}))
    (folder / "mod.toml").write_text(f'schema_version = 1\nid = "effects.{number}"\nname = "x"\nkind = "addon"\n{platform}[character]\nname = "c"\nrequested_id = {number}\n')


def check_object(program):
    """An attack with a rock: refused by the original, so there is nothing to compare with."""
    with tempfile.TemporaryDirectory() as temp:
        root = pathlib.Path(temp)
        folder = root / "Modloader/Characters/500_goku_0"
        (folder / "a").mkdir(parents=True)
        tall, wide = numbers(4 * 32 + 2 * 16, 8), numbers(32 * 32 + 16 * 16, 8)  # 16 x 128 and 128 x 128, both with a second size
        skill = rock = structure(b"SPRP", [("TX2D", "tall", texture(0, len(tall), 16, 128, 2, 8), b""), ("TX2D", "wide", texture(len(tall), len(wide), 128, 128, 2, 8), b"")]), tall + wide
        for attack in range(14):
            name = f"blast_chara_500_{attack:02}"
            effects = pack([("skill_m.pak", pack([("skill.spr", skill[0])])), ("rock.spr", rock[0])])
            for file, parts in {f"operate_{name}": [(f"operate_{name}.pak", pack([("x.pak", b"")])), (f"effect_{name}_m.pak", effects)], f"effect_{name}_i": [(f"effect_{name}_i.pak", pack([]))],
                                f"effect_{name}_v": [(f"effect_{name}_v.pak", pack([("rock.vram", rock[1]), ("skill.vram", skill[1])])), ("mark_ps3.dat", b"")]}.items():
                (folder / "a" / f"{file}.pak").write_bytes(pack(parts))
        (folder / "character.json").write_text(json.dumps({"schema_version": 3, "id": 500, "name": "N", "extends": "rb2:characters/003", "forms": [{"id": 500, "name": "F", "model": "rb2:characters/003", "attacks": "local:a"}]}))
        log = run_program(program, root)
        made = [p.read_bytes() for p in root.glob("Modloader/Cache/PS3BattleEffects/*/operate_*")]
        assert log.count("native_ps3_blast_triplet") == 14 and all(b"SPRP" not in data and data.count(b"SPR3") == 2 for data in made), "an attack with an object is not converted"
        # The original places the small sizes wrongly, so they are not compared with it. From 16 pixels on, all sizes are in one page, each as far from its edge as it is wide.
        cache = next(root.glob("Modloader/Cache/PS3BattleEffects/*/operate_*_00.pak")).parent
        package, pixels = (parts_of(parts_of(next(cache.glob(file)).read_bytes())[part]) for file, part in (("operate_*", "effect_blast_chara_500_00_m.pak"), ("effect_*_v.pak", "effect_blast_chara_500_00_v.pak")))
        for spr, vram in ((package["rock.spr"], pixels["rock.vram"]), (parts_of(package["skill_m.pak"])["skill.spr"], pixels["skill.vram"])):
            at = {name: struct.unpack_from(">I", description, 4)[0] for _, name, description, _ in entries_of(spr)}
            assert blocks(vram, at["tall"], 4, 32, left=4) + blocks(vram, at["tall"], 2, 16, left=2) == turned(tall), "sizes in one page"
            assert blocks(vram, at["wide"], 32, 32) + blocks(vram, at["wide"] + 32 * 32 * 8, 16, 16) == turned(wide), "sizes in pages of their own"


def places_differ(folder):
    """Whether a converted texture has sizes that the original places wrongly: 16 pixels or less, and more than one in an effect."""
    def structures(data):
        for name, part in parts_of(data).items():
            if name.lower().endswith(".spr"): yield part
            elif part[:4] == b"STPK" and len(part) >= 16 + 48 * struct.unpack_from(">I", part, 8)[0]: yield from structures(part)  # not one that is cut off
    for file in folder.glob("*.pak"):
        for structure in structures(file.read_bytes()):
            for kind, _, description, _ in entries_of(structure):
                if kind != "TX2D": continue
                width, height, _, mips = struct.unpack_from(">HHHH", description, 16)
                if description[32] in (8, 15, 24, 31, 32, 39) and (min(width, height) <= 16 << max(mips, 1) - 1 or mips > 1 and folder.parent.name != "PS3Characters"): return True
    return False


def clean_all(root):
    clean(root)
    shutil.rmtree(root / "content/characters", ignore_errors=True)



def added_character(folder, number, rng):
    costumes = rng.choice([[1], [1, 2]])
    models = {name: data for costume in costumes for name, data in character_files(rng, f"{number}_goku_{costume}p").items()}
    config = {"schema_version": 3, "id": number, "name": "N"}
    manifest = f'schema_version = 1\nid = "added.{number}"\nname = "x"\nkind = "addon"\n' + rng.choice(["", 'platform = "ps3"\n']) + f'[character]\nname = "c"\nrequested_id = {number}\ncostumes = [{", ".join(f"{{id = {c}}}" for c in costumes)}]\n'
    if rng.random() < .5:
        config |= {"extends": "rb2:characters/001", "forms": [{"id": number, "name": "F", "model": "local:model", "costumes": costumes}]}
        content = folder / "model"
    else:  # everything in one folder
        config |= {"schema_version": 1, "costumes": costumes}
        manifest += 'content_mode = "independent"\n'
        content = folder / "content"
        others = ["operate_character_{}_m", "effect_chara_{}_v", "character_face_{}_s", "character_face_{}_v", "operate_blast_chara_{}_00", "effect_blast_chara_{}_00_i", "effect_blast_chara_{}_00_v"]
        models |= {other.format(number) + ".pak": b"x" for other in others}
    content.mkdir(parents=True)
    (folder / "character.json").write_text(json.dumps(config))
    if "extends" not in config or rng.random() < .7: (folder / "mod.toml").write_text(manifest)
    for name, data in models.items(): (content / name).write_bytes(data)


def result(root, log):
    made = root / "Modloader/Cache"
    # Versions have a mark behind the original's.
    files = {str(p.relative_to(made).as_posix()): hashlib.sha256(p.read_bytes().removesuffix(b" rb2-port-2")).hexdigest() for p in sorted(made.glob("PS3*/**/*")) if p.is_file() and p.name != "model_kinds.tsv"}
    return {"lines": check_scan.lines(log), "files": files}


def split(found, direct):
    """The original leaves files that are surely from the PS3 to its graphics code; here they are converted like the others. Gives (the rest, the lines of those)."""
    own = [line for line in found["lines"] if set(line.split()) & direct]
    files = {name: value for name, value in found["files"].items() if name.split("/")[1].split("-form")[0].replace("_", ".") not in direct}
    return {"lines": [line for line in found["lines"] if line not in own and not line.startswith("active_overrides")], "files": files}, own


if __name__ == "__main__":
    if len(sys.argv) == 3 and sys.argv[1] == "--record":
        root = pathlib.Path(sys.argv[2]).resolve()
        clean(root); fill(root); run_original(root)  # fill() refuses a folder with extracted attacks
        found = result(root, (root / "Modloader/Cache/Logs/modloader.log").read_text(encoding="utf-8", errors="replace"))
        clean_all(root); RESULTS.write_text(json.dumps(found, indent=0))
        print(len(found["lines"]), "lines,", len(found["files"]), "files")
    elif len(sys.argv) == 2:
        wanted = json.loads(RESULTS.read_text())
        with tempfile.TemporaryDirectory() as temp:
            root = pathlib.Path(temp); (root / "content").mkdir(); fill(root)
            program = str(pathlib.Path(sys.argv[1]).resolve())
            got = result(root, run_program(program, root))
            assert result(root, run_program(program, root)) == got, "the second run, which uses the converted files again, gives another result"
            differ = {folder.name for folder in root.glob("Modloader/Cache/PS3*/*") if places_differ(folder)}
        check_object(program)
        direct = {line.split()[1] for line in wanted["lines"] if line.startswith("native_ps3_direct")}
        (wanted, _), (got, own) = split(wanted, direct), split(got, direct)
        silent = {f.split("/")[1] for f in got["files"]} - {f.split("/")[1] for f in wanted["files"]}  # the same kind, in a place where the original logs nothing
        got["files"] = {f: value for f, value in got["files"].items() if f.split("/")[1] not in silent}
        assert len(silent) == 1, silent
        bad = {line.split()[1] for line in own if "_rejected" in line}
        done = {line.split()[1] for line in own if line.startswith("native_ps3_direct") and "Cache/" in line} - bad
        print(f"{len(done | silent)} mods converted that the original left alone, {len(bad)} damaged ones refused")
        assert bad | done == direct and len(done) > len(bad), sorted(direct - bad - done)
        for line in sorted(set(wanted["lines"]) ^ set(got["lines"]))[:10]: print("  only original:" if line in wanted["lines"] else "  only rebuilt: ", line)
        wrong = [f for f in wanted["files"].keys() | got["files"].keys() if wanted["files"].get(f) != got["files"].get(f)]
        other = [f for f in wrong if f.split("/")[1] in differ and f in got["files"] and f in wanted["files"]]
        wrong = [f for f in wrong if f not in other]
        for file in sorted(wrong)[:10]: print("  different file:", file)
        print(f"{len(wanted['files']) - len(wrong) - len(other)} of {len(wanted['files'])} converted files the same, {len(other)} with small sizes that the original places wrongly; {'the same' if wanted['lines'] == got['lines'] else 'DIFFERENT'} {len(wanted['lines'])} lines")
        sys.exit(bool(wrong) or wanted["lines"] != got["lines"])
    else:
        sys.exit(__doc__)
