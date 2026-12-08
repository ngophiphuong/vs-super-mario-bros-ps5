#!/usr/bin/env python3
"""Build VS. Super Mario Bros. for PS5: compile the runtime, the recompiled code and the PS5 frontend with the
PS5 kit's clang, link, turn the result into a signed eboot.bin and lay out the title folder (app0).

  python -I ps5/build_ps5.py [--kit <LongshotPS5Builder>] [--out <app0>] [--rom <vssmb.nes>] [--test] [--jobs N]

The kit is the Longshot PS5 builder v0.2.0 (heydemoura/PS5_Longshot release, windows-x64 zip): its tools/bin
(clang, ld.lld, llvm-nm, ps5-native-tool) and kit/ (sdk/target, libvulkan_radeon.ps5.a, link scripts, app_crt.o,
libc.prx). The link recipe follows Cloudiny's totk-ps5-recomp scripts/build_smoke.py (MIT).
"""
from __future__ import annotations

import argparse
import concurrent.futures as cf
import json
import os
import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent           # the repository
PS5 = ROOT / "ps5"
DEFAULT_KIT = Path(r"D:\NINTENDO SWITCH\OOT_PS5\builder\LongshotPS5Builder")
DEFAULT_VK_INCLUDE = PS5 / "third_party" / "vulkan"     # Vulkan-Headers (Apache-2.0 / MIT), C headers only
TITLE_ID = "PPSA94845"
CONTENT_ID = "VS0001-PPSA94845_00-VSSUPERMARIOBROS"
TITLE_NAME = "VS. Super Mario Bros. Việt Hóa Bởi PSVIETHOA.COM"
# rule 17: the package version is the game's (Arcade Archives VS. SUPER MARIO BROS. update v131072, NACP DisplayVersion 1.0.2)
GAME_VERSION = "01.000.002"

RUNTIME = ["apu", "bandwalk", "cart", "cpu", "mapper", "mem", "palette", "png", "ppu", "romzip", "sys",
           "widescreen", "allstars", "cpu816", "snesppu", "spc700"]
FRONTEND_SHARED = ["rewind"]          # frontend/ files used as they are
PS5_FILES = ["ps5_main", "ps5_vk", "ps5_audio", "ps5_pad", "ps5_ui", "ps5_menu", "ps5_perf", "ps5_font"]


def run(cmd, what, quiet=False):
    res = subprocess.run(cmd, capture_output=True, text=True)
    if res.returncode != 0:
        sys.stderr.write(f"ERROR {what} (rc={res.returncode})\n{res.stdout[-4000:]}\n{res.stderr[-4000:]}\n")
        raise SystemExit(1)
    if not quiet and res.stderr.strip():
        sys.stderr.write(res.stderr[-3000:] + "\n")
    return res


