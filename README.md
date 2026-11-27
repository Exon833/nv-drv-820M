# nouveau fixes for GeForce 820M (GF117M, Fermi, Dell Inspiron 3543)

Fully open-source stack: patched `nouveau.ko` + Mesa `nvc0` (GL 4.3 / GLES 3.1).
No NVIDIA firmware or blobs are used (Fermi GR/PMU microcode is nouveau's own).

## Bugs found and fixed (`patches/combined.diff`, against Linux 7.3.6)

| # | File | Symptom on this laptop | Cause |
|---|------|------------------------|-------|
| 1 | `nvkm/subdev/devinit/gf100.c` | Kernel oops at boot: divide error in `gf117_gr_init_zcull`; VRAM shown as `-1159778304 MiB` (=`0xBADF3000`, a PRIVRING fault value) | `gf100_devinit_preinit()` still treats `nvkm_devinit_disable()` as returning a disabled-engine mask; it now always returns 0. So on display-less GPUs it probes VGA CRTC regs, the fault value reads as "already POSTed", devinit is skipped and the whole GPU is uninitialised. Affects GF1xx/GM107/GM200/GV100 without a display engine. |
| 2 | `nouveau_drm.c` | `failed to create ce channel, -22`; buffer moves fall back to M2MF | CE channel is always created `priv=true`, but only Kepler+ RAMFCs support privileged channels. Affects every pre-Kepler GPU. |
| 3 | `nvkm/engine/gr/gf117.c` | Transform feedback with 2+ pause/resume cycles overwrites earlier data (`0 1 2 3 8 9 10 11` instead of `0..11`); PRIVRING fault at `0x50405c` | GF117 has a PPC (Kepler-style); TPC+0x05c (`TFB_UNFUCKUP_OFFSET_QUERIES` in envytools rnndb) does not exist on it. Use the Kepler hook (PPC+0x018). |

Verified on hardware: GL draw + TFB tests pass, runtime PM cycles through D3cold and
back with re-POST, `rmmod`/`insmod` clean, no oops/WARN.

## Layout

- `install.sh` — build + install for a kernel (`./install.sh [--with-nonfree] [kver]`, `--uninstall`). Re-run after **every** kernel upgrade, otherwise the stock (crashing) module comes back.
- `tests/gltest.c` — headless EGL/GLES test (`gcc -o tests/gltest tests/gltest.c -lEGL -lGLESv2`, then `tests/gltest /dev/dri/by-path/pci-0000:08:00.0-render`).
- `tests/videotest.sh` — VA-API decode test (needs `ffmpeg`, the non-free firmware): H.264 must be bit-exact vs software, MPEG-2 ≥ 45 dB PSNR.
- `tools/nvpeek.py` — read-only BAR0 register peek (`sudo python3 -I tools/nvpeek.py 0 2240c`).
- `tools/extract_vp5_fw.py` — extracts the 3 GF117 video firmware blobs from NVIDIA's `nv-kernel.o`, hash-checked.

## Optional non-free part: hardware video decoding

The only proprietary piece this GPU needs is the microcode for its video engines
(MSVLD/MSPDEC/MSPPP). `./install.sh --with-nonfree` (or answering `y` at the prompt):

1. downloads `NVIDIA-Linux-x86_64-325.15.run` from NVIDIA and checks its SHA-256 (same pin as AUR `nouveau-fw`);
2. unpacks only `kernel/nv-kernel.o` from the xz payload — NVIDIA's installer is never executed;
3. extracts `nvd7_fuc084/085/086`, rejecting anything not matching pinned hashes;
4. installs just those 3 files to `/usr/lib/firmware/nouveau/`. NVIDIA's PGRAPH firmware is deliberately
   **not** installed, so GR keeps using nouveau's open microcode.

Result (VA-API via Mesa): MPEG-2, VC-1, H.264 (CBP/Main/High). Tested: H.264 High bit-exact over
90 frames, MPEG-2 50.4 dB; without the firmware the same test fails (`msvld: unable to load firmware data`).
The firmware is never committed here (`firmware/` is git-ignored).

Using the GPU: it renders only (no outputs). Run apps with `DRI_PRIME=1 <app>`.
If a boot ever goes wrong: add `module_blacklist=nouveau` to the kernel command line.

## Not done

- Reclocking: GPU runs at 270/324 MHz (core/mem) vs 625/900 MHz max. nouveau sets
  `allow_reclock = false` for all Fermi; enabling needs risky on-hardware work (DDR3 path).
- Vulkan: NVK does not support Fermi.
- Untested: S3 suspend/resume, PRIME in a real desktop session (machine is TTY-only).
- Upstream: patches are not sent; they need your `Signed-off-by` and a split into 3 commits
  for `nouveau@lists.freedesktop.org` / `dri-devel@lists.freedesktop.org`.
