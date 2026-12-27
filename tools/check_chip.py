"""Some Amiga ld versions lose the assembler's DATA_C flag. Verify before shipping."""
from pathlib import Path
from struct import unpack_from, pack_into
import sys
exe = Path(sys.argv[1])
data = bytearray(exe.read_bytes())
header, names, count, first, last = unpack_from('>5I', data)
if (header, names, first, last) != (1011, 0, 0, count - 1):
    raise SystemExit('Expected Amiga HUNK_HEADER, no resident libraries')
assets = Path('src/panel.raw').read_bytes() + Path('src/reels.raw').read_bytes()
assets += Path("src/detail.raw").read_bytes()
length = len(assets) + 12544
offset = data.find(assets)
if offset < 8 or unpack_from('>II', data, offset-8) != (1002, length//4):
    raise SystemExit('Expected dedicated planar HUNK_DATA')
sizes = unpack_from('>'+str(count)+'I', data, 20)
matches = [i for i,n in enumerate(sizes) if n & 0x3fffffff == length//4]
if len(matches) != 1:
    raise SystemExit('Cannot uniquely locate artwork allocation')
i, = matches
if sizes[i] == length//4:
    pack_into('>I', data, 20+4*i, sizes[i] | 0x40000000)
    exe.write_bytes(data)
elif sizes[i] != length//4 | 0x40000000:
    raise SystemExit('Incompatible artwork allocation flags')
print('Verified CHIP allocation:', length, 'bytes')
