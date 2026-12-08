# Trich moi khoi gzip nhung trong anh bo nho NSO -> thu muc out
import sys, zlib, os, hashlib
src, out = sys.argv[1], sys.argv[2]
os.makedirs(out, exist_ok=True)
d = open(src, 'rb').read()
i = d.find(b'\x1f\x8b\x08')
while i != -1:
    try:
        flg = d[i+3]; p = i + 10; name = f'blob_{i:x}'
        if flg & 4: p += 2 + int.from_bytes(d[p:p+2], 'little')
        if flg & 8:
            e = d.index(b'\0', p); name = d[p:e].decode('latin1'); p = e + 1
        z = zlib.decompressobj(-15); data = z.decompress(d[p:p+0x200000])
        if z.eof:
            open(os.path.join(out, name), 'wb').write(data)
            print(f'0x{i:x}\t{name}\t{len(data)}\t{hashlib.sha1(data).hexdigest()}')
    except Exception as ex:
        pass
    i = d.find(b'\x1f\x8b\x08', i + 1)
