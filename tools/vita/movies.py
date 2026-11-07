#!/usr/bin/env python3
"""Make the Vita port's movie files from your own Kingdom Hearts Final Mix disc image.

  python3 tools/vita/movies.py GAME.iso --out movies/
  python3 tools/vita/movies.py GAME.iso --out movies/ --only opn --seconds 20   # a quick test

Then copy the folder's .mp4 files to the Vita's ux0:data/kh1/movies/ (README "Movies").
config.txt's movies=1 (the default) plays them; a missing file ends that movie at once, as
before.

Needs ffmpeg (with libx264, and the "ipu" decoder: any ffmpeg from 4.4 on) on PATH, given with
--ffmpeg, or from the imageio-ffmpeg Python package (pip install imageio-ffmpeg). Reads the
image, writes only into --out; nothing is sent anywhere and no game data is in this repository.

The format (read from dkmovie.x, the PS2 player: ovl/dkmovie/hand and
nonmatchings/session141/dkmovie in the decomp).  The six movies are files in KINGDOM.IMG, named
as movies.c's func_0024b9a8 names them (0 opn.dat ... 5 ffx2.dat), stored uncompressed:
  * a header of u32s: +0x08 width | height << 16, +0x0C the frame count, +0x24 the data offset
    less 0x30, then from +0x30 one u32 per frame (and one past the end): the frame's chunk offset
    from the data start;
  * a chunk is packets until its picture: type 4 (the decode task func_00f23ae8) is sound,
    [u8 4][..][s16 bytes at +4][u8 mode at +8][..] then the bytes: 6,400 stereo samples at
    48 kHz (25 pairs of 256 left then 256 right), mode 2 packed per 256-sample block
    (func_00f21a20 / func_00f21998: a 0 byte then 512 raw bytes, or a non-zero byte, a u16
    length, a s16 start value and deltas of one byte (bit 7 set: the low 7 bits signed) or two
    (bit 7 clear: 15 bits signed, high byte first)), mode 1 none, any other mode raw;
  * type 3 is the picture, [u8 3][..][u8 IDEC flags][..][u16 w][u16 h][u32 bytes][u32 IPU_CTRL]
    and the IPU's intra stream (IDEC: macroblocks then the 0x000001B0 end code), the same stream
    as Sony's .ipu files, which ffmpeg decodes: each frame is written as ffmpeg's ipu demuxer
    reads it (a flags byte from IPU_CTRL's IDP / AS / IVF / QST / MP1 and IDEC's DTD, then the
    stream up to its end code).
One sound packet comes every 4 pictures (6,400 / 4 = 1,600 samples a picture): 30 pictures a
second.  The picture is 640 x 368 in a 640 x 448 display, so its pixels are the PS2 display's,
448 / 480 as wide as tall: the MP4 records that aspect and the Vita player draws it so.
"""
from __future__ import annotations

import argparse
import os
import shutil
import struct
import subprocess
import sys
import tempfile
from array import array
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "shift"))
from extract_kingdom import Image, kh_hash, parse_idx  # noqa: E402

NAMES = ["opn.dat", "end.dat", "end2.dat", "demo.dat", "end3.dat", "ffx2.dat"]  # func_0024b9a8
RATE = 48000
FPS = 30


def find_ffmpeg(given: str | None) -> str:
    if given:
        return given
    exe = shutil.which("ffmpeg")
    if exe:
        return exe
    try:
        import imageio_ffmpeg  # type: ignore

        return imageio_ffmpeg.get_ffmpeg_exe()
    except Exception:
        sys.exit("ffmpeg not found: install it (e.g. `brew install ffmpeg`), "
                 "`pip install imageio-ffmpeg`, or pass --ffmpeg PATH")


