# Dong prom.bin + grom.bin (trich tu main cua Arcade Archives) thanh iNES mapper 99 (Vs. System)
import sys, hashlib
prg = open(sys.argv[1], 'rb').read(); chr_ = open(sys.argv[2], 'rb').read()
assert len(prg) == 0x8000 and len(chr_) == 0x4000
# NES 2.0 nhu runtime/romzip.c cua upstream: mapper 99, mirroring DOC (0x31 - may VS cuon ngang, 0x30 lam game
# ve cot sap toi de len man dang hien: doi cut, o xanh lo lung), Vs. System, PPU RP2C04-0004 (byte 13 = 5)
h = bytes([0x4E, 0x45, 0x53, 0x1A, 2, 2, 0x31, 0x69, 0, 0, 0, 0, 0, 0x05, 0, 0])
assert hashlib.sha1(prg + chr_).hexdigest() == 'b21aa940728ed80c72ee23c251c96e42cc84b2d6', 'khong phai dump suprmrio'
open(sys.argv[3], 'wb').write(h + prg + chr_)
print('OK', sys.argv[3])
