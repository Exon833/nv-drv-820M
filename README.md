# nouveau fixes for GeForce 820M (GF117M, Fermi, Dell Inspiron 3543)

Open-source stack: patched `nouveau.ko` + Mesa `nvc0` (GL 4.3 / GLES 3.1, VA-API).
No proprietary blobs: GR/PMU/CE microcode is nouveau's own, and hardware video decoding is done
by the Intel iGPU's open driver (see below). Optional reclocking to the VBIOS maximum (624/900 MHz)
is included.

## Bugs found and fixed (`patches/combined.diff`, against Linux 7.3.6)

| # | File | Symptom on this laptop | Cause |
|---|------|------------------------|-------|
| 1 | `nvkm/subdev/devinit/gf100.c` | Kernel oops at boot: divide error in `gf117_gr_init_zcull`; VRAM shown as `-1159778304 MiB` (=`0xBADF3000`, a PRIVRING fault value) | `gf100_devinit_preinit()` still treats `nvkm_devinit_disable()` as returning a disabled-engine mask; it now always returns 0. On display-less GPUs it probes VGA CRTC regs, the fault value reads as "already POSTed", devinit is skipped. Affects GF1xx/GM107/GM200/GV100 without a display engine. |
| 2 | `nouveau_drm.c` | `failed to create ce channel, -22`; buffer moves fall back to M2MF | CE channel is always created `priv=true`, but only Kepler+ RAMFCs support privileged channels. Affects every pre-Kepler GPU. |
| 3 | `nvkm/engine/gr/gf117.c` | Transform feedback with 2+ pause/resume cycles overwrites earlier data (`0 1 2 3 8 9 10 11` instead of `0..11`); PRIVRING fault at `0x50405c` | GF117 has a PPC (Kepler-style); TPC+0x05c (`TFB_UNFUCKUP_OFFSET_QUERIES` in envytools rnndb) does not exist on it. Use the Kepler hook (PPC+0x018). |
| 4 | `nvkm/subdev/bios/vmap.c` | Every clock state rejected: `max_volt` computed as 0 µV | `max2` (header offset 0xc) is read when the *entry* length ≥ 0xc instead of the *header* length. This VBIOS has a 10-byte header, so byte 2 of entry 0 (`0x30`) becomes a bogus limit id mapping to 0 V. Affects any VBIOS with a short v0x20 voltage-map header. |
| 5 | `nvkm/subdev/clk/gf100.c` | Fermi reclocking hard-disabled; memory clock shown as 324 MHz even after reclocking | Opt-in via `nouveau.config=NvAllowReclock=1` (default off). GF117 selects mclk the GK104 way (`0x1373f4`, refpll with fractional N); read it that way. |
| 6 | `nvkm/subdev/therm/gf119.c` | No GPU temperature in hwmon/`sensors` | GF117 leaves fuse `0x1a8` at 0, so the sensor was hidden, but PTHERM shows it enabled and hardware-calibrated; `0x20400` tracks load (45→53 °C). |
| 7 | `nvkm/subdev/volt/gf117.c` | `volt: couldn't set …uv`, so no reclocking | The regulator is PWM-driven (VBIOS volt v0x50, DCB `VID_PWM` = GPIO 11, muxed to PWM generator 0 at `0xe114/0xe118`). Polarity measured thermally (duty ↑ = V ↑); VBIOS period kept, range clamped to 0.90–1.15 V. GK104's PWM unit doesn't exist here (writes are dropped). |
| 8 | `nvkm/subdev/pmu/gf119.c`, `engine/device/base.c` | (missing) no PMU, so no memx; GK104 RAM code oopsed in `nvkm_memx_init` | GF117 has a rev-4 PMU falcon like GF119; wire it up (opt-in with reclocking). |
| 9 | `nvkm/subdev/fb/ramgf100.c` | Fermi memory reclock rejects this VBIOS (rammap v0x11) and replays hard-coded GDDR5 timings | GF117's live FBPA timing registers equal VBIOS timing entry 9 (11/11) in GK104 layout, so with reclocking enabled GF117 uses the table-driven GK104 DDR3 code. |
| 10 | `nvkm/subdev/fb/ramgk104.c` | Dry run programmed refpll for ~25 MHz instead of 405 | Fermi-format (v0x40) PLL tables list refpll *output targets* where v0x50 lists its input; an input outside the PLL's own 25–75 MHz input range can't be one, so use the crystal. No effect on Kepler tables. |

## Tests (all run on this laptop)

| Test | What it proves | Result |
|------|----------------|--------|
| `tests/gltest.c` (`gcc -o tests/gltest tests/gltest.c -lEGL -lGLESv2`) | GR draws correctly; TFB 2× pause/resume; `--bench` = ALU fill + blit bandwidth | pass; 32.2 Mpix/s, 4.81 GB/s at boot clocks |
| `tests/videotest.sh` | VA-API (Intel iGPU, i965) H.264 bit-exact vs software, MPEG-2 ≥ 45 dB | pass (72.7 dB) |
| `tests/primetest.sh` | Wayland compositor on Intel; `DRI_PRIME=1` client renders on NVD7 and its frames reach the screen | pass |
| `tests/suspendtest.sh` | S3 with dGPU in D3cold and with dGPU awake; GL + video after resume, clean log | pass (also at full clocks) |
| `tests/reclocktest.sh` | with `--reclock`: 624/900 MHz active, voltage raised (duty ≥ 11/20), GL correct, ≥ 2× boot throughput | pass: 74.4 Mpix/s, 12.98 GB/s; fails at defaults, as it should |