def unpack_block(src: bytes, pos: int, out: array) -> int:
    """func_00f21998: one 256-sample block of mode 2, appended to out; returns the next pos."""
    if src[pos] == 0:
        out.frombytes(src[pos + 1: pos + 513])
        return pos + 513
    n = src[pos + 1] | src[pos + 2] << 8
    i = pos + 5
    end = i + n
    prev = struct.unpack_from("<h", src, pos + 3)[0]
    got = 0
    while i < end:
        c = src[i]
        if c & 0x80:
            d = c & 0x7F
            if d & 0x40:
                d -= 0x80
            i += 1
        else:
            d = c << 8 | src[i + 1]
            if d & 0x4000:
                d -= 0x8000
            i += 2
        prev = (prev + d + 0x8000 & 0xFFFF) - 0x8000  # s16 wrap, as the PS2's
        out.append(prev)
        got += 1
    if got < 256:
        out.extend([prev] * (256 - got))
    elif got > 256:
        del out[len(out) - (got - 256):]
    return end


def sound_packet(src: bytes, mode: int) -> bytes:
    """6,400 stereo frames, s16le interleaved L R (the packet's 25 x [256 L][256 R])."""
    blocks = array("h")
    if mode == 2:
        pos = 0
        for _ in range(50):
            pos = unpack_block(src, pos, blocks)
    else:
        blocks.frombytes(src[:0x6400])
        if len(blocks) < 12800:
            blocks.extend([0] * (12800 - len(blocks)))
    if sys.byteorder != "little":
        blocks.byteswap()
    pcm = array("h", bytes(len(blocks) * 2))
    for b in range(25):
        left = blocks[b * 512: b * 512 + 256]
        right = blocks[b * 512 + 256: b * 512 + 512]
        pcm[b * 512: b * 512 + 512: 2] = left
        pcm[b * 512 + 1: b * 512 + 512: 2] = right
    if sys.byteorder != "little":
        pcm.byteswap()
    return pcm.tobytes()


