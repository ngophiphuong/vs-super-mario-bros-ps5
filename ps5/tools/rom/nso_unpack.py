# Giai nen NSO0 -> anh bo nho phang (text|rodata|data) + in thong tin segment
import sys, struct, lz4.block
src, dst = sys.argv[1], sys.argv[2]
b = open(src, 'rb').read()
assert b[:4] == b'NSO0'
flags = struct.unpack_from('<I', b, 0xC)[0]
segs = []
for i in range(3):
    foff, moff, size = struct.unpack_from('<III', b, 0x10 + i*0x10)
    csize = struct.unpack_from('<I', b, 0x60 + i*4)[0]
    segs.append((foff, moff, size, csize))
bss = struct.unpack_from('<I', b, 0x3C)[0]
end = max(m + s for _, m, s, _ in segs)
img = bytearray(end)
for i, (foff, moff, size, csize) in enumerate(segs):
    raw = b[foff:foff+csize]
    data = lz4.block.decompress(raw, uncompressed_size=size) if flags & (1 << i) else raw
    img[moff:moff+size] = data
    print(f"{['text','rodata','data'][i]}: mem 0x{moff:x} size 0x{size:x}")
print(f"bss 0x{bss:x}; image 0x{end:x}")
open(dst, 'wb').write(img)
