# nouveau fixes for GeForce 820M (GF117M, Fermi, Dell Inspiron 3543)

Open-source stack: patched `nouveau.ko` + Mesa `nvc0` (GL 4.3 / GLES 3.1, VA-API).
GR/PMU microcode is nouveau's own; the only optional proprietary part is video-decode
firmware (see below).

## Bugs found and fixed (`patches/combined.diff`, against Linux 7.3.6)

| # | File | Symptom on this laptop | Cause |
|---|------|------------------------|-------|
| 1 | `nvkm/subdev/devinit/gf100.c` | Kernel oops at boot: divide error in `gf117_gr_init_zcull`; VRAM shown as `-1159778304 MiB` (=`0xBADF3000`, a PRIVRING fault value) | `gf100_devinit_preinit()` still treats `nvkm_devinit_disable()` as returning a disabled-engine mask; it now always returns 0. On display-less GPUs it probes VGA CRTC regs, the fault value reads as "already POSTed", devinit is skipped. Affects GF1xx/GM107/GM200/GV100 without a display engine. |
| 2 | `nouveau_drm.c` | `failed to create ce channel, -22`; buffer moves fall back to M2MF | CE channel is always created `priv=true`, but only Kepler+ RAMFCs support privileged channels. Affects every pre-Kepler GPU. |
| 3 | `nvkm/engine/gr/gf117.c` | Transform feedback with 2+ pause/resume cycles overwrites earlier data (`0 1 2 3 8 9 10 11` instead of `0..11`); PRIVRING fault at `0x50405c` | GF117 has a PPC (Kepler-style); TPC+0x05c (`TFB_UNFUCKUP_OFFSET_QUERIES` in envytools rnndb) does not exist on it. Use the Kepler hook (PPC+0x018). |
| 4 | `nvkm/subdev/bios/vmap.c` | Every clock state rejected: `max_volt` computed as 0 µV | `max2` (header offset 0xc) is read when the *entry* length ≥ 0xc instead of the *header* length. This VBIOS has a 10-byte header, so byte 2 of entry 0 (`0x30`) becomes a bogus limit id mapping to 0 V. Affects any VBIOS with a short v0x20 voltage-map header. |
| 5 | `nvkm/subdev/clk/gf100.c` | (feature) Fermi reclocking is hard-disabled | Opt-in via `nouveau.config=NvAllowReclock=1`; default unchanged (off). |

## Tests (all run on this laptop)

| Test | What it proves | Result |
|------|----------------|--------|
| `tests/gltest.c` (`gcc -o tests/gltest tests/gltest.c -lEGL -lGLESv2`) | GR draws correctly; TFB 2× pause/resume; `--bench` = ALU fill + blit bandwidth | pass; 32.2 Mpix/s, 4.81 GB/s at boot clocks |
| `tests/videotest.sh` | VA-API H.264 bit-exact vs software, MPEG-2 ≥ 45 dB | pass (50.4 dB); fails without firmware, as it should |
| `tests/primetest.sh` | Wayland compositor on Intel; `DRI_PRIME=1` client renders on NVD7 and its frames reach the screen | pass |
| `tests/suspendtest.sh` | S3 with dGPU in D3cold and with dGPU awake; GL + video after resume, clean log | pass |

Runtime PM: the GPU drops to D3cold ~8 s after going idle and re-POSTs on demand.

## Layout

- `install.sh` — `./install.sh [--with-nonfree] [kver]`, `--uninstall [kver]`. Re-run after **every** kernel upgrade, otherwise the stock (crashing) module comes back.
- `tools/nvpeek.py` — read-only BAR0 register peek (`sudo python3 -I tools/nvpeek.py 0 2240c`).
- `tools/extract_vp5_fw.py` — extracts the 3 GF117 video firmware blobs from NVIDIA's `nv-kernel.o`, hash-checked.

Using the GPU: it renders only (no outputs). Run apps with `DRI_PRIME=1 <app>`.
If a boot ever goes wrong: add `module_blacklist=nouveau` to the kernel command line.

## Optional non-free part: hardware video decoding

The only proprietary piece this GPU needs is the microcode for its video engines
(MSVLD/MSPDEC/MSPPP). `./install.sh --with-nonfree` (or answering `y` at the prompt):

1. downloads `NVIDIA-Linux-x86_64-325.15.run` from NVIDIA and checks its SHA-256 (same pin as AUR `nouveau-fw`);
2. unpacks only `kernel/nv-kernel.o` from the xz payload — NVIDIA's installer is never executed;
3. extracts `nvd7_fuc084/085/086`, rejecting anything not matching pinned hashes;
4. installs just those 3 files to `/usr/lib/firmware/nouveau/`. NVIDIA's PGRAPH firmware is deliberately
   **not** installed, so GR keeps using nouveau's open microcode.

Result (VA-API via Mesa): MPEG-2, VC-1, H.264 (CBP/Main/High). The firmware is never committed here.

## Reclocking status (GPU runs at 270/324 MHz core/mem; VBIOS max 625/900 MHz)

With fixes 4+5, `nouveau.config=NvAllowReclock=1,NvMemExec=0` gets as far as programming
voltage, then stops safely (`volt: couldn't set 1034206uv`, clocks unchanged). Two gaps remain:

- **Voltage:** this board's regulator is PWM-driven (VBIOS voltage table v0x50 with PWM flag,
  DCB GPIO line 11 = `VID_PWM`), but nouveau's `gf117_volt` only implements GPIO VIDs. Kepler's
  PWM block (`0x20340/0x20344`) exists here (reads 0, not a fault), but envytools documents it only
  for GK104+. Wiring it up is a small patch; it is **not** done because a wrong mapping could
  overvolt the GPU, and that needs your go-ahead (VBIOS bounds it to 0.90–1.15 V).
- **Memory:** this VBIOS uses Kepler-format memory tables (rammap v0x11, timing v0x20); nouveau's
  Fermi memory reclock only understands v0x10 and was written for GDDR5, this card is DDR3.
  Needs the real register sequence (an mmiotrace of NVIDIA's driver) — not attempted.

## Not supported

- **Vulkan:** Mesa NVK (26.3.1, tested) does not enumerate GF117, even with
  `NVK_I_WANT_A_BROKEN_VULKAN_DRIVER=1`; NVK targets Kepler and newer. So no Zink either.
- Upstream: patches are not sent yet; they need a `Signed-off-by` and a split into one commit per fix
  for `nouveau@lists.freedesktop.org` / `dri-devel@lists.freedesktop.org`.
