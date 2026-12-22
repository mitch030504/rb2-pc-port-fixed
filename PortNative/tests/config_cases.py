"""Texts for character.json: one good file per schema version, each with one or two things changed."""
import copy, json, random

REF = ["rb2:characters/000", "local:model", "rb2:", "local:", "x", "", "rb2:A", "rb2:a//b", "rb2:../a", "rb2:a b", "rb2:-a", "rb2:.a", "rb2:a.", "rb2:/a", "rb2:con", "RB2:a",
       "local:../x", "local:/x", "local:a/b.c", "local:A b", "local:x ", "local:a\\b", "local:\u00e9", "rb2:\u00e9", "local:" + "a/" * 600, 5, None, [], {}, True]
NUMBER = [0, 1, 4, 5, 11, 12, 99, 100, 101, 255, 256, 377, 378, 383, 384, 999, 1000, 2047, 2048, 2**31 - 1, 2**31, 2**32 - 1, 2**32, 2**64 - 1, 2**64, -1, 1.0, 1.5, "1", None, True, [], {}]
NAME = ["", "x", "x" * 16, "x" * 17, "x" * 64, "x" * 65, "x" * 128, "x" * 129, "\u00e9" * 32, "\u00e9" * 33, 5, None, [], {}, "a\nb"]
MAP = [{}, [], None, 5, "x", {"1": "a"}, {"0": "a"}, {"99": "rb1"}, {"100": "rb1"}, {"01": "rb1"}, {"+1": "rb1"}, {" 1": "rb1"}, {"1 ": "rb1"}, {"1x": "rb1"}, {"": "rb1"}, {"-1": "rb1"}, {"1": 5}, {"1": None}, {"1": ""},
       {"1": "x" * 64}, {"1": "x" * 65}, {"2": "rb2", "3": "sz", "4": "rb1_sz"}, {"2": "RB1"}, {"99999999999": "rb1"}]
IDS = [[], [1], [1, 1], [2, 1], [0], [9], [99], [100], [1.0], ["1"], [None], list(range(1, 9)), list(range(1, 10)), list(range(1, 33)), list(range(1, 34)), {}, {"a": 1}, None, 5]
OTHER = [None, 5, "x", [], {}, True, {"zz": 1}, [5], [{}]]
B = {"destination_id": 101, "ki_cost": 1, "animation": 2, "state": 3}
F = {"destination_id": 20, "ki_cost": 1, "animation": 2}
P = {"name": "p", "items": [None] * 9 + [5], "skills": [1, 2, 3, 4, 5]}
UI = {"character_select": "rb2:a", "hud": "rb2:b", "name": "rb2:c"}
AUDIO = {"voice": "rb2:a", "voice_layout": "rb2:b", "reaction": "rb2:c"}

def base(version, cid):
    d = {"$schema": "x", "schema_version": version, "id": cid, "name": "N"}
    for k in ("extends", "parameters", "moveset", "attacks", "aura", "aura_layout", "ultimate"): d[k] = "rb2:characters/000"
    d.update(skills=["rb2:skills/1"], ui=dict(UI), audio=dict(AUDIO))
    if version == 1: d["costumes"] = [1, 2]
    if version > 1:
        f = {"id": 0 if version == 2 else cid, "name": "F", "presentation_id": 3, "costumes": [1], "costume_names": {"1": "a"}, "costume_shaders": {"1": "rb1"}, "select_tab": "RB1",
             "ui": dict(UI), "audio": dict(AUDIO)}
        for k in ("model", "parameters", "moveset", "attacks", "aura", "aura_layout"): f[k] = "rb2:characters/000"
        d["forms"] = [f, {"id": 1, "name": "G", "model": "local:model"}]
    if version == 4:
        d["ultimate_customize"] = {"base_point_limit": 5}
        f.update(transformer={"effect": 1, "partner_id": 2, "branches": [dict(B, slot=1, start_voice=True), dict(B, destination_id=102, arrival_face=False)],
                              "fusion": {"trigger_partner_id": 1, "visual_partner_id": 2, "branches": [dict(F), dict(F, destination_id=21)]}},
                 presets=[copy.deepcopy(P) for _ in range(4)], power_battle={"default": 1, "custom_1": 2, "custom_2": 3, "custom_3": 4}, selection_rules={"category_mask": 5})
        f["presets"][1]["spent_points"] = 7
    return d

def values(path, old):
    key = next((k for k in reversed(path) if isinstance(k, str)), "")
    if key in ("name",) and not (len(path) > 1 and path[-2] == "ui"): return NAME
    if key == "select_tab": return NAME
    if key in ("costume_names", "costume_shaders"): return MAP
    if key == "costumes" and isinstance(old, list): return IDS
    if isinstance(old, str): return REF
    if isinstance(old, (int, float)) and not isinstance(old, bool): return NUMBER
    return OTHER

