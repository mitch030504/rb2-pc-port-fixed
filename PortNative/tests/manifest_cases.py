"""Texts for mod.toml: a good file per kind of mod, with one or two things changed. Values are written as TOML."""
import random

IDS = ["requested_id", "clone_from_id", "presentation_template_id", "base_character_id", "form_id", "costume_id", "clone_from_costume_id", "bootstrap_source_id",
       "skill_bootstrap_source_id", "parameter_source_id", "moveset_source_id", "portrait_source_id", "battle_portrait_source_id", "name_source_id",
       "attack_parameter_source_id", "blast_source_id", "voice_source_id", "reaction_source_id", "aura_source_id", "aura_character_source_id"]
ANY = ["0", "1", "2", "25", "26", "99", "100", "-1", "4294967295", "4294967296", "9223372036854775807", "9223372036854775808", "1.0", "1.5", "0.0", "-0.0", "1e2", "1e30", "nan", "inf", "true", "false", '""', '"1"', "'x'", "[]", "[1]",
       "{}", "1979-05-27", "07:32:00", "0x10", "1_0", "+5", "zz", ""]
TEXT = ['"auto"', '"pc"', '"x360"', '"ps3"', '"PC"', '"override"', '"addon"', '"transformation"', '"costume"', '"legacy"', '"composed"', '"independent"', '" auto"', '"auto\\u0000"', '"a\\nb"', '"\u00e9"', "'''x'''", '"a.b-c_D9"', '".a"', '"_a"', '"a b"', '"a/b"', '"9"', '"' + "x" * 300 + '"']
PATH = ['"a"', '"a/b"', '"a\\\\b"', '"../a"', '"a/.."', '"a/../b"', '"."', '"./a"', '"a/."', '"a/"', '"a//b"', '".."', '"..."', '"a/..b"', '"a\\\\..\\\\b"', '"con"', '"a "', '"\u00e9"', "'a\\b'"]  # "/a" and "C:a": both checked in check_mod_files.py
COSTUMES = ["[{id=1}]", "[{id=1},{id=2}]", "[{id=2},{id=1}]", "[{id=1},{id=1}]", "[{id=0}]", "[{id=-1}]", "[{id=4294967295}]", "[{id=4294967296}]", "[{}]", "[{id=1.0}]", "[{id=1.5}]", '[{id="1"}]', "[{id=true}]", "[1]", "[{id=1},1]", "[[1]]", "[]", "{id=1}", "[{id=3,name='x'}]"]
BROKEN = ["", " ", "\n", "schema_version", "schema_version = 1\nschema_version = 1", "= 1", "[a", "[a]\n[a]", "x = \"a", "x = [1,", "x = 1 2", "\ufeffschema_version = 1", "schema_version = 1\r\nid = \"a\"\r\n", "x = \"\\q\"", "x = 01", "a.b = 1\na = 2",
          b"x = \"\xff\"", "x = \"\u0007\"", "# only a comment", "{}", '{"a": 1}', "x = 1\u00a0", "x = nope", "x.y.z = 1", "[[a]]\n[a]", "x = '''", "x = 2020-13-01", "schema_version = \n1", "x = {a = 1,}", "x = {a = 1\n}", "schema_version = 1 # c\nid = 'a'"]

def base(kind, n):
    top = {"schema_version": "1", "id": f'"mod.{n}"', "name": '"N"', "kind": f'"{kind}"', "version": '"1.0"', "enabled": "true", "priority": "5", "platform": '"auto"', "content_root": '"content"', "roster": '{placement = "auto"}'}
    char = {k: "1" for k in IDS} | {"name": '"C"', "content_mode": '"independent"', "parameter_record": '"p/a.bin"', "attack_root": '"p"', "costumes": "[{id=1},{id=2}]"}
    if kind == "addon": char["requested_id"] = str(n)
    return top, char

def values(key):
    if key in ("id", "name", "kind", "version", "platform", "content_mode"): return ANY + TEXT
    if key in ("content_root", "parameter_record", "attack_root"): return ANY + PATH
    if key == "costumes": return ANY + COSTUMES
    if key == "roster": return ANY + ["{placement = %s}" % v for v in ANY[:-2] + TEXT]
    if key == "character": return ANY + ["[{}]", '{name = "x"}']
    return ANY

def singles():
    for kind in ("override", "addon", "transformation", "costume"):
        top, char = base(kind, 100)
        for table, keys in ((0, [*top, "character", "zz"]), (1, [*char, "zz"])):
            for key in keys:
                yield kind, [(table, key, None)]
                for v in values(key): yield kind, [(table, key, v)]

def pairs():
    """Two broken fields, for every pair that can be wrong: shows which one is checked first."""
    top = [(0, k, "'?'") for k in ("schema_version", "id", "kind", "platform")] + [(0, "name", "''"), (0, "priority", "4294967296"), (0, "content_root", "'..'"), (0, "roster", "{placement='x'}")]
    char = [(1, k, "4294967296") for k in ("requested_id", "base_character_id", "form_id", "costume_id")] + [(1, "name", "''"), (1, "content_mode", "'?'"), (1, "parameter_record", "'..'"), (1, "attack_root", "'..'"), (1, "costumes", "[1]"),
           (1, "costumes", "[]"), (1, "costume_id", "0"), (1, "clone_from_costume_id", "0")] + [(1, k, "100") for k in IDS if k.endswith("source_id") or k == "presentation_template_id"]
    for kind in ("override", "addon", "transformation", "costume"):
        for i, a in enumerate(top + char):
            for b in (top + char)[:i]: yield kind, [a, b]

def texts(batch, count=900, first=100, seed=2):
    known = [*singles(), *pairs()]; rng = random.Random(seed * 1000 + batch); out = {}
    for i in range(count):
        n, at = first + i, batch * count + i
        if at < len(BROKEN): out[n] = BROKEN[at] if isinstance(BROKEN[at], bytes) else BROKEN[at].encode(); continue
        at -= len(BROKEN)
        kind, steps = known[at] if at < len(known) else rng.choice(known)
        if at >= len(known): steps = steps + rng.choice(known)[1]
        tables = base(kind, n)
        for table, key, value in steps:
            if value is None: tables[table].pop(key, None)
            else: tables[table][key] = value
        lines = [f"{k} = {v}" for k, v in tables[0].items()]
        if "character" not in tables[0]: lines += ["[character]"] + [f"{k} = {v}" for k, v in tables[1].items()]
        out[n] = ("\n".join(lines) + "\n").encode()
    return out