def demux(img: Image, lba: int, size: int, ipu, pcm, max_frames: int | None) -> tuple[int, int, int, int]:
    head = img.read_bytes(lba, 0x30)
    wh, frames = struct.unpack_from("<II", head, 8)
    base = struct.unpack_from("<I", head, 0x24)[0] + 0x30
    w, h = wh & 0xFFFF, wh >> 16
    table = img.read_bytes(lba, 0x30 + 4 * (frames + 1))
    offs = struct.unpack_from(f"<{frames + 1}I", table, 0x30)
    want = frames if max_frames is None else min(frames, max_frames)
    ipu.write(b"ipum\0\0\0\0" + struct.pack("<HHI", w, h, want))
    pics = sound = 0
    sector = 2048
    for k in range(want):
        start, end = base + offs[k], base + offs[k + 1]
        first = start // sector
        blob = img.read(lba + first, (end + sector - 1) // sector - first)
        d = memoryview(blob)[start - first * sector: end - first * sector]
        p = 0
        while p + 16 <= len(d):
            kind = d[p]
            if kind == 4:
                n = struct.unpack_from("<h", d, p + 4)[0]
                mode = d[p + 8]
                if mode != 1:
                    pcm.write(sound_packet(bytes(d[p + 16: p + 16 + n]), mode))
                    sound += 1
                p += 16 + n
            elif kind == 3:
                flags = d[p + 2]
                pw, ph, n, ctrl = struct.unpack_from("<HHII", d, p + 4)
                if (pw, ph) != (w, h):
                    sys.exit(f"frame {k}: picture {pw}x{ph}, the header's {w}x{h} (not handled)")
                data = bytes(d[p + 16: p + 16 + n])
                e = data.rfind(b"\0\0\1\xb0")
                if e < 0:
                    sys.exit(f"frame {k}: no end code")
                ipu.write(bytes([(ctrl >> 16 & 0xF3) | (flags & 1) << 2]) + data[: e + 4])
                pics += 1
                p += 16 + n
                break
            else:
                sys.exit(f"frame {k}: unknown packet type {kind} at +{p}")
    return w, h, pics, sound


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("iso", help="your disc image (.iso, or raw .bin)")
    ap.add_argument("--out", required=True, help="output folder (copy its .mp4 files to ux0:data/kh1/movies/)")
    ap.add_argument("--only", nargs="*", help="movie names (opn end end2 demo end3 ffx2); default all six")
    ap.add_argument("--ffmpeg", help="the ffmpeg to use")
    ap.add_argument("--crf", type=int, default=20, help="x264 quality (lower is better and bigger; default 20)")
    ap.add_argument("--seconds", type=float, help="only the first N seconds (a quick test)")
    ap.add_argument("--keep", action="store_true", help="also keep the .ipu / .pcm intermediates")
    a = ap.parse_args()

    ffmpeg = find_ffmpeg(a.ffmpeg)
    img = Image(Path(a.iso))
    files = img.root_files()
    if "KINGDOM.IDX" not in files or "SYSTEM.CNF" not in files:
        sys.exit("KINGDOM.IDX / SYSTEM.CNF not in the image's root: not a Kingdom Hearts Final Mix disc?")
    base = files["SYSTEM.CNF"][0]
    idx = {e[0]: e for e in parse_idx(img.read_bytes(*files["KINGDOM.IDX"]))}
    out = Path(a.out)
    out.mkdir(parents=True, exist_ok=True)
    names = NAMES if not a.only else [n if n.endswith(".dat") else n + ".dat" for n in a.only]
    max_frames = None if a.seconds is None else max(1, int(a.seconds * FPS))
    for name in names:
        e = idx.get(kh_hash(name))
        if not e:
            print(f"{name}: not in KINGDOM.IDX, skipped")
            continue
        _, flags, sector, size = e
        if flags & 1:
            print(f"{name}: stored compressed, skipped (not expected)")
            continue
        mp4 = out / (name[:-4] + ".mp4")
        with tempfile.TemporaryDirectory(dir=out) as tmp:
            ipu_path, pcm_path = Path(tmp) / "v.ipu", Path(tmp) / "a.pcm"
            with open(ipu_path, "wb") as ipu, open(pcm_path, "wb") as pcm:
                w, h, pics, sound = demux(img, base + sector, size, ipu, pcm, max_frames)
            print(f"{name}: {w}x{h}, {pics} pictures ({pics / FPS:.1f} s), {sound} sound packets; encoding {mp4}")
            cmd = [ffmpeg, "-hide_banner", "-loglevel", "error", "-stats_period", "10", "-stats", "-y",
                   "-f", "ipu", "-r", str(FPS), "-i", str(ipu_path),
                   "-f", "s16le", "-ar", str(RATE), "-ac", "2", "-i", str(pcm_path),
                   "-map", "0:v", "-map", "1:a",
                   # the PS2 display's pixels (640 x 448 for 4:3): 448 / 480 as wide as tall
                   "-vf", "setsar=14/15",
                   "-c:v", "libx264", "-preset", "slow", "-crf", str(a.crf), "-tune", "film",
                   "-profile:v", "main", "-level", "3.1", "-pix_fmt", "yuv420p",
                   "-x264-params", "keyint=60:min-keyint=30",
                   "-color_primaries", "smpte170m", "-color_trc", "smpte170m", "-colorspace", "smpte170m",
                   "-c:a", "aac", "-b:a", "160k", "-ar", str(RATE), "-ac", "2",
                   "-shortest", "-movflags", "+faststart", str(mp4)]
            if subprocess.run(cmd).returncode:
                sys.exit(f"{name}: ffmpeg failed")
            if a.keep:
                shutil.copy(ipu_path, out / (name[:-4] + ".ipu"))
                shutil.copy(pcm_path, out / (name[:-4] + ".pcm"))
    print(f"done: copy {out}/*.mp4 to ux0:data/kh1/movies/ on the Vita")
    return 0


if __name__ == "__main__":
    sys.exit(main())