def rsp(path: Path, args) -> str:
    path.write_text("".join('"' + str(a).replace("\\", "/").replace('"', '\\"') + '"\n' for a in args), encoding="utf-8")
    return f"@{path}"


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--kit", type=Path, default=Path(os.environ.get("VSSMB_PS5_KIT", DEFAULT_KIT)))
    ap.add_argument("--vk-include", type=Path, default=DEFAULT_VK_INCLUDE)
    ap.add_argument("--out", type=Path, default=ROOT / "build" / "ps5" / "app0")
    ap.add_argument("--rom", type=Path, default=ROOT / "rom" / "vssmb.nes", help="put into app0/rom/ (the user's own dump)")
    ap.add_argument("--art", type=Path, default=None, help="folder with icon0.png pic0.dds pic1.dds snd0.at9 (pic0.png)")
    ap.add_argument("--test", action="store_true", help="test build: the FPS overlay shows from the start")
    ap.add_argument("--jobs", type=int, default=os.cpu_count() or 8)
    ap.add_argument("--only", nargs="*", help="compile only these files (by stem) and relink")
    a = ap.parse_args()

    kit, tools = a.kit / "kit", a.kit / "tools" / "bin"
    info = json.loads((kit / "kit.json").read_text())
    place = lambda s: s.replace("{kit}", str(kit))
    clang, lld, nm, native = (str(tools / n) for n in ("clang.exe", "ld.lld.exe", "llvm-nm.exe", "ps5-native-tool.exe"))
    gen = ROOT / "generated" / "prg_8000.c"
    if not gen.is_file():
        sys.exit("generated/prg_8000.c is missing: run `make recomp ROM=rom/vssmb.nes` first")

    obj_dir = ROOT / "build" / "ps5" / "obj"
    obj_dir.mkdir(parents=True, exist_ok=True)
    cflags = [place(f) for f in info["target_flags"]] + [
        "-march=znver2", "-O2", "-std=gnu11", "-ffunction-sections", "-fdata-sections", "-ffp-contract=off",
        "-Wall", "-Wno-unused-parameter", "-Wno-unused-function", "-Wno-missing-field-initializers",
        "-Wno-sign-compare", "-Wno-unused-but-set-variable", "-Wno-unused-label", "-Wno-unused-variable",
        "-isystem", str(a.vk_include), "-I", str(ROOT / "runtime"), "-I", str(ROOT / "frontend"), "-I", str(PS5),
        "-I", str(ROOT / "generated"), f'-DVSSMB_TITLE_ID="{TITLE_ID}"', "-DVSSMB_PS5=1",
    ]
    if a.test:
        cflags.append("-DVSSMB_TEST_BUILD=1")
    ver = (ROOT / "VERSION").read_text().strip() if (ROOT / "VERSION").is_file() else ""
    try:
        commit = subprocess.run(["git", "-C", str(ROOT), "rev-parse", "--short", "HEAD"], capture_output=True, text=True).stdout.strip()
    except OSError:
        commit = ""
    cflags.append(f'-DVSSMB_BUILD_ID="{commit or "local"}"')

    sources = [ROOT / "runtime" / f"{n}.c" for n in RUNTIME] + [ROOT / "frontend" / f"{n}.c" for n in FRONTEND_SHARED]
    sources += [PS5 / f"{n}.c" for n in PS5_FILES if (PS5 / f"{n}.c").is_file()] + [gen, ROOT / "generated" / "recomp_main.c"]
    objs = []

    def compile_one(src: Path):
        obj = obj_dir / (src.parent.name + "_" + src.stem + ".o")
        if a.only is None or src.stem in a.only or not obj.is_file():
            run([clang, *cflags, "-c", str(src), "-o", str(obj)], f"compile {src.name}")
        return obj

    with cf.ThreadPoolExecutor(a.jobs) as ex:
        objs = list(ex.map(compile_one, sources))
    print(f"[build] compiled {len(objs)} files")

    lk = info["link"]
    sdk_lib = kit / "sdk" / "target" / "lib"
    stubs = [str(kit / "lib" / "stubs" / n) for n in ("libSceAgc.so", "libSceAgcDriver.so")]
    elf = ROOT / "build" / "ps5" / "llvm-pie.elf"
    link_args = (["-m", "elf_x86_64", "-pie", "--eh-frame-hdr", "-z", "max-page-size=0x4000", "-mllvm", "-emulated-tls"]
                 + [place(x) for x in lk["script"]] + [place(x) for x in lk["flags"]]
                 + ["--version-script", str(kit / "link" / "native" / "app-symbols.map"), "--exclude-libs=ALL",
                    "--gc-sections", "-e", "_start", f"-Map={elf.with_suffix('.map')}", "-o", str(elf),
                    str(kit / "obj" / "app_crt.o")] + [str(o) for o in objs] + stubs
                 + [place(x) for x in lk["inputs"]] + ["--as-needed"]
                 + sorted(str(sdk_lib / f) for f in os.listdir(sdk_lib) if f.endswith(".so")) + ["--hash-style=gnu"])
    rsp_path = ROOT / "build" / "ps5" / "link.rsp"
    run([lld, rsp(rsp_path, link_args)], "link")

    exported = set((kit / "link" / "exported.txt").read_text().split())

    def undefined(kinds):
        out = run([nm, "-D", "--undefined-only", str(elf)], "nm", quiet=True).stdout
        return sorted({p[1].split("@")[0] for p in (l.split() for l in out.splitlines()) if len(p) == 2 and p[0] in kinds})

    weak = [s for s in undefined(("w", "v")) if s not in exported]
    if weak:
        run([lld, rsp(rsp_path, link_args + [f"--defsym={s}=0" for s in weak])], "relink (weak symbols)")
    missing = [s for s in undefined(("U",)) if s not in exported]
    if missing:
        sys.exit("unresolved imports (not exported by the PS5 libraries):\n  " + "\n  ".join(missing[:40]))

    out = a.out
    (out / "sce_sys").mkdir(parents=True, exist_ok=True)
    (out / "sce_module").mkdir(parents=True, exist_ok=True)
    eboot_elf = ROOT / "build" / "ps5" / "eboot.elf"
    run([native, "link", "--in", str(elf), "--out", str(eboot_elf), "--stub-dir", str(sdk_lib),
         "--stub", stubs[0], "--stub", stubs[1], "--module-sdk", "0x02000009", "--companion-sdk", "0x08050001",
         "--file-name", "eboot.elf"], "ps5-native-tool link")
    run([native, "self", "--sign", "--in", str(eboot_elf), "--out", str(out / "eboot.bin"), "--magic", "0x1D3D154F"],
        "ps5-native-tool self --sign")
    insp = run([native, "self", "--inspect", "--file", str(out / "eboot.bin")], "inspect", quiet=True).stdout
    print("\n".join(l for l in insp.splitlines() if "integrity" in l.lower() or "size" in l.lower())[:600])

    shutil.copy2(kit / "title" / "sce_module" / "libc.prx", out / "sce_module" / "libc.prx")
    param = json.loads((kit / "title" / "sce_sys" / "param.json").read_text(encoding="utf-8-sig"))
    param.update({"titleId": TITLE_ID, "conceptId": TITLE_ID[4:], "contentId": CONTENT_ID, "applicationDrmType": "standard",
                  "contentVersion": GAME_VERSION, "masterVersion": "01.00"})
    langs = ["en-US", "en-GB", "ja-JP", "fr-FR", "de-DE", "es-ES", "it-IT", "vi-VN"]
    param["localizedParameters"] = {"defaultLanguage": "en-US", **{l: {"titleName": TITLE_NAME} for l in langs}}
    param.setdefault("pubtools", {})["loudnessSnd0"] = "-28.00"
    (out / "sce_sys" / "param.json").write_text(json.dumps(param, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    art = a.art or (PS5 / "art" / "sce_sys")
    for n in ("icon0.png", "pic0.dds", "pic1.dds", "pic0.png", "snd0.at9"):
        if (art / n).is_file():
            shutil.copy2(art / n, out / "sce_sys" / n)
    # the picture beside the game: the 4K wallpaper as raw RGBA 960x540 (read straight into the backdrop texture)
    wall = PS5 / "art" / "src" / "wall_4k_chromethemer.jpg"
    if wall.is_file():
        from PIL import Image
        (out / "assets").mkdir(exist_ok=True)
        im = Image.open(wall).convert("RGBA").resize((960, 540), Image.LANCZOS)
        (out / "assets" / "backdrop_960x540.rgba").write_bytes(im.tobytes())
    if a.rom and a.rom.is_file():
        (out / "rom").mkdir(exist_ok=True)
        shutil.copy2(a.rom, out / "rom" / "vssmb.nes")
    lic = out / "licenses"
    lic.mkdir(exist_ok=True)
    shutil.copy2(ROOT / "LICENSE", lic / "vs-smb-recomp_LICENSE.txt")
    for f in (PS5 / "third_party").glob("**/*LICENSE*") if (PS5 / "third_party").is_dir() else []:
        shutil.copy2(f, lic / f.name)
    size = (out / "eboot.bin").stat().st_size
    print(f"[ok] {out / 'eboot.bin'} ({size / 1048576:.1f} MiB), title {TITLE_ID}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
