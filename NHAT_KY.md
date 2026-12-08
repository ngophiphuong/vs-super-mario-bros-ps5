# Nhật ký — VS. Super Mario Bros. → PS5 (PPSA94845)

Kế hoạch chung: `KE_HOACH_PS5.md`. Mã nguồn: `src\` (nhánh `ps5`, upstream jsp244/vs-smb-recomp MIT). Frontend PS5: `src\ps5\`.

## 08/12/2026

### Đã xong
- **ROM:** lấy từ main của Arcade Archives (gzip trong segment data) → `src\rom\vssmb.nes`, SHA-1 b21aa940… = MAME `suprmrio`. Recomp 6502 → C: cosim 3000 khung khớp từng bit.
- **Art** `art\sce_sys\`:
  - icon lấy từ game;
  - pic0/pic1 dựng từ ảnh nền 4K chromethemer;
  - snd0.at9 dựng từ file m4a của user; bản nghe thử ở `art\snd0_preview.wav`.
- **Frontend PS5** `src\ps5\`:
  - `ps5_vk` (Vulkan VK_KHR_display, FIFO, 1 pipeline có lọc / CRT / nền / UI);
  - `ps5_audio` (sceAudioOut, có điều tốc độ mẫu);
  - `ps5_pad` (rung theo âm thanh game, cò R2 thích ứng);
  - `ps5_ui` + `ps5_font` (Be Vietnam Pro + icon PS);
  - `ps5_perf` (memwatch 1 Hz, `logs/mem.csv` + `perf.log`, overlay Gọn / FPS / RAM);
  - `ps5_menu` (menu tiếng Việt, 6 tab: Chơi / Hình ảnh / Âm thanh / Điều khiển / Thùng máy / Hệ thống; đã bỏ mục độ trễ âm thanh vì là mục kiểu PC);
  - `ps5_main` (vòng lặp game, bỏ xu / bắt đầu, chạy trước 1 khung, tua lại L2, lưu 9 ô, ini, env, backdrop).
- **Phím tắt (luật 15):** Touchpad + Options = menu; L3 + R3 = bảng thông số; Touchpad nhấn riêng = bỏ xu (tính lúc nhả).
- **Dữ liệu game ghi ra:** `/data/gameswitch2/PPSA94845/` gồm `vssmb.ini`, `saves/`, `logs/`, `cache/`, `radv-shader-cache/` (MESA_SHADER_CACHE_DIR đặt trước khi gọi vkp_init), `vssmb_env.txt`.
- **Build:** `python -I ps5/build_ps5.py --test` → `src\build\ps5\app0\` (eboot 20,6 MiB, integrity valid, không thiếu import).
- **Kiểm chữ Việt trên PC:** `ps5/tools/ui_shots.c` + `ui_shots.py` → `tmp\ui_shots\*.png`. Đã sửa:
  - menu tràn khung;
  - dòng chân đè chữ;
  - glyph ◀ ▶ → thiếu trong font → đổi sang ‹ › «.

### Chạy thử trên PC (pc_sim) — xong
- `ps5/tools/pc_sim.c` + `pc_compat.h` chạy nguyên `ps5_main.c` với tay cầm theo kịch bản. Kết quả:
  - bỏ xu → CREDIT 01 → OPTIONS → WORLD 1-1;
  - chạy, nhảy, chết, trừ mạng;
  - menu Touchpad + Options mở / đóng;
  - lưu ô 1 ok;
  - tua L2 quay về trước lúc chết.
- **RAM của bản VS:**
  - `$770` = 0 tiêu đề / demo, 1 đã có xu, 2 đang chơi (ngữ cảnh rung / cò chỉ tính khi = 2);
  - `$0E` = 8 chơi, 11 chết.
- Bản test cuối: `src\build\ps5\app0\` (eboot 20,6 MiB, valid). Đã xoá `tmp\smoke_app0` (25 MB, bản smoke cũ) và ảnh PPM tạm của sim.

### Bước tiếp
1. Báo user: cần test trên máy thật. Game là title mới nên phải cài gói → chờ user bảo "build fpkg" rồi mới dựng FPKG test (khoảng 25 MB); user tự cài.
2. Khi test cần đọc: klog và `/data/gameswitch2/PPSA94845/logs/vssmb.log`, `mem.csv`, `perf.log`. Mỗi lần kéo về qua FTP phải xin phép trước.
3. Không đóng gói share khi user chưa nói.

### Đổi Title ID → PPSA94845 (08/12, user chốt "đổi sang ppsa khác ko trùng")
- PPSA94844 đã thuộc Super Mario 3D World + Bowser's Fury (phiên khác chốt cùng ngày; trên máy có `/data/gameswitch2/PPSA94844` của 3D World). Không đụng gì vào thư mục đó.
- Đã đổi: `build_ps5.py`, `ps5_app.h`, KE_HOACH, nhật ký, skill `du-an.md` (chỉ hàng VS SMB). Content ID: `VS0001-PPSA94845_00-VSSUPERMARIOBROS`.

### Test trên máy — gói nhỏ + dữ liệu trên FTP (08/12)
- **Đã đẩy lên máy** (tên tạm → kiểm cỡ + SHA-256 → đổi tên), vào `/data/gameswitch2/PPSA94845/`:
  - `vssmb.nes` 49168 B, sha256 ae26c8ec…;
  - `backdrop_960x540.rgba` 2073600 B, sha256 e89ce759….
- **Gói nhỏ** (eboot + sce_sys + sce_module + licenses, KHÔNG có rom/assets; game đọc 2 file trên từ thư mục data):
  - file `pkg\VS0001-PPSA94845_00-VSSUPERMARIOBROS-A0100-V0100.pkg`, 41,4 MB;
  - SHA-256 8887554168C4AA8E05FF11B320C4855C034FF84B1A915A7648C6F58F832A68E9;
  - `fpkg-cli verify --full` qua 10/10.
- Chỗ dựng gói: `pkg\small_app0\`.
- **Chờ user cài và test.** Sau đó đọc qua FTP (xin phép trước): `logs/vssmb.log`, `logs/mem.csv`, `logs/perf.log`.

### Lỗi hình test 1 trên máy: đồi cụt nửa, ô xanh lơ lửng (08/12) — ĐÃ SỬA
- **Nguyên nhân:** `scripts/make_nes.py` ghi header iNES byte 6 = `0x30` (mirroring NGANG). Thùng máy VS cuộn ngang nên cần mirroring dọc. Với header sai, hai nametable trùng nhau → cột game vẽ trước đè lên màn đang hiện. Lỗi có ở cả upstream headless (thông dịch = recomp), không phải lỗi recomp, PS5 hay frontend.
- **Sửa:**
  - header như `runtime/romzip.c` của upstream: `4E 45 53 1A 02 02 31 69 00 00 00 00 00 05 00 00`;
  - `ps5_main.c` load_rom: dump đúng VS SMB mà header ghi mirroring ngang thì ép mirroring dọc (có log).
- **Đã kiểm:** headless frame 720 và pc_sim (ROM cũ + chốt chặn) đều ra 1-1 đúng.
- **Máy:** đã đẩy `vssmb.nes` mới đè file cũ (sao lưu `tmp\ps5_backup\vssmb.nes.old_header30`), sha256 198590bb….
- **Luật 17:** `contentVersion` = `01.000.002` (NACP DisplayVersion 1.0.2 của update v131072), đặt trong `build_ps5.py`; menu Hệ thống ghi "bản 1.0.2".
- **Gói mới:** `pkg\VS0001-PPSA94845_00-VSSUPERMARIOBROS-A0100-V0100.pkg`, 41,4 MB, SHA-256 D084DADD…A85A, verify 10/10. Gói cũ đã xoá (41 MB), cùng `tmp\hillcmp`.

### Test 2: menu không đóng bằng ○, Options không mở menu, muốn 16:9 (08/12) — ĐÃ SỬA
- **○ không đóng menu:** có 2 cờ "menu mở" (`menu_open_` trong ps5_main và `open_` trong ps5_menu). app_menu_close chỉ tắt cờ thứ nhất → game chạy nhưng menu vẫn vẽ. Thêm `menu_close()`, gọi trong app_menu_close.
- **Options:** user muốn Options mở menu Tuỳ chọn (như + mở menu Arcade Archives trên Switch) → khác luật 15 chung, chỉ áp cho game này.
  - Options (riêng hoặc kèm Touchpad) = mở / đóng menu;
  - R1 = bắt đầu 1P, L1 = 2P;
  - △ / nhấn Touchpad = bỏ xu.
- **16:9 mặc định** (`aspect = 2`, màn rộng vẽ thêm phần màn chơi hai bên). Ini có `ini_version` (2); file cũ không có khoá → tự chuyển aspect sang 16:9 một lần.
- Ghi ini / save qua `replace_file` (rename lỗi thì xoá rồi rename lại).
- **pc_sim đã kiểm:** R1 bắt đầu; Options mở, ○ đóng, Options mở, Options đóng; ini cũ → 16:9 (342x240 phủ 3840x2160).
- **Gói:** cùng tên, SHA-256 152CC0B1…AF2C, verify 10/10, contentVersion 01.000.002. Trên máy KHÔNG đổi gì thêm: ROM đã sửa từ test 1; ini của user sẽ tự nâng lên 16:9 khi mở game.

### Test 3: user trả Options về như cũ (08/12)
- User nhầm: "Options menu" họ nhớ là menu của trình giả lập Hamster (Arcade Archives), không có trong ROM. User chọn: **trả Options cũ**, chỉ giữ bản sửa lỗi menu không đóng được.
- Phím quay về luật 15: Options = bắt đầu 1P; Touchpad + Options = mở / đóng menu; △ / R1 / nhấn Touchpad = bỏ xu; L1 = 2P. Vẫn giữ: ○ đóng menu (fix menu_close) và 16:9 mặc định.
- pc_sim đã kiểm lại đủ. Gói cùng tên dựng lại, verify 10/10, contentVersion 01.000.002.

### FPKG đầy đủ (08/12) — user: "ổn áp, đóng fpkg lớn"
- Bản chính thức (không `--test`: bảng FPS mặc định ẩn). Gói tự chứa: `rom/vssmb.nes` (header 0x31 đã sửa) + `assets/backdrop_960x540.rgba`.
- File `pkg\full\VS0001-PPSA94845_00-VSSUPERMARIOBROS-A0100-V0100.pkg`, 41,5 MB.
- SHA-256 8059FBCF59E34E1249C5EC924B327A6941F0892925BE4921505DBF638459180A; verify --full 10/10; contentVersion 01.000.002.
- Giữ gói nhỏ `pkg\` (bản test chạy tốt gần nhất).
- Trên máy, `/data/gameswitch2/PPSA94845/` còn `vssmb.nes` + `backdrop_960x540.rgba` (gói lớn không cần nữa) cùng save / ini / logs của user. Chỉ dọn khi user cho phép.
- Chưa đóng gói share (RAR) vì user chưa yêu cầu.
- Dọn máy (08/12, user bảo): đã xoá `/data/gameswitch2/PPSA94845/vssmb.nes` (48 KB) + `backdrop_960x540.rgba` (2 MB). Trước khi xoá đã kiểm khớp byte với bản trên PC. Giữ `saves/` (vssmb.state1), `vssmb.ini`, `logs/`, `cache/`, `radv-shader-cache/` (gói lớn dùng chung).
