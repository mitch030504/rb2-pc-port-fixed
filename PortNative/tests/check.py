#!/usr/bin/env python3
"""Runs the rebuilt .rb2mod installer on every case, twice, and compares its log, its output and the unpacked
files with what the original "Raging Blast 2.exe" did (original_results.json).

  check.py PROGRAM            compare a build (a .exe is started with wine)
  check.py --record GAMECOPY  ask the original again; GAMECOPY is a COPY of the game folder without retail data,
                              where the exe stops right after this step. Its Modloader folders are emptied!"""
import hashlib, json, os, pathlib, re, shutil, subprocess, sys, tempfile, time, warnings
import cases
warnings.filterwarnings("ignore", message="Duplicate name")
RESULTS = pathlib.Path(__file__).with_name("original_results.json")
# Expected differences: protected files need the key, which is not here, and Linux has no device names and tells x.txt from X.txt.
KNOWN = {"sealed", "sealedshort"}
KNOWN_LINUX = KNOWN | {"name29", "name32", "twicecase"}

def text(path):
    return path.read_bytes().decode("utf-8", "backslashreplace").replace("\r\n", "\n") if path.exists() else ""

def result(root, output):
    log = re.sub(r"(?m)^(\d{6}) \S+ \S+", r"\1", text(root / "Modloader/Cache/Logs/rb2mod.log"))
    log = re.sub(r"(could not create |into )\S*?[\\/](Modloader\S*)", lambda m: m[1] + m[2].replace("\\", "/"), log)
    lines = [re.sub(r"^\[info\] \[core\] \[t\d+\] ", "", l) for l in output.splitlines() if ".rb2mod files:" in l or "Blast 1 characters:" in l]
    top = root / "Modloader/Cache/Rb2Mods"
    files = {str(p.relative_to(top)): "folder" if p.is_dir() else hashlib.md5(p.read_bytes()).hexdigest()
             for p in sorted(top.rglob("*")) if p.name != "rb2mod_cache.txt"}
    return {"log": log.splitlines(), "output": lines, "files": files}

def run_program(program, root):
    command = (["wine"] if program.endswith(".exe") else []) + [os.path.abspath(program), str(root)]
    with tempfile.TemporaryFile() as out:  # not a pipe: Wine's helpers would keep it open
        subprocess.run(command, stdout=out, stderr=subprocess.DEVNULL)
        out.seek(0)
        return out.read().decode()

def run_original(root):
    with tempfile.TemporaryFile() as out:
        game = subprocess.Popen(["wine", "Raging Blast 2.exe"], cwd=root, stdout=out, stderr=subprocess.STDOUT)
        for _ in range(240):
            time.sleep(0.25); out.seek(0); output = out.read().decode(errors="replace")
            if "Startup failed" in output or game.poll() is not None: break
        subprocess.run(["wineserver", "-k"]); game.wait()
    return output

def clean(root):
    for name in ("Modloader/Mods", "Modloader/Cache", "Modloader/Characters", "content/rb1"): shutil.rmtree(root / name, ignore_errors=True)
    for f in (root / "Modloader").iterdir():
        if f.suffix.lower() == ".rb2mod": f.unlink()
    (root / "Modloader/Mods").mkdir()

if __name__ != "__main__":
    pass
elif len(sys.argv) == 3 and sys.argv[1] == "--record":
    root, found = pathlib.Path(sys.argv[2]).resolve(), {}
    for case in cases.cases:
        clean(root); cases.make(root, case)
        found[case] = [result(root, run_original(root)) for _ in range(2)]
    clean(root)
    RESULTS.write_text(json.dumps(found, ensure_ascii=False, indent=0))
elif len(sys.argv) == 2 and not sys.argv[1].startswith("-"):
    wanted, wrong = json.loads(RESULTS.read_text()), []
    known = KNOWN if sys.argv[1].endswith(".exe") else KNOWN_LINUX
    with tempfile.TemporaryDirectory() as temp:
        for case in cases.cases:
            root = pathlib.Path(temp) / case
            (root / "Modloader/Mods").mkdir(parents=True); (root / "content").mkdir()
            cases.make(root, case)
            got = [result(root, run_program(sys.argv[1], root)) for _ in range(2)]
            if (got == wanted[case]) == (case in known):
                wrong.append(case)
                for a, b in zip(wanted[case], got):
                    for key in a:
                        if a[key] != b[key]: print(f"{case} {key}\n  original: {a[key]}\n  rebuilt:  {b[key]}")
    print(f"{len(cases.cases) - len(wrong)} of {len(cases.cases)} as expected ({len(known)} known differences)")
    sys.exit(bool(wrong))
else:
    sys.exit(__doc__)
