"""Makes files laid out like the moveset and attacks of a PS3 character: packed files inside packed files, sometimes with a mistake."""
from ps3_cases import compress, pack, structure_and_pixels


def alter(rng, parts, chance):
    """One mistake or oddity, or none. Changes a list of (name, data)."""
    if rng.random() > chance or not parts: return
    at = rng.randrange(len(parts))
    name, data = parts[at]
    kind = rng.randrange(6)
    if kind == 0: del parts[at]
    elif kind == 1: parts.append((name, data))
    elif kind == 2: parts[at] = (name.upper(), data)
    elif kind == 3: parts[at] = (name.replace("_", "-", 1), data)
    elif kind == 4: parts[at] = (name, data[:rng.randrange(len(data) + 1)])
    else: parts.insert(at, (rng.choice(["notes.dat", "junk.pak", "list_ps3.tbl"]), rng.randbytes(50)))


def nested(rng, parts):
    return pack(parts, rng.choice([0, 0x10, 0x80, 0x800])) + bytes(rng.choice([0, 0, 40, 6000]))


def archive(rng, parts, alignments=(0x10, 0x80)):
    alter(rng, parts, .1)
    if rng.random() < .3: rng.shuffle(parts)
    data = pack(parts, rng.choice(alignments))
    return compress(rng, data) if rng.random() < .3 and len(data) < 200_000 else data


def effects(rng):
    """-> the package with all effects, the list with all pixels"""
    packages, pixels = [], []
    for number in range(rng.choice([0, 1, 1, 2, 3])):
        name = f"{rng.choice(['hit', 'Beam', 'aura'])}_{number}"
        parts = [(f"effect_{name}_param.dat", rng.randbytes(208)), (f"{name}.efdr", rng.randbytes(320))]
        for extra in range(rng.choice([1, 1, 1, 2])):
            structure, picture = structure_and_pixels(rng, damaged=False)
            parts.append((f"{name}{'_b' * extra}.spr", structure))
            pixels.append((f"{name}{'_b' * extra}.vram", picture))
        alter(rng, parts, .05)
        packages.append((name + "_m.pak", nested(rng, parts)))
        if rng.random() < .3: packages.append(("dummy_m.pak", nested(rng, [("effect_dummy_param.dat", bytes(208))])))
    alter(rng, packages, .1)
    alter(rng, pixels, .1)
    return packages, pixels


def moveset_files(rng, number):
    """File name -> content"""
    packages, pixels = effects(rng)
    rng.shuffle(pixels)  # these are found by name
    operation = [(f"operate_character_{number}_m.pak", rng.randbytes(99)), (f"effect_chara_{number}_m.pak", nested(rng, packages)), ("mark_ps3.dat", b"")]
    return {
        f"operate_character_{number}_m.pak": archive(rng, operation, (0x10, 0x80, 0x800)),
        f"effect_chara_{number}_v.pak": archive(rng, [(f"effect_chara_{number}_v.pak", nested(rng, pixels))], (0x80, 0x1000)),
    }


def program(rng, endings):
    return pack([(f"db_blast{ending}.pak", rng.randbytes(rng.randrange(300))) for ending in endings], 0x10)


def attack_files(rng, number, attack):
    """-> file name -> content, and the same for the base game's own attack"""
    name = f"blast_chara_{number}_{attack:02}"
    packages, pixels = effects(rng)
    if rng.random() < .3: pixels = [(f"other{i}.vram", picture) for i, (_, picture) in enumerate(pixels)]  # these are found by their order
    code = program(rng, rng.choice([["_ps3"], ["_ps3"], ["_ps3", "_360"], ["_360"], ["_other"]]))
    files = {
        f"operate_{name}.pak": archive(rng, [(f"operate_{name}.pak", code), (f"effect_{name}_m.pak", nested(rng, packages)), ("stream.pak", b"s" * 70)]),
        f"effect_{name}_i.pak": archive(rng, [(f"effect_{name}_i.pak", nested(rng, [("a.ioram", b"i" * 40)]))]),
        f"effect_{name}_v.pak": archive(rng, [(f"effect_{name}_v.pak", nested(rng, pixels)), (rng.choice(["mark_ps3.dat", "mark.dat"]), b"")]),
    }
    own = {f"{rng.randrange(10**6):06}__operate_{name}.zpak": archive(rng, [("first.pak", b"f"), (f"operate_{name}.pak", program(rng, rng.choice([["_360"]] * 9 + [["_ps3"]])))])}
    return files, own if rng.random() < .95 else {}
