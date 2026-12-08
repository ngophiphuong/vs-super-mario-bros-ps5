# Báo cáo tổng kết — VS. Super Mario Bros. (Arcade Archives) → PS5

| | |
|---|---|
| Game gốc | Arcade Archives VS. SUPER MARIO BROS. (Switch, `010021D00812A000`, bản 1.0.2 / update v131072) |
| Gói PS5 | FPKG tự chứa **PPSA94845**, Content ID `VS0001-PPSA94845_00-VSSUPERMARIOBROS`, `contentVersion 01.000.002` |
| Tên hiển thị | `VS. Super Mario Bros. Việt Hóa Bởi PSVIETHOA.COM` |
| Upstream | [jsp244/vs-smb-recomp](https://github.com/jsp244/vs-smb-recomp) (MIT, tác giả YukiDog), commit `0331714` (v1.3.9) |
| Trạng thái | **Chạy ổn trên PS5 Pro (08/12/2026)**, user đã test và duyệt FPKG đầy đủ |
| Dữ liệu game ghi ra | `/data/gameswitch2/PPSA94845/` (`vssmb.ini`, `saves/`, `logs/`, `cache/`, `radv-shader-cache/`) |

Chữ trong game giữ nguyên tiếng Anh (user không cần Việt hoá game). Chỉ menu Tuỳ chọn của bản port là tiếng Việt.

## 1. Đã làm gì

### 1.1 Lấy ROM từ bản Switch
- `main` của Arcade Archives là trình giả lập "VSSystem" của Hamster. ROM của thùng máy **nhúng dạng gzip, không mã hoá** trong segment data của `main`.
- Cách trích:
  1. Giải exefs của NSP: hactool, titlekey lấy ở offset 0x180 của file `.tik`.
  2. `ps5/tools/rom/nso_unpack.py main main.bin` (NSO0 → ảnh bộ nhớ phẳng, lz4).
  3. `ps5/tools/rom/extract_gz.py main.bin out/` → `prom.bin` (32 KiB) + `grom.bin` (16 KiB).
  4. `ps5/tools/rom/make_nes.py prom.bin grom.bin rom/vssmb.nes` → iNES / NES 2.0 mapper 99.
- PRG+CHR có SHA-1 `b21aa940728ed80c72ee23c251c96e42cc84b2d6`, CRC32 `98e3c75a`: đúng dump MAME `suprmrio` mà upstream nhận.
- Cách này dùng được cho các game Arcade Archives NES / Vs. khác của Hamster.

### 1.2 Recomp (upstream, không sửa)
- `make recomp ROM=rom/vssmb.nes PYTHON=python`: 6502 → C, `generated/prg_8000.c` (12.156 lệnh, 261 hàm).
- Cosim 3000 khung **khớp từng bit** giữa trình thông dịch và code recomp. Khi chạy: 0 lệnh phải lùi về trình thông dịch.
- Runtime C11 của upstream (`runtime/`) dịch thẳng bằng clang của kit PS5. Không phải sửa dòng nào.

### 1.3 Frontend PS5 mới (`ps5/`, thay `frontend/sdl_main.c`)
| File | Việc |
|---|---|
| `ps5_main.c` | Vòng lặp game, xu / bắt đầu, DIP, chạy trước 1 khung, tua lại L2, 9 ô lưu, ini (`ini_version`), `vssmb_env.txt`, tìm ROM `/app0` → thư mục data, chốt chặn mirroring |
| `ps5_vk.c` + `shaders/` | Vulkan (Mesa RADV, `VK_KHR_display`), FIFO 59,94 Hz, tự chọn 4K → 1440p → 1080p; 1 pipeline: lọc nearest / mượt / sắc nét mịn, scanline, CRT, CRT cong, ảnh nền hai bên, lớp UI |
| `ps5_audio.c` | `sceAudioOut` 48 kHz stereo, luồng riêng, điều tốc độ mẫu theo độ đầy hàng đợi (như upstream) |
| `ps5_pad.c` | DualSense: rung theo hàng đợi âm thanh của game (đạp quái, đội gạch, ăn nấm, chết, Bowser rơi…), cò R2 thích ứng (chạy nhẹ; Mario lửa bắn "cạch cạch"; có sao thì rung), đèn thanh đỏ |
| `ps5_menu.c` | Menu Tuỳ chọn tiếng Việt, 6 tab: Chơi / Hình ảnh / Âm thanh / Điều khiển / Thùng máy / Hệ thống. Banner màu trời + gạch của game |
| `ps5_ui.c`, `ps5_font.c` | Lớp UI 1920×1080 vẽ bằng CPU. Font Be Vietnam Pro + PlayStation Icon Font (OFL), atlas dựng bằng `tools/make_font.py` |
| `ps5_perf.c` | Bảng thông số L3+R3 (Gọn / FPS / RAM), luồng memwatch 1 Hz → `logs/mem.csv` + `logs/perf.log` |
| `build_ps5.py` | Dịch + link + ký eboot (kit Longshot), dựng app0, `param.json` (tên, `contentVersion`), ảnh nền RGBA 960×540 |
| `tools/pc_sim.c` + `pc_compat.h` | Chạy nguyên `ps5_main.c` trên PC (tay cầm theo kịch bản, không có Vulkan) để kiểm vòng lặp game, menu, lưu, tua lại |
| `tools/ui_shots.c` + `.py` | Chụp menu và overlay trên PC để soát chữ Việt |

**Phím:**

| Nút | Tác dụng |
|---|---|
| ✕ | Nhảy |
| □ / R2 | Chạy |
| Options | Bắt đầu 1P |
| L1 | Bắt đầu 2P |
| △ / R1 / nhấn Touchpad | Bỏ xu |
| Touchpad + Options | Mở / đóng menu |
| ○ | Đóng menu |
| Giữ L2 | Tua lại |
| L3 + R3 | Bảng thông số |

Mặc định: **16:9** (vẽ thêm phần màn chơi ở hai bên, không kéo giãn), phóng số nguyên, lọc sắc nét mịn, 1 xu = 1 lượt.

## 2. Số đo trên PS5 Pro (FPKG đầy đủ, 4K 59,94 Hz) — `ps5/notes/logs_ps5/`
| | |
|---|---|
| FPS / 1% low | **59,9 / 59,5** (khoá theo màn hình) |
| Thời gian một khung | game 1,8 ms · vẽ + gửi 2,5 ms · GPU 0,16 ms · chờ vsync 12,3 ms |
| RAM | direct 13.232 MiB, trống 12.959 MiB; heap game 50 MiB; Vulkan 30 MiB |
| Âm thanh | hàng đợi 36–40 ms, 0 lần hụt |
| Shader cache | 4,1 MB trên đĩa (`radv-shader-cache`); chỉ có 1 pipeline, không cần màn chờ shader |

Không cần Tạo khung hình hay FSR: game chạy 60 fps gốc, hình 256×240.

## 3. Lỗi đã gặp và cách sửa
| Triệu chứng | Nguyên nhân | Sửa |
|---|---|---|
| Đồi cụt một nửa, ô xanh lơ lửng trên trời, mây bị cắt | `make_nes.py` ghi header iNES byte 6 = `0x30` (mirroring ngang). Thùng máy Vs. cuộn ngang nên cột vẽ trước đè lên màn đang hiện. Lỗi y hệt ở trình thông dịch → không phải lỗi recomp / GPU | Header như `runtime/romzip.c` của upstream: `4E 45 53 1A 02 02 31 69 00 00 00 00 00 05 00 00`. Thêm `ps5_main.c`: nhận ra dump đúng mà header ghi ngang thì ép mirroring dọc |
| Menu không đóng được bằng ○ (game chạy nhưng menu vẫn hiện) | Hai cờ "menu mở" (vòng lặp và module menu), đóng menu chỉ tắt một cờ | `menu_close()`, gọi trong `app_menu_close()` |
| Title ID 94844 trùng | Super Mario 3D World đã chốt 94844 cùng ngày (trên máy có thư mục data của nó) | Đổi sang **PPSA94845** |
| Chữ ◀ ▶ → không hiện | Be Vietnam Pro không có các glyph đó | Dùng ‹ › « (font có sẵn) |
| Menu tràn khung, dòng chân đè chữ | Bố cục cũ | Khung 1360×1000, hàng 50 px, dòng chân dùng font nhỏ |
| Ini / save không ghi đè được (trên PC) | `rename()` của Windows không ghi đè file có sẵn | `replace_file()`: rename lỗi thì xoá file cũ rồi rename lại |
| User thử đổi Options = mở menu | Nhầm với menu Options của trình giả lập Hamster (không có trong ROM) | Trả lại như cũ theo luật 15: Options = bắt đầu, Touchpad + Options = menu |

## 4. Dựng lại từ đầu
Cần có (không có trong repo):
- dump NSP của bạn;
- kit **Longshot PS5 builder v0.2.0** (`D:\NINTENDO SWITCH\OOT_PS5\builder\LongshotPS5Builder`; hoặc `--kit <đường dẫn>` / env `VSSMB_PS5_KIT`);
- Python 3 + Pillow (+ fontTools nếu dựng lại font);
- llvm-mingw + `mingw32-make` (để recomp);
- `fpkg-cli` (PSVIETHOA FPKG Builder).

```
# 1) ROM từ dump (xem mục 1.1) -> rom/vssmb.nes
# 2) Recomp
mingw32-make recomp ROM=rom/vssmb.nes PYTHON=python
# 3) Eboot + app0 (bản test thêm --test: hiện sẵn trang FPS)
python -I ps5/build_ps5.py                      # -> build/ps5/app0 (eboot, sce_sys, rom/, assets/)
# 4) FPKG
fpkg-cli build --source build/ps5/app0 --output <thư mục> --temp <thư mục tạm> --no-sony-sdk --preset balanced --sha256 --keep-drm --keep-version-uri --keep-required-fw --lang vi
fpkg-cli verify <file .pkg> --full
```

Phụ:
- Font: `python -I ps5/tools/make_font.py`.
- Shader: `python -I ps5/tools/make_shaders.py` (cần glslang).
- pic0/pic1: `ps5/tools/rom/make_pic.py <ảnh 3840x2160> <một file dds BC7 3840x2160 để lấy header 148 byte, vd ps5/art/sce_sys/pic0.dds> <thư mục ra>`.
- Nhạc nền `snd0.at9`: ffmpeg → wav 48 kHz → `ps5_at9.py --duration max --bitrate 120`. File gốc là nhạc Above Ground (bản m4a user đưa), file đã dựng nằm ở `ps5/art/sce_sys/snd0.at9`.
- Test nhanh không cần gói lớn: gói nhỏ (app0 bỏ `rom/` + `assets/`), rồi chép `vssmb.nes` + `backdrop_960x540.rgba` vào `/data/gameswitch2/PPSA94845/`.

## 5. Có gì trong repo / không có gì
**Có:**
- mã nguồn upstream (nguyên lịch sử) + `ps5/` (frontend, shader, tool, font OFL, header Vulkan);
- `ps5/art/` (icon từ game, ảnh nền 4K, `snd0.at9`);
- `ps5/tools/rom/` (script trích ROM);
- `ps5/notes/` (kế hoạch, log + ini từ máy);
- `NHAT_KY.md`, báo cáo này.

**Không có:**
- ROM (`rom/vssmb.nes`) và mọi thứ sinh từ ROM (`generated/`, `.gitignore` của upstream chặn);
- eboot / app0 / FPKG; dump Switch; kit PS5.

## 6. Giấy phép
- **Mã nguồn:** vs-smb-recomp MIT (YukiDog); Vulkan-Headers Apache-2.0 / MIT.
- **Font:** Be Vietnam Pro OFL; PlayStation Icon Font OFL.
- **Bản quyền:** game, ROM, icon, nhạc và ảnh thuộc chủ sở hữu tương ứng.
