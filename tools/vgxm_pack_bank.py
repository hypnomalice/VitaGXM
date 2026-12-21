#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Pack precompiled PS Vita .gxp shaders into a VitaGXM binary shader bank (.gxb).

Binary layout (little-endian, 16-byte aligned payloads):
  Header (16 bytes):
    magic[4]    = b'VGXB'
    version     = uint32 (1)
    entry_count = uint32
    reserved    = uint32 (0)
  Directory (entry_count * 24 bytes, sorted by hash):
    hash        = uint64 (FNV-1a 64-bit of shader stem name)
    name_offset = uint32 (offset to NUL-terminated stem name)
    data_offset = uint32 (16-byte aligned offset to .gxp payload)
    data_size   = uint32
    reserved    = uint32 (0)
  String table (NUL-terminated names, padded to 16 bytes)
  Payloads (each .gxp padded to 16-byte boundary)
"""
import struct
import sys
from pathlib import Path


def fnv1a64(text: str) -> int:
    h = 0xCBF29CE484222325
    for b in text.encode("utf-8"):
        h ^= b
        h = (h * 0x100000001B3) & 0xFFFFFFFFFFFFFFFF
    return h


def align16(n: int) -> int:
    return (n + 15) & ~15


def main() -> int:
    if len(sys.argv) < 3:
        print("Usage: vgxm_pack_bank.py <output.gxb> <shader1.gxp> [shader2.gxp ...]", file=sys.stderr)
        return 1

    out_path = Path(sys.argv[1])
    inputs = [Path(p) for p in sys.argv[2:]]
    entries = []
    seen = {}
    for p in inputs:
        name = p.stem
        h = fnv1a64(name)
        if h in seen:
            raise ValueError(f"Hash collision or duplicate shader name: {name} vs {seen[h]}")
        seen[h] = name
        entries.append((h, name, p.read_bytes()))

    entries.sort(key=lambda e: e[0])

    header_size = 16
    dir_size = len(entries) * 24
    str_base = header_size + dir_size

    str_blob = bytearray()
    name_offsets = []
    for _, name, _ in entries:
        name_offsets.append(str_base + len(str_blob))
        str_blob.extend(name.encode("utf-8") + b"\x00")

    payload_base = align16(str_base + len(str_blob))
    str_pad = payload_base - (str_base + len(str_blob))

    payload_blob = bytearray()
    data_offsets = []
    for _, _, data in entries:
        data_offsets.append(payload_base + len(payload_blob))
        payload_blob.extend(data)
        pad = align16(len(payload_blob)) - len(payload_blob)
        if pad:
            payload_blob.extend(b"\x00" * pad)

    out_path.parent.mkdir(parents=True, exist_ok=True)
    with out_path.open("wb") as f:
        f.write(struct.pack("<4sIII", b"VGXB", 1, len(entries), 0))
        for (h, _, data), noff, doff in zip(entries, name_offsets, data_offsets):
            f.write(struct.pack("<QIIII", h, noff, doff, len(data), 0))
        f.write(str_blob)
        if str_pad:
            f.write(b"\x00" * str_pad)
        f.write(payload_blob)

    print(f"Packed {len(entries)} shaders into {out_path} ({out_path.stat().st_size:,} bytes)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