Runtime PM: the GPU drops to D3cold ~8 s after going idle and re-POSTs on demand; with
`--reclock` nouveau re-applies 624/900 MHz and 1.04 V after every wake. Stress: 764 GL
correctness+bench runs over 10 min at full clocks, 0 failures, peak 63 °C (limit 95 °C).

## Layout

- `install.sh` — `./install.sh [--reclock] [kver]`, `--uninstall [kver]`. Re-run after **every** kernel upgrade, otherwise the stock (crashing) module comes back.
- `tools/mkpatch.sh` — regenerates `patches/combined.diff` from the patched tree in `src/`.
- `tools/nvpeek.py` — read-only BAR0 register peek (`sudo python3 -I tools/nvpeek.py 0 2240c`).

Using the GPU: it renders only (no outputs). Run apps with `DRI_PRIME=1 <app>`.
If a boot ever goes wrong: add `module_blacklist=nouveau` to the kernel command line.

## Hardware video decoding: Intel iGPU, fully open

The GF117's own video engines (VP5: MSVLD/MSPDEC/MSPPP) only run NVIDIA's proprietary
firmware. No open replacement exists, and the hardware it drives is undocumented (envytools
covers VP3/VP4 host interfaces only, mostly "todo"; VP5 not at all). So video goes to the
Intel HD 5500, which drives the display anyway: `install.sh` installs `libva-intel-driver`
(i965, MIT, shader sources included, no firmware on Broadwell) and removes any NVIDIA video
firmware an earlier version of this script installed.

Result (VA-API on `/dev/dri/renderD128`, players pick it by default): MPEG-2, VC-1, H.264
(up to High, MVC, Stereo High), VP8, JPEG, plus H.264/MPEG-2 *encoding*. Tested: H.264
bit-exact, MPEG-2 72.7 dB (NVIDIA path: 50.4 dB).

## Reclocking (opt-in: `./install.sh --reclock`)

Boot clocks are 270 MHz core / 324 MHz memory at 0.925 V. `--reclock` writes
`/etc/modprobe.d/nouveau-gf117.conf` with `options nouveau config=NvAllowReclock=1,NvClkMode=15`,
which selects the VBIOS's top performance level `0f`: **624 MHz core, 900 MHz DDR3, 1.04 V**
(voltage is raised before clocks go up). Measured: ALU 32.2 → 74.4 Mpix/s (2.3×), memory
bandwidth 4.81 → 12.98 GB/s (2.7×). The level can also be changed at runtime:
`echo 07 | sudo tee /sys/kernel/debug/dri/0000:08:00.0/pstate` (07 = 162/405 MHz, 0f = 624/900).

Clocks never go beyond the VBIOS-defined levels; there is no overclocking support.
Known harmless log line with `--reclock`: `MMIO write of ffffffff FAULT at 10ecc0` (a GK104-only
register written by the GK104 RAM init). Validated on one board (this Dell); that's why it is opt-in.

## Known issue: Blender 5.x on the GF117 (Mesa nvc0 bug, not fixed)

`DRI_PRIME=1 blender --gpu-backend opengl` starts and runs on NVD7 (GL 4.3 core), but the
viewport's Workbench draw and parts of the UI are missing, and a run can crash with
`kernel rejected pushbuf: No such device` after `gr: … MP trap … [OOR_ADDR]`. Narrowed down
with an apitrace of Blender's startup (sync-accurate bisection + Mesa shader overrides):

- the faulting GPU work is Blender's first `glDrawElementsIndirect` (Workbench prepass);
- it's the vertex shader: **any** SSBO read in it faults in Blender's state (bindings 0, 10, 11,
  even at index 0), while a UBO read works, so the per-stage SSBO address info is wrong;
- not reclocking (same at 162/405 MHz), not local memory, not the indirect/`gl_BaseInstance`
  path, not binding numbers, load widths or UBO bindings: `tests/indirecttest.c` and
  `tests/gltest.c` reproduce each of those in isolation and all pass.

Next step: a debug build of Mesa to dump the compiled shader and the driver constbuf at that
draw. The Intel GPU runs Blender correctly (plain `blender`).

## Not supported

- **Vulkan:** Mesa NVK (26.3.1, tested) does not enumerate GF117, even with
  `NVK_I_WANT_A_BROKEN_VULKAN_DRIVER=1`; NVK targets Kepler and newer. So no Zink either.
- Upstream: patches are not sent yet; they need a `Signed-off-by` and a split into one commit per fix
  for `nouveau@lists.freedesktop.org` / `dri-devel@lists.freedesktop.org`.
