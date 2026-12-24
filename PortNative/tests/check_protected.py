#!/usr/bin/env python3
"""check_protected.py INSTALLER: protected .rb2mod files, with a key and an "original program" made up here. openssl does the encryption."""
import io, os, pathlib, struct, subprocess, sys, tempfile, zipfile

KEY = os.urandom(16)
def crypt(data, nonce):
    return subprocess.run(["openssl", "enc", "-aes-128-ctr", "-K", KEY.hex(), "-iv", nonce.hex() + "00" * 8], input=data, capture_output=True, check=True).stdout
def seal(data, nonce=os.urandom(8)):
    part = lambda text: struct.pack("<I", len(text)) + text
    return b"RB2MSEAL\1" + part(b'{"format":"rb2mod"}') + part(b"picture") + nonce + struct.pack("<Q", len(data)) + crypt(data, nonce)

FILES = {"rb2mod.json": b'{"format":"rb2mod"}', "Characters/300_Test_0/mod.toml": b"id = 300\n", "Characters/300_Test_0/large.pak": os.urandom(3_000_001), "Characters/300_Test_0/empty.txt": b""}
packed = io.BytesIO()
with zipfile.ZipFile(packed, "w") as archive:
    for i, (name, data) in enumerate(FILES.items()): archive.writestr(name, data, zipfile.ZIP_STORED if i % 2 else zipfile.ZIP_DEFLATED)
sealed = seal(packed.getvalue())

with tempfile.TemporaryDirectory() as temp:
    modloader = pathlib.Path(temp, "Modloader"); (modloader / "Mods").mkdir(parents=True)
    program, cache = modloader / "Raging Blast 2.exe", modloader / "Cache/Rb2Mods"
    def run():
        subprocess.run([os.path.abspath(sys.argv[1]), temp], capture_output=True)  # it fails when a file was refused
        return (modloader / "Cache/Logs/rb2mod.log").read_text()
    (modloader / "Mods/a.rb2mod").write_bytes(sealed)
    assert 'need "Raging Blast 2.exe" of the original port' in run() and not list(cache.iterdir())
    program.write_bytes(os.urandom(99) + b"RB2MENC\1RB2MSEAL" + KEY + os.urandom(99))
    assert "status=rb2mod_unpacked mod=a" in run()
    for name, data in FILES.items():
        made = (cache / "a" / name).read_bytes()
        assert made[:8] == b"RB2MENC\1" and struct.unpack("<Q", made[16:24])[0] == len(data) == len(made) - 24, name
        assert crypt(made[24:], made[8:16]) == data, name
    assert "status=rb2mod_ready mod=a" in run()
    for damaged in (sealed[:-1], sealed[:40], sealed[:8], b"RB2MSEAL\2" + sealed[9:], b"RB2MSEAL\1" + b"\xff" * 60):
        (modloader / "Mods/a.rb2mod").write_bytes(damaged)
        assert "could not be opened (damaged file)" in run() and not list(cache.iterdir()), damaged[:20]
    (modloader / "Mods/a.rb2mod").write_bytes(sealed); run(); program.unlink()
    assert "status=rb2mod_rejected mod=a" in run() and not list(cache.iterdir())  # without the key nothing could read the copy
print("protected files: as expected")