def places(node, path=()):
    for k in (list(node) if isinstance(node, dict) else range(len(node))):
        yield path + (k,)
        if isinstance(node[k], (dict, list)) and k not in ("costume_names", "costume_shaders"): yield from places(node[k], path + (k,))

def change(d, path, how, rng, value=None):
    node = d
    for k in path[:-1]: node = node[k]
    k = path[-1]
    if how == "remove": del node[k]
    elif how == "add":
        if isinstance(node[k], dict): node[k][rng.choice(["zz", "Name", "costumes ", "\u00e9", "AA"])] = 1
        elif isinstance(node[k], list): node[k].extend(copy.deepcopy(node[k]) * rng.choice([1, 2, 11]))
        else: node["a_b"] = 1
    else: node[k] = copy.deepcopy(value)

def all_changes():
    """(version, [(path, how, value)...]) for every single change."""
    for version in (1, 2, 3, 4):
        d = base(version, 100)
        for path in places(d):
            node = d
            for k in path: node = node[k]
            yield version, (path, "remove", None)
            yield version, (path, "add", None)
            for v in values(path, node): yield version, (path, "set", v)
        for k in ("forms", "costumes", "ultimate_customize", "transformer", "presets", "power_battle", "selection_rules"):
            where = (k,) if version == 1 or k in ("forms", "costumes", "ultimate_customize") else ("forms", 0, k)
            yield version, (where, "set", base(4, 100)["forms"][0].get(k) or base(4, 100).get(k))

def pairs():
    """Two broken fields of the same object, for every pair: shows which one is checked first."""
    d = base(4, 100); form = ("forms", 0); tr = form + ("transformer",)
    for place in ((), ("ui",), ("audio",), form, form + ("ui",), form + ("audio",), tr, tr + ("branches", 0), tr + ("fusion",), tr + ("fusion", "branches", 0), form + ("presets", 1), form + ("power_battle",)):
        node = d
        for k in place: node = node[k]
        keys = [k for k in node if k != "$schema"] + ["zz"]
        for i, a in enumerate(keys):
            for b in keys[:i]: yield 4, [(place + (k,), "set", -5) for k in (a, b)]
    for version in (1, 2, 3):
        for a in ("costumes", "forms", "skills", "ui", "audio", "ultimate_customize"):
            for b in ("costumes", "forms", "skills", "ui", "audio", "ultimate_customize", "name", "extends", "ultimate"):
                if a != b: yield version, [((k,), "set", -5) for k in (a, b)]

RAW = ["", " ", "{", "[]", "5", "null", "nope", "{}", '{"id":1,}', "{'a':1}", '\ufeff{"schema_version":1,"id":ID,"name":"x"}', '{"schema_version":1,"id":ID,"name":"x"} x', '// c\n{"schema_version":1,"id":ID,"name":"x"}',
       '{"schema_version":1,"id":ID,"name":"x","name":""}', '{"schema_version":1,"id":ID,"name":"x"}\n\n', '{"schema_version":1,"id":ID,"name":"\\ud800"}', '{"schema_version":1,"id":ID,"name":"a\tb"}', b'{"schema_version":1,"id":ID,"name":"\xff"}',
       '{"schema_version":1,"id":ID,"name":"\\u0000"}', '{"schema_version":0,"id":ID,"name":"x"}', '{"schema_version":1e0,"id":ID,"name":"x"}', "[" * 200, '{"schema_version":1}', '{"schema_version":1,"id":ID}', '{"id":ID}']

def texts(batch, count=900, first=100, seed=1):
    """`count` files for the IDs from `first` on. Batches together hold every single change; the rest are random pairs."""
    single = [(v, [s]) for v, s in all_changes()]; single += pairs(); rng = random.Random(seed * 1000 + batch); out = {}
    for i in range(count):
        cid, n = first + i, batch * count + i
        if n < len(RAW):
            r = RAW[n]; out[cid] = (r if isinstance(r, bytes) else r.encode()).replace(b"ID", str(cid).encode()); continue
        n -= len(RAW)
        version, steps = single[n] if n < len(single) else rng.choice(single)
        d = base(version, cid); steps = list(steps)
        if n >= len(single): steps += rng.choice([s for v, s in rng.sample(single, 60) if v == version] or [[]])
        for path, how, value in steps:
            try: change(d, path, how, rng, value)
            except (KeyError, IndexError, TypeError): pass  # the first change removed the place of the second
        out[cid] = json.dumps(d, ensure_ascii=rng.random() < .5).encode()
    return out
