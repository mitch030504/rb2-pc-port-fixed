#!/usr/bin/env python3
"""check_archive.py CHECK_ARCHIVE: a game archive with files from mods in it must hold those, and everything else unchanged."""
import pathlib, random, struct, subprocess, sys, tempfile

SECTOR = 2048


def pack(rng, parts=1):
    """The smallest file the game takes for one of its own: a packed file with an Xbox 360 mark."""
    data = bytes(rng.randrange(256) for _ in range(rng.choice((40, 3000, 9000))))
    return b"STPK" + struct.pack(">III", 1, parts, 16) + struct.pack(">IIII", 64, len(data), 0, 0) + b"x_x360.pak".ljust(32, b"\0") + data


def archive(files):
    table, body, start = b"AFS\0" + struct.pack("<I", len(files)), b"", (8 + 8 * len(files) + SECTOR - 1) // SECTOR * SECTOR
    for data in files:
        table += struct.pack("<II", start + len(body), len(data))
        body += data.ljust((len(data) + SECTOR - 1) // SECTOR * SECTOR, b"\0")
    return table.ljust(start, b"\0") + body


def unpack(data):
    count = struct.unpack_from("<I", data, 4)[0]
    files, at = [], struct.unpack_from("<I", data, 8)[0]
    for i in range(count):
        position, size = struct.unpack_from("<II", data, 8 + 8 * i)
        assert position == at, "the game adds up the sizes and does not look at the position"
        files.append(data[at : at + size])
        at += (size + SECTOR - 1) // SECTOR * SECTOR
    return files


rng = random.Random(1)
names = ["003_goku_1p_i.zpak", "003_goku_1p_v.zpak", "operate_blast_chara_003_00.zpak", "aura_3_m.zpak", "aura_3_v.zpak", "aura_3_m.zpak", "003_goku_1p_s.zpak"]
files = [pack(rng) for _ in names]
with tempfile.TemporaryDirectory() as temp:
    root = pathlib.Path(temp)
    original, before = archive(files), b"another file" * 500  # as inside a disc image
    (root / "game.iso").write_bytes(before + original)
    (root / "names.txt").write_text("".join(n + "\n" for n in names))

    def run(mods):
        for mod, content in mods.items():
            for name, data in content.items():
                path = root / "Modloader" / ("" if mod == "Overrides" else "Characters") / mod / name
                path.parent.mkdir(parents=True, exist_ok=True)
                path.write_bytes(data)
        done = subprocess.run([sys.argv[1], root / "game.iso", str(len(before)), root / "names.txt", root / "Modloader", root / "out.afs"], capture_output=True, text=True)
        return done, (root / "out.afs").read_bytes() if done.returncode == 0 else b""

    done, data = run({})
    assert data == original, "changed without mods"
    new = [pack(rng) for _ in range(3)]
    done, data = run({"One": {"003_goku_1p_i.zpak": new[0], "003_goku_1p_s.pak": new[1]}, "Two": {"000005__aura_3_m.zpak": new[2]}})
    assert done.returncode == 0, done.stdout
    want = [new[0], *files[1:5], new[2], new[1]]
    for name, have, expect in zip(names, unpack(data), want): assert have == expect, name
    own = pack(rng)
    done, data = run({"Overrides": {"BattleCharacter/000000__003_goku_1p_i.zpak": own}})
    want[0] = own
    for name, have, expect in zip(names, unpack(data), want): assert have == expect, name + " with Overrides"
    (root / "names.txt").write_text("a\n")
    done, _ = run({})
    assert done.returncode == 1 and "is not the archive of this game" in done.stdout
print("archive with mods: as expected")
