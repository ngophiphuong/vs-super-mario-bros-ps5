# Arcade Archives VS. SUPER MARIO BROS. → PS5 — kế hoạch (cập nhật 08/12/2026)

User chốt 08/12: **làm theo skill** (lấy recomp có sẵn trên GitHub làm upstream), **KHÔNG Việt hoá chữ trong game**.
Menu Tuỳ chọn của bản port vẫn tiếng Việt (luật 4a của skill).

## 1. Dump (`D:\NINTENDO SWITCH\Arcade Archives VS SUPER MARIO BROS\`)
| File | Title ID | Ghi chú |
|---|---|---|
| `...[010021D00812A000][v0].nsp` (70 MB) | 010021D00812A000 | SDK 3.5.0, master key 0x2 |
| `...[010021D00812A800][v131072].nsp` (20 MB) | update v131072 | exefs + romfs patch (BKTR, chưa giải — không cần) |

- `main` của Hamster = bộ giả lập "VSSystem" (khung Gawa_NX, NVN, xếp hạng NEX). `subsdk0` = trình dịch GLSL NVIDIA.
- **ROM nhúng gzip, không mã hoá, trong segment data của `main`** → `scripts\nso_unpack.py` + `scripts\extract_gz.py`:
  `prom.bin` 32 KiB + `grom.bin` 16 KiB (base và update giống hệt).
- `scripts\make_nes.py` đóng thành iNES mapper 99 → `ref\vs-smb-recomp\rom\vssmb.nes`.
  **SHA-1 PRG+CHR = `b21aa940728ed80c72ee23c251c96e42cc84b2d6`, CRC32 `98e3c75a` = đúng dump MAME `suprmrio`**
  mà upstream nhận.
- Cách trích ROM này dùng được cho các game Arcade Archives NES/VS khác của Hamster.

## 2. Upstream: `jsp244/vs-smb-recomp` (clone ở `ref\vs-smb-recomp`, commit `0331714`, release v1.3.9 23/11/2026)
- **MIT**, tác giả YukiDog, 55 commit, lịch sử sạch (chỉ commit của tác giả) → đẩy được lịch sử upstream.
- Recompiler Python `recomp/recomp.py` (6502 → C, phẳng 32 KiB, dò bảng nhảy JumpEngine) + runtime C11 thuần
  (`runtime/`: cpu fallback, ppu dot-based, apu, mapper 99, xu/DIP, bảng màu RP2C04-0004, widescreen 16:9 thật,
  All-Stars tuỳ chọn) + frontend SDL2 (`frontend/sdl_main.c` 3.100 dòng: menu tab, CRT/scanline, save state, rewind, updater).
- **Đã chạy trên PC (08/12)**, llvm-mingw + `mingw32-make`:
  - `make recomp`: 12.156 lệnh, 261 hàm → `generated/prg_8000.c` (1,6 MB);
  - `tests/cosim.py --frames 3000`: **3000 khung khớp từng bit** giữa interpreter và code recomp;
  - headless `--recomp`: **0 lệnh phải chạy interpreter**; ảnh `tmp\shots\play.png` vào 1-1 đúng màu.
  - Chưa dựng bản SDL2 có cửa sổ (máy chưa có SDL2 dev; không cần cho PS5).

## 3. Port PS5 — việc phải làm
Runtime (`runtime/*.c` + `generated/`) là C thuần, dịch thẳng bằng clang của kit cho target `x86_64-sie-ps5`. Chỉ phải viết
**frontend PS5 mới** thay `frontend/sdl_main.c` (SDL_Renderer 2D, D3D11 sync, updater HTTP: không dùng trên PS5).

- Toolchain: kit Longshot có sẵn `D:\NINTENDO SWITCH\OOT_PS5\builder\LongshotPS5Builder\` (clang LLVM 23, ld.lld, sdk/target
  với stub `libSceVideoOut/libScePad/libSceAudioOut/libSceUserService/libSceSystemService/libkernel`, `libvulkan_radeon.ps5.a`).
  Mẫu lớp PS5: `kit\src\host\ps5\platform.c` (pad, rung, audio), `hos_sdl_ps5.c`, `win32_ps5.c` (thư mục data, luật 2).
- Hình: Vulkan qua `libvulkan_radeon` (như mọi dự án trước): texture 256×240 (hoặc 512×240 widescreen) → swapchain 1080p/4K,
  1 fragment shader làm nearest/sharp/scanline/CRT (thay các pass SDL_Renderer). Cache shader theo luật 13 (`MESA_SHADER_CACHE_DIR`).
- Âm thanh: `sceAudioOut` 48 kHz stereo (APU upstream đã ra 48 kHz).
- DualSense: ✕/○ theo bố cục PS (đổi được), Touchpad+Options mở menu, Create = bỏ xu, Options = 1P start; rung khi chết/ăn nấm
  (dò RAM SMB: `$000E` trạng thái người chơi), cò R2 = chạy (B) nhẹ, nhả hẳn ở màn tiêu đề/menu. Icon nút lấy từ kho
  `assets/ps_icons/` của skill.
- Menu Tuỳ chọn tiếng Việt: viết lại phần vẽ của `frontend/ui.c` với font có dấu (font upstream chỉ ASCII 5×7). Dùng
  ImGui + Roboto/Noto như các game trước hoặc bitmap dựng từ TTF. Tab: Chơi / Hình ảnh / Âm thanh / Điều khiển / Thùng máy
  (DIP: số xu, số mạng, mạng thưởng, đồng hồ nhanh, mạng sau khi chơi tiếp) / Overlay. Banner tên game; logo PSVIETHOA chỉ cần
  nếu có màn chờ shader (gần như không có).
- Overlay FPS + tab RAM (luật 14, L3+R3), `logs/mem.csv`, `perf.log`.
- Dữ liệu ghi: `/data/gameswitch2/<PPSA>/` → `vssmb.ini`, `vssmb_*.sav` (save state, bảng điểm), `logs/`. Title ID ghi cứng.
- ROM: gói kèm `/app0/rom/vssmb.nes` (dựng từ dump của user lúc build, giống các game trước gói romfs); test nhanh đọc từ
  `/data/gameswitch2/<PPSA>/rom/` trước.
- Bỏ: updater/HTTP, file dialog, chuột, chọn độ phân giải cửa sổ. Tạo Khung Hình: Tắt (game 60 fps). FSR: không.
- Giữ tuỳ chọn All-Stars (cần ROM SNES của user) — hỏi user có muốn không.

## 4. Cần user chốt
1. Title ID: đề xuất **PPSA94845** (948xx đã dùng tới 94843).
2. Tên hiển thị: "VS. Super Mario Bros. Việt Hóa Bởi PSVIETHOA.COM" (theo luật 4, dù không dịch chữ trong game)?
3. Có cần đồ hoạ/nhạc All-Stars không (cần ROM SNES Super Mario All-Stars của user)?
4. Content ID, ảnh icon0/pic: hỏi khi đóng FPKG.

## 5. Nhật ký
- 08/12 lần 1: giải dump, tìm ra ROM gzip trong main, khảo sát nesrecomp/retrocast (không có VS System).
- 08/12 lần 2 (user: "đọc skill ngta làm sao m làm v"): tìm được upstream `jsp244/vs-smb-recomp`, ROM khớp hash, recomp +
  cosim 3000 khung OK trên PC. Xem kit Longshot làm nền PS5. Bước tiếp: chốt PPSA → viết frontend PS5 → eboot test homebrew.
- File: `tmp\` 255 MB (NCA, exefs, romfs, elf, ROM, ảnh), `ref\` 83 MB.
