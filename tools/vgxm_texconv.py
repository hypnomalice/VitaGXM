#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Offline SGX543 texture pre-swizzler, mipmap generator, and palette quantizer for VitaGXM.

Converts PNG/BMP/TGA/JPG/PPM images into Vita-native `.vgxt` binary files that load straight
into CDRAM via `vgxm_texture_load_vgxt_file()` / `vgxm_texture_load_vgxt_mem()` with
`pre_swizzled = true` (zero runtime Morton swizzling, zero runtime mipmap generation).

Binary `.vgxt` layout (little-endian, 32-byte header):
  magic[4]       = b'VGXT'
  version        = uint16 (1)
  format         = uint16 (matches VgxmTextureFormat enum)
  width          = uint16
  height         = uint16
  mip_levels     = uint8
  flags          = uint8  (bit 0: swizzled, bit 1: srgb)
  palette_count  = uint16 (0, 16, or 256)
  payload_bytes  = uint32
  reserved[3]    = uint32[3]
  palette[palette_count]  = uint32 RGBA8 (little-endian ABGR)
  pixels[payload_bytes]   = contiguous mip0..mipN-1, total payload padded to 16 bytes (exact VitaGXM layout)
"""
import argparse
import struct
import sys
from pathlib import Path

FMT_MAP = {
    "rgba8":    (0,  4),
    "rgb565":   (1,  2),
    "rgba4444": (2,  2),
    "rgba5551": (3,  2),
    "u8":       (4,  1),
    "l8a8":     (5,  2),
    "p8":       (8,  1),
    "p4":       (19, 0),  # VGXM_TEX_P4_RGBA (4bpp)
}


def next_pow2(v: int) -> int:
    return 1 if v <= 1 else 1 << (v - 1).bit_length()


def align16(v: int) -> int:
    return (v + 15) & ~15


def morton_spread(v: int) -> int:
    v &= 0xFFFF
    v = (v | (v << 8)) & 0x00FF00FF
    v = (v | (v << 4)) & 0x0F0F0F0F
    v = (v | (v << 2)) & 0x33333333
    v = (v | (v << 1)) & 0x55555555
    return v


def swizzle_sgx(src: bytes, w: int, h: int, bpp: int) -> bytes:
    pw, ph = next_pow2(w), next_pow2(h)
    min_dim = min(pw, ph)
    min_bits = min_dim.bit_length() - 1
    low_mask = min_dim - 1
    high_shift = min_bits * 2

    if bpp == 0:
        # 4-bit P4 swizzle (low nibble = even index, high nibble = odd index)
        dst = bytearray((pw * ph + 1) // 2)
        row_b = (w + 1) // 2
        for y in range(h):
            sy_low = morton_spread(y & low_mask)
            sy_hi = ((y >> min_bits) << high_shift) if pw < ph else 0
            r_off = y * row_b
            for x in range(w):
                nib = (src[r_off + (x >> 1)] >> ((x & 1) * 4)) & 0xF
                idx = sy_low | (morton_spread(x & low_mask) << 1) | sy_hi
                if pw > ph:
                    idx |= (x >> min_bits) << high_shift
                dst[idx >> 1] |= nib << ((idx & 1) * 4)
        return bytes(dst)

    dst = bytearray(pw * ph * bpp)
    for y in range(h):
        sy_low = morton_spread(y & low_mask)
        sy_hi = ((y >> min_bits) << high_shift) if pw < ph else 0
        s_row = y * w * bpp
        for x in range(w):
            idx = sy_low | (morton_spread(x & low_mask) << 1) | sy_hi
            if pw > ph:
                idx |= (x >> min_bits) << high_shift
            di = idx * bpp
            si = s_row + x * bpp
            dst[di : di + bpp] = src[si : si + bpp]
    return bytes(dst)


def load_image_rgba(path: Path):
    try:
        from PIL import Image
        im = Image.open(path).convert("RGBA")
        return im.width, im.height, im.tobytes()
    except ImportError:
        pass

    # Built-in fallback for uncompressed 24/32-bit BMP and binary P6 PPM (zero dependencies)
    raw = path.read_bytes()
    if raw[:2] == b"P6":
        i = 2
        tokens = []
        while len(tokens) < 3:
            while i < len(raw) and raw[i] in b" \t\r\n":
                i += 1
            if raw[i : i + 1] == b"#":
                while i < len(raw) and raw[i] != 10:
                    i += 1
                continue
            j = i
            while j < len(raw) and raw[j] not in b" \t\r\n":
                j += 1
            tokens.append(int(raw[i:j]))
            i = j
        i += 1
        w, h, _ = tokens
        rgb = raw[i : i + w * h * 3]
        rgba = bytearray(w * h * 4)
        for p in range(w * h):
            rgba[p * 4 : p * 4 + 3] = rgb[p * 3 : p * 3 + 3]
            rgba[p * 4 + 3] = 255
        return w, h, bytes(rgba)

    raise RuntimeError("Install Pillow (`pip install pillow`) to load PNG/JPG/TGA, or provide P6 PPM.")


def downscale_rgba_2x(rgba: bytes, w: int, h: int):
    nw, nh = max(1, w >> 1), max(1, h >> 1)
    out = bytearray(nw * nh * 4)
    for y in range(nh):
        sy0 = y * 2
        sy1 = min(sy0 + 1, h - 1)
        for x in range(nw):
            sx0 = x * 2
            sx1 = min(sx0 + 1, w - 1)
            i00 = (sy0 * w + sx0) * 4
            i10 = (sy0 * w + sx1) * 4
            i01 = (sy1 * w + sx0) * 4
            i11 = (sy1 * w + sx1) * 4
            di = (y * nw + x) * 4
            for c in range(4):
                out[di + c] = (rgba[i00 + c] + rgba[i10 + c] + rgba[i01 + c] + rgba[i11 + c] + 2) >> 2
    return nw, nh, bytes(out)


def quantize_palette(rgba: bytes, max_colors: int):
    # Simple fast popularity + nearest-color RGBA quantizer (deterministic, zero deps)
    counts = {}
    mv = memoryview(rgba)
    for i in range(0, len(rgba), 4):
        key = (mv[i], mv[i + 1], mv[i + 2], mv[i + 3])
        counts[key] = counts.get(key, 0) + 1
    pal = [c for c, _ in sorted(counts.items(), key=lambda kv: -kv[1])[:max_colors]]
    while len(pal) < max_colors:
        pal.append((0, 0, 0, 0))
    cache = {c: idx for idx, c in enumerate(pal)}

    def nearest(px):
        hit = cache.get(px)
        if hit is not None:
            return hit
        r, g, b, a = px
        best_i, best_d = 0, 1 << 30
        for idx, (pr, pg, pb, pa) in enumerate(pal):
            d = (r - pr) ** 2 + (g - pg) ** 2 + (b - pb) ** 2 + (a - pa) ** 2
            if d < best_d:
                best_d, best_i = d, idx
        cache[px] = best_i
        return best_i

    indices = bytes(nearest((mv[i], mv[i + 1], mv[i + 2], mv[i + 3])) for i in range(0, len(rgba), 4))
    pal_u32 = [r | (g << 8) | (b << 16) | (a << 24) for (r, g, b, a) in pal]
    return pal_u32, indices


def convert_level(rgba: bytes, w: int, h: int, fmt_name: str, palette_rgba=None) -> bytes:
    if fmt_name == "rgba8":
        return rgba
    if fmt_name == "rgb565":
        out = bytearray(w * h * 2)
        for p in range(w * h):
            r, g, b = rgba[p * 4], rgba[p * 4 + 1], rgba[p * 4 + 2]
            v = ((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3)
            struct.pack_into("<H", out, p * 2, v)
        return bytes(out)
    if fmt_name == "rgba4444":
        out = bytearray(w * h * 2)
        for p in range(w * h):
            r, g, b, a = rgba[p * 4 : p * 4 + 4]
            v = ((a >> 4) << 12) | ((b >> 4) << 8) | ((g >> 4) << 4) | (r >> 4)
            struct.pack_into("<H", out, p * 2, v)
        return bytes(out)
    if fmt_name == "rgba5551":
        out = bytearray(w * h * 2)
        for p in range(w * h):
            r, g, b, a = rgba[p * 4 : p * 4 + 4]
            v = ((1 if a >= 128 else 0) << 15) | ((b >> 3) << 10) | ((g >> 3) << 5) | (r >> 3)
            struct.pack_into("<H", out, p * 2, v)
        return bytes(out)
    if fmt_name == "u8":
        return bytes((rgba[p * 4] * 77 + rgba[p * 4 + 1] * 150 + rgba[p * 4 + 2] * 29) >> 8 for p in range(w * h))
    if fmt_name == "l8a8":
        out = bytearray(w * h * 2)
        for p in range(w * h):
            lum = (rgba[p * 4] * 77 + rgba[p * 4 + 1] * 150 + rgba[p * 4 + 2] * 29) >> 8
            out[p * 2] = lum
            out[p * 2 + 1] = rgba[p * 4 + 3]
        return bytes(out)
    if fmt_name == "p8":
        return palette_rgba  # already quantized indices
    if fmt_name == "p4":
        row_b = (w + 1) // 2
        out = bytearray(row_b * h)
        for y in range(h):
            for x in range(w):
                nib = palette_rgba[y * w + x] & 0xF
                out[y * row_b + (x >> 1)] |= nib << ((x & 1) * 4)
        return bytes(out)
    raise ValueError(f"Unsupported format: {fmt_name}")


def main() -> int:
    ap = argparse.ArgumentParser(description="Pre-swizzle and mipmap images into VitaGXM .vgxt files.")
    ap.add_argument("input", help="Source image (PNG/BMP/TGA/JPG/PPM)")
    ap.add_argument("output", help="Output .vgxt file")
    ap.add_argument("--format", choices=sorted(FMT_MAP.keys()), default="rgba8")
    ap.add_argument("--mips", type=int, default=1, help="Number of mip levels (0 = full chain, 1 = no mips)")
    ap.add_argument("--linear", action="store_true", help="Store linear instead of SGX543 Morton-swizzled")
    ap.add_argument("--srgb", action="store_true", help="Mark texture for hardware sRGB->linear decoding")
    args = ap.parse_args()

    w, h, rgba = load_image_rgba(Path(args.input))
    fmt_id, bpp = FMT_MAP[args.format]
    swizzled = not args.linear

    if args.format in ("p8", "p4"):
        max_c = 256 if args.format == "p8" else 16
        pal_u32, idx0 = quantize_palette(rgba, max_c)
        mips = 1
    else:
        pal_u32, idx0 = [], None
        max_mips = max(w, h).bit_length()
        mips = max_mips if args.mips == 0 else max(1, min(args.mips, max_mips))

    payload = bytearray()
    cur_w, cur_h, cur_rgba = w, h, rgba
    for m in range(mips):
        raw_lvl = convert_level(cur_rgba, cur_w, cur_h, args.format, idx0 if m == 0 else None)
        if swizzled:
            lvl_bytes = swizzle_sgx(raw_lvl, cur_w, cur_h, bpp)
        else:
            # Pad linear mip 0 stride to VitaGXM alignment (16 px for P4, 8 px otherwise)
            align_px = 16 if args.format == "p4" else 8
            stride = ((cur_w + align_px - 1) & ~(align_px - 1)) if m == 0 else cur_w
            if stride != cur_w:
                if bpp == 0:
                    rs, rd = (cur_w + 1) // 2, stride // 2
                else:
                    rs, rd = cur_w * bpp, stride * bpp
                padded = bytearray(rd * cur_h)
                for y in range(cur_h):
                    padded[y * rd : y * rd + rs] = raw_lvl[y * rs : y * rs + rs]
                lvl_bytes = bytes(padded)
            else:
                lvl_bytes = raw_lvl
        payload.extend(lvl_bytes)
        if m + 1 < mips:
            cur_w, cur_h, cur_rgba = downscale_rgba_2x(cur_rgba, cur_w, cur_h)

    pad = align16(len(payload)) - len(payload)
    if pad:
        payload.extend(b"\x00" * pad)

    flags = (1 if swizzled else 0) | (2 if args.srgb else 0)
    header = struct.pack(
        "<4sHHHHBBHI3I",
        b"VGXT",
        1,
        fmt_id,
        w,
        h,
        mips,
        flags,
        len(pal_u32),
        len(payload),
        0,
        0,
        0,
    )
    out_path = Path(args.output)
    out_path.parent.mkdir(parents=True, exist_ok=True)
    with out_path.open("wb") as f:
        f.write(header)
        if pal_u32:
            f.write(struct.pack(f"<{len(pal_u32)}I", *pal_u32))
        f.write(payload)

    print(
        f"Wrote {out_path} ({out_path.stat().st_size:,} B): {w}x{h} {args.format} "
        f"{'swizzled' if swizzled else 'linear'} mips={mips}{' sRGB' if args.srgb else ''}"
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
