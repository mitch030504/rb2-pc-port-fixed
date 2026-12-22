#!/usr/bin/env python3
"""Compares what the rebuilt readers of character.json and mod.toml say about 36,000 good and broken files with what
the original "Raging Blast 2.exe" wrote to modloader.log (original_mod_file_results.json).

  check_config.py PROGRAM            compare a build of check_mod_file.cpp (a .exe is started with wine)
  check_config.py --record GAMECOPY  ask the original again; see check.py about GAMECOPY. The exe in it must have
                                     modloader.log switched on: at file offset 1381473 change 45 31 C9 to 41 B1 01. Its Characters folder is emptied!"""
import json, pathlib, re, subprocess, sys, tempfile
sys.dont_write_bytecode = True
import config_cases, manifest_cases
from check import clean, run_original
RESULTS = pathlib.Path(__file__).with_name("original_mod_file_results.json")
BATCHES, COUNT = 20, 900
KINDS = {"character.json": (config_cases, "invalid_character_config"), "mod.toml": (manifest_cases, "invalid_manifest")}
EMPTY = "syntax error while parsing value - unexpected end of input; expected '[', '{', or a literal"  # older wording in the original's JSON library
OURS = "attempting to parse an empty input; check that your input string or stream contains the expected JSON"

def write(top, name, batch):
    paths = {}
    for number, data in KINDS[name][0].texts(batch, COUNT).items():
        paths[number] = top / f"{number}_T{number}_0" / name
        paths[number].parent.mkdir(parents=True); paths[number].write_bytes(data)
    return paths

def original(root, name, batch):
    clean(root); write(root / "Modloader/Characters", name, batch); run_original(root)
    log = (root / "Modloader/Cache/Logs/modloader.log").read_text(errors="replace")
    if "status=startup_summary" not in log or "diagnostics were omitted" in log: sys.exit(f"{name} batch {batch}: the log is not complete")
    found = {int(m[2]): m[1] for m in re.finditer(rf'status={KINDS[name][1]} mod=\S* message="(.*)" path="[^"]*?(\d+)_T\d+_0\\{re.escape(name)}"', log)}
    return [found.get(100 + i, "ok") for i in range(COUNT)]

def rebuilt(program, files):
    command = (["wine"] if program.endswith(".exe") else []) + [program, *files]
    with tempfile.TemporaryFile() as out:
        subprocess.run(command, stdout=out, stderr=subprocess.DEVNULL)
        out.seek(0)
        return [line.split("\t", 1)[1].rstrip("\r").replace(OURS, EMPTY) for line in out.read().decode(errors="replace").split("\n") if "\t" in line]

if len(sys.argv) == 3 and sys.argv[1] == "--record":
    root = pathlib.Path(sys.argv[2]).resolve(); answers = [a for name in KINDS for b in range(BATCHES) for a in original(root, name, b)]
    clean(root); messages = sorted(set(answers)); index = {m: i for i, m in enumerate(messages)}
    RESULTS.write_text(json.dumps({"messages": messages, "answers": [index[a] for a in answers]}, ensure_ascii=False))
    print(len(answers), "answers,", len(messages), "different")
elif len(sys.argv) == 2 and not sys.argv[1].startswith("-"):
    data, program, wrong = json.loads(RESULTS.read_text()), str(pathlib.Path(sys.argv[1]).resolve()), 0
    for at, (name, batch) in enumerate((n, b) for n in KINDS for b in range(BATCHES)):
        with tempfile.TemporaryDirectory() as temp:
            paths = write(pathlib.Path(temp), name, batch)
            got = []
            for i in range(0, COUNT, 300): got += rebuilt(program, [str(p) for p in list(paths.values())[i:i + 300]])
            assert len(got) == COUNT, f"{name} batch {batch}: {len(got)} answers"
            for i, answer in enumerate(got):
                wanted = data["messages"][data["answers"][at * COUNT + i]]
                if answer != wanted: wrong += 1; print(f"{name} batch {batch} file {100 + i}\n  original: {wanted}\n  rebuilt:  {answer}")
    # Stricter than the original on purpose: these paths would leave the mod's folder on Windows.
    with tempfile.TemporaryDirectory() as temp:
        file = pathlib.Path(temp) / "character.json"; file.write_text('{"schema_version": 1, "id": 100, "name": "x", "moveset": "local:C:/x"}')
        assert rebuilt(program, [str(file)]) == ["moveset: local reference must remain inside the character folder"]
        for path in ("/a", "\\\\a", "C:a"):
            file = pathlib.Path(temp) / "mod.toml"; file.write_text(f"schema_version = 1\nid = 'a'\nname = 'x'\nkind = 'override'\ncontent_root = '{path}'\n")
            assert rebuilt(program, [str(file)]) == ["content_root must remain inside the mod folder"], path
    print(f"{len(data['answers']) - wrong} of {len(data['answers'])} the same")
    sys.exit(bool(wrong))
else:
    sys.exit(__doc__)
