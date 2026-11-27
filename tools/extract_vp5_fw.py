#!/usr/bin/env python3
"""Extract the GF117 (nvd7) video-engine firmware from NVIDIA's 325.15 nv-kernel.o.

usage: python3 -I extract_vp5_fw.py NVIDIA-Linux-x86_64-325.15/kernel/nv-kernel.o OUTDIR

Signatures/lengths follow envytools/firmware extract_firmware.py (VP5 + VP4.2 PPP);
output is rejected unless it matches the hashes the AUR nouveau-fw package pins.
"""
import hashlib, os, sys

PREFIX = b"\xf1\x97\x00\x42\xcf\x99"   # VP4/VP5 kernel falcon image start
# name: (length, predicate offset, predicate byte, sha256)
BLOBS = {
    "nvd7_fuc084": (0x11c00, 0xb3, 0x27,   # MSVLD (bitstream), VP5
                    "68501f94e0d66244a85789979288e3b2974ea8c2a95fe1e9b5c821c3c17905f9"),
    "nvd7_fuc085": (0xdd00, 0xb3, 0x0a,    # MSPDEC (decoder), VP5
                    "66c2e12418554d136dae6a73005aa1faeddcea5c4818c2fab64f29fa5bc1b851"),
    "nvd7_fuc086": (0x4100, 0x59, 0x38,    # MSPPP (post-processing), shared with VP4.2
                    "765163c6055d618983b114eb4474099baf190bd9dc2dcf00a36c0af0dcf764be"),
}

def extract(data):
    out = {}
    i = data.find(PREFIX)
    while i >= 0 and len(out) < len(BLOBS):
        for name, (length, off, byte, _) in BLOBS.items():
            if name not in out and i + off < len(data) and data[i + off] == byte:
                out[name] = data[i:i + length]
        i = data.find(PREFIX, i + 1)
    return out

def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    with open(sys.argv[1], "rb") as f:
        blobs = extract(f.read())
    bad = [n for n, (*_, want) in BLOBS.items()
           if n not in blobs or hashlib.sha256(blobs[n]).hexdigest() != want]
    if bad:
        sys.exit(f"extraction failed or hash mismatch: {', '.join(bad)}")
    os.makedirs(sys.argv[2], exist_ok=True)
    for name, blob in blobs.items():
        with open(os.path.join(sys.argv[2], name), "wb") as f:
            f.write(blob)
        print(f"{name}: {len(blob)} bytes, sha256 ok")

if __name__ == "__main__":
    main()
