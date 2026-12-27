"""Verify the exact, relocation-free PaulaFrame OS hunk used by pfplayer.asm."""
from pathlib import Path
from hashlib import sha256
from struct import unpack_from
obj = Path("thirdparty/pfplayer/paulaframe_os.o").read_bytes()
if sha256(obj).hexdigest() != "7755916dc09483bea6dd2d28e8a8d28b42613679dae1740dd5b1824d74c526f9":
    raise SystemExit("Unknown PFPlayer object: review entry points and VU layout before upgrading")
if unpack_from(">2I", obj, 32) != (1001, 0x1181):
    raise SystemExit("PFPlayer code hunk missing")
code = obj[40:40 + 0x4604]
if code[0x3bd8:0x3bdc] != bytes.fromhex("41fa c426"):
    raise SystemExit("Unexpected CIA-A handler address")
Path("build/pf.bin").write_bytes(code)
