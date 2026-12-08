# pic0/pic1 for sce_sys: 3840x2160 BC7 (DX10 format 98, no mips), from the Star-Crossed World 4K wallpaper (no logo).
#   python -I make_pic.py <wallpaper 3840x2160> <a 3840x2160 BC7 dds whose 148-byte header to reuse> <out sce_sys>
import sys
import etcpak
from PIL import Image

src, hdr_from, out_dir = sys.argv[1], sys.argv[2], sys.argv[3]
im = Image.open(src).convert('RGB')
if im.size != (3840, 2160):
    im = im.resize((3840, 2160), Image.LANCZOS)
im.save(out_dir + '/pic0.png', optimize=True)
hdr = open(hdr_from, 'rb').read(148)
assert hdr[:4] == b'DDS ' and hdr[84:88] == b'DX10', 'header is not a DX10 dds'
data = etcpak.compress_bc7(im.convert('RGBA').tobytes(), 3840, 2160, None)
assert len(data) == 3840 * 2160, len(data)
for n in ('pic0', 'pic1'):
    with open(f'{out_dir}/{n}.dds', 'wb') as f:
        f.write(hdr + data)
print('ok', len(hdr) + len(data))
