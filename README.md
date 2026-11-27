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

- `install.sh` — build + install for a kernel (`./install.sh [kver]`, `--uninstall`). Re-run after **every** kernel upgrade, otherwise the stock (crashing) module comes back.
- `tests/gltest.c` — headless EGL/GLES test (`gcc -o tests/gltest tests/gltest.c -lEGL -lGLESv2`, then `tests/gltest /dev/dri/by-path/pci-0000:08:00.0-render`).
- `tools/nvpeek.py` — read-only BAR0 register peek (`sudo python3 -I tools/nvpeek.py 0 2240c`).

Using the GPU: it renders only (no outputs). Run apps with `DRI_PRIME=1 <app>`.
If a boot ever goes wrong: add `module_blacklist=nouveau` to the kernel command line.

## Not done

- Reclocking: GPU runs at 270/324 MHz (core/mem) vs 625/900 MHz max. nouveau sets
  `allow_reclock = false` for all Fermi; enabling needs risky on-hardware work (DDR3 path).
- Vulkan: NVK does not support Fermi.
- Video decode (VP5): needs firmware extracted from NVIDIA's proprietary driver — excluded.
- Untested: S3 suspend/resume, PRIME in a real desktop session (machine is TTY-only).
- Upstream: patches are not sent; they need your `Signed-off-by` and a split into 3 commits
  for `nouveau@lists.freedesktop.org` / `dri-devel@lists.freedesktop.org`.
