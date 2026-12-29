#!/usr/bin/env python3
"""The full-screen packets' table against the ELF and the C (phase 5, docs/renderer-spec.md 5.4 "Session 99").

Under a wide view a port stretches the static full-screen packets (host/port/fullscreen.c, applied by the
host's GIF path under KH1_HOST_WIDE) and the passes built in C write the view's edges themselves
(include/platform/view.h). A full-screen send in neither keeps the 4:3 canvas, which is silent: session 98's
wide run found one (the stored frame back). So this walks every send through func_00106b18 (the
lui / addiu pairs before a call, tools/vu/gs_packets.py --callers, and every `func_00106b18(D_x)` in src/),
finds its SPRITEs whose XYZ X together span the canvas (x 1792 .. 2304 to within 4 px, one sprite or a set
of columns; a half-size one, x 1792 .. 2048 over 192 lines, is a capture into a buffer of its own) and
checks:

  - a full-screen sprite whose two XYZ words are data (no `D_x[i] = ...` in src/ writes them) is in a
    fullscreen.c row with KH1_FS_X (a half-size one KH1_FS_XS), or the send is in EXEMPT;
  - a send whose full-screen sprites' XYZ are all written from C has no X / XS row (the stretch would count
    the view twice), and every such write names the view (PLAT_VIEW_*) or is in WRITE_EXEMPT;
  - a textured full-screen sprite whose u spans 255 texels or more (a copy of the target, the display or a
    capture) is in a row with KH1_FS_U, or the send is in EXEMPT;
  - every fullscreen.c row is still a send (no stale rows);
  - (session 100) the other GIF paths: the chains sent through sceDmaSend (PlatDmaSend, the tag in a1) and
    gspkt.c's func_00237018 get the same walk, so a static full-screen packet there needs a row too; and a
    function in src/ that writes both 4:3 edges as literals (a left 0x7000 / 0x6FE0 / 0x6FC0 and a right
    0x9000 / 0x8FE0 / 0x8FC0 halfword, outside `#ifdef KH1_PS2` branches and comments) builds a full-screen
    rectangle in C that keeps the canvas: it should name the view (PLAT_VIEW_GX0 / GX1) or be in LIT_EXEMPT;
  - (session 107) no send whose packet sets FRAME draws from its buffer's left edge past FBW x 64 under the
    wide view (--side16, 960 x 544's margin by default: data XYZ by the row's stretch, C-written XYZ by
    their PLAT_VIEW_* edges), or it is in OVER_EXPECTED (the menu capture: 5.1as / 5.1at);
  - (session 108) the GS memory blocks each such send's drawn rectangle covers (FBP, FBW and the PSM's page
    and block order, y included; sends stretched over the view and the environment's frame skipped, as
    above) stay inside the blocks it covers on the PS2 (side 0) and inside the renderer-spec 3.1 region
    its FBP is in, or the send and region are in BLOCK_EXPECTED: a capture or copy landing on a live buffer
    (the texture slot, the Z area, the display) fails even inside its FBW.
  - (session 109) the render-to-texture sends outside that walk get the same block check: the shadow windows
    D_004F7820[i] / D_004F7C10[i] and the crossfade func_00135ed0, built by the game's own C under
    gcc -m32 (tools/host/rtsends.c; skipped with a note without it), the eye overlay D_0035C4A0 +
    D_0035C550 with the tags texspot's C stores (RT_DATA), and case 2's frame copy at each display width
    with its C-written FRAME and XYZ evaluated (CVARS); a sprite the view does not stretch is clipped by
    its SCISSOR, and PACKED RGBAQ / UV / XYZ are read as the GS reads them.
  - (session 110) the Z buffers the same sends write (ZBUF in the packet with ZMSK 0, TEST's ZTE on and
    ZTST not NEVER; ZBP, the frame's FBW, the Z PSM's block order: the colour one's XOR 24) get the block
    check too, and a ZBUF outside the Z area needs a ZBLOCK_EXPECTED entry; and every textured sprite with
    its TEX0 and UV in the packets (not stretched by the view) reads only blocks (texels in TW x TH, and the
    CLUT of a PSMT8 / PSMT4) that something before it in its picture drew or uploaded (TRXDIR), else
    TEX_EXPECTED names what fills them; TEX_AFTER puts the shadow window before its copy.
  - (session 111) every textured sprite of a send with a KH1_FS_U row reads (TEX0 TBP0 / TBW / PSM) a buffer
    laid out like the target the u-stretch assumes (U_SOURCES at its TBW, CT32 / CT24) or, with KH1_FS_UOWN,
    a capture's own buffer (a half-size sprite's FRAME); a full-screen copy of one of them without KH1_FS_U
    fails; TEX_BEFORE gives a send the TEX0 the sends before it leave. Renderer B's step-3 callbacks (the eye
    overlay, the crossfade) start their picture with step 2's upload and TEX0 (STEP2_AFTER), so their first
    sprites are checked too.
  - (session 112) the CLUT buffer: each TEX0 / TEX2 write in a picture loads it by its CLD (1 .. 5, CBP0 /
    CBP1 for 4 / 5), reading its CLUT's blocks then, from CBP's origin (CSA is the buffer's slot); every
    sprite with an indexed PSM (PSMT8 / PSMT4 / T8H / T4HL / T4HH) reads slots loaded in its picture from its
    own CBP / CPSM, else CLUT_EXPECTED names who loads them; a CSM2 load is reported (not modelled).
  - (session 116) every block a send's FRAME or ZBUF draws (PS2 and wide view) against the boot and load
    CLUTs of clutupload.py's list: nothing re-sends those, so a render target over one is a CLUT the PS2
    reads broken too, unless RT_CLUT_EXPECTED names the re-send (the shadow windows', the eye overlay's and a
    256-high crossfade's over the window font's 0x3DFC, re-sent before the windows draw).
  - (#414) the packets a chain built at run time queues by reference (dmapool.c func_00106cd0: its address in a0,
    its qwords in a1; and every `func_00106cd0(D_x, n)` in src/). No send starts at them, so the walk above never
    met the underwater sway's copy of the target (D_002A5CE0, sceneeff.c func_001032b0): it had no row, stayed 4:3
    and moved all of Atlantica to the right. Their qwords get a send's checks, their row holds the data's own
    address with KH1_FS_REF (such a row that nothing queues, or on a send, fails; so does a reference whose row
    lacks it), and the row's last field, the X less u the stretch keeps, is the packet's. A call whose address is
    only known at run time (texture uploads, the font's buffer) is not seen, as with the sends.

Needs the user's ELF (the packets are its data); prints names and coordinates, never packet bytes.

    python3 -I tools/host/fscheck.py [--elf SLPS_251.98] [--table host/port/fullscreen.c] [--src src] [--cc gcc] [-v]

Exit 1 with one line per problem; -v also lists every full-screen send.
"""
import argparse
import os
import re
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, os.path.join(ROOT, "tools", "vu"))
import gs_packets as gp  # noqa: E402

SEND_FN = 0x00106B18
# the other GIF senders: (function, the tag's argument register)
OTHER_SENDERS = ((0x00266F38, 5), (0x00237018, 4), (0x001E05A8, 4))
# sceDmaSend (a1), gspkt.c func_00237018 (a0), frame.c func_001e05a8 (a0: the stored frame's path-2 sends)
REF_FN = 0x00106CD0  # (#414) dmapool.c func_00106cd0(data, qwords): a REF tag in the chain func_00106d48 sends
X0, X1, XH = 0x7000, 0x9000, 0x8000  # the canvas's edges and its half, in sixteenths
SLACK = 4 * 16
# a 4:3 edge as a C literal's low halfword: 0x7000 / 0x9000 and the blurs' -2 / -4 px bases
EDGES = {0x7000, 0x9000, 0x6FE0, 0x8FE0, 0x6FC0, 0x8FC0}

# full-screen sends that stay 4:3 on purpose
EXEMPT = {
    "D_002A6960": "brightfade.c func_00106000 case 2: the frame copy from the 640-wide movie buffer at 0x118000 "
                  "into the display (renderer-spec 5.3: movies stay 4:3 and centred)",
    "D_002BBC20": "framectl.c func_0010f580: the system-message band's own 512 x 128 display at 0x3600 "
                  "(renderer-spec 4.15: read circuit 1, stays 4:3 and centred)",
    "D_002BBCC0": "framectl.c func_0010f658: the system-message band's box and its two red lines (4.15, as above)",
}
# C writes of a full-screen XYZ word that keep the 4:3 literal on purpose: (word, a piece of the expression)
WRITE_EXEMPT = {
    ("D_002A6970[10]", "0x174007000"): "brightfade.c case 2's flash over the 640-wide movie buffer (stays 4:3)",
    ("D_002A6970[11]", "(u64)y"): "brightfade.c case 2's flash: its right edge is the movie buffer's width",
}

# (session 107) full-screen sends drawn from their buffer's left edge past its width under the wide view, on
# purpose: send -> reason
OVER_EXPECTED = {
    "D_002B6760": "capture.c: the menu capture, KH1_FS_XS into the PS2's 256-wide buffer at 0x3600 (FBW 4); a "
                  "port's buffer is the view's half wide (5.1an), the host's fill clips at FBW x 64 (5.1at)",
}

# (session 108) renderer-spec 3.1's memory map as block ranges [lo, hi) of 256 bytes: (lo, hi, name)
REGIONS = (
    (0x0000, 0x0E00, "display (CT24 512 x 448)"),
    (0x0E00, 0x1A00, "Z area (Z24 512 x 384; the message font at 0x1000, PSMT8H at 0x1800, the 640-wide buffer "
                     "at 0x1180)"),
    (0x1A00, 0x2600, "3D target (CT32 512 x 384)"),
    (0x2600, 0x3600, "room background textures"),
    (0x3600, 0x3A00, "texture slot 0x3600 (field uploads, fonts, menu images, renderer B CLUT 0x3700)"),
    (0x3A00, 0x3D7C, "off-screen buffer 0x3A00 (shadows, texspot, crossfade; face CLUT 0x3C00)"),
    (0x3D7C, 0x3E00, "window font and its CLUT 0x3DFC"),
    (0x3E00, 0x4000, "room and UI CLUTs"),
)
# sends whose drawn blocks leave their FBP's region or the PS2's footprint on purpose: (send, region's
# first block, or "wide" for blocks past the PS2's footprint) -> reason
BLOCK_EXPECTED = {
    ("D_002A5620", 0x3A00): "sceneeff.c: the depth blur's half-size capture, 512 x 192 CT32 at 0x3600 spans "
                            "0x3600 .. 0x3C00 on the PS2 too (over the off-screen buffer, rewritten before its "
                            "next use)",
    ("D_002A5A90", 0x3A00): "the depth blur's capture, as D_002A5620's (the same buffer)",
    ("D_002A5620", "wide"): "the depth blur's capture at the view's half (x 0 .. 338.8) stays inside its FBW 8 but "
                            "reaches the right halves of its pages the PS2's 256 leave alone: 0x3680 .. (the "
                            "menus' CLUT 0x3680, uploaded per draw) and 0x3A80 .. (the off-screen buffer, redrawn "
                            "each frame); scratch there as the left halves are on the PS2 (5.1at, 5.1av)",
    ("D_002A5A90", "wide"): "the depth blur's capture, as D_002A5620's",
    ("D_002A6960", 0x0E00): "brightfade.c case 2: the frame copy into the display as 640 x 448 CT24 runs to "
                            "block 0x1180 over the Z area's first rows on the PS2 too (movies, 4:3)",
    ("D_002B6760", "wide"): "capture.c: the menu capture stretched into its 256-wide buffer (OVER_EXPECTED) "
                            "wraps into blocks 0x3900 .. 0x393F; a port's buffer is the view's half (5.1an)",
    # (session 109) the off-screen buffer's 256 x 256 CT32 (renderer-spec 3.4) runs to block 0x3DFF, over the
    # window font (0x3D7C .. 0x3DFB) and its CLUT 0x3DFC on the PS2 too: the windows re-send the font's
    # uploads (func_001f82b0 -> func_001f8270, 4.12) before they draw, after the list's render-to-texture
    ("D_004F7820", 0x3D7C): "shadow.c func_001284a0: the shadow windows of 196 and 256 (D_002E27E0[1..2]) clear "
                            "rows 224 .. 255 of the off-screen buffer, the window font's blocks (4.12: re-sent "
                            "before the windows draw)",
    ("D_0035C4A0", 0x3D7C): "texspot: the eye overlay's 256 x 256 copy fills the whole off-screen buffer, the "
                            "window font's blocks with it (as D_004F7820's)",
    ("func_00135ed0", 0x3D7C): "objdraw: the crossfade of a texture 256 high (CROSSFADE_SIZES) fills rows 224 .. "
                               "255, the window font's blocks (as D_004F7820's)",
}
# (session 110) sends whose Z buffer writes leave its ZBP's region or the PS2's footprint on purpose: as
# BLOCK_EXPECTED
# BLOCK_EXPECTED; a Z buffer outside the Z area (Z_REGION) needs (send, its region's first block) here too
Z_REGION = 0x0E00
ZBLOCK_EXPECTED = {
    ("D_002A5620", "wide"): "sceneeff.c: the depth blur's half-size capture into 0x3600 has ZBUF 0x0E00 Z24 with ZMSK 0 "
                            "under TEST ZTE / ALWAYS, so it writes Z (0xFFFFFE) over its 256 x 192 at FBW 8 on the PS2 "
                            "too, after the 3D; at the view's half (x 0 .. 338.8) the same rows' x 256 .. 338 of the 3D "
                            "Z buffer (the message font at 0x1000 lives in the Z24 words' top byte, which a Z24 write "
                            "keeps). A port's capture writes no depth (5.1ax)",
    ("D_004F7820", 0x3600): "shadow.c func_001284a0: the shadow windows' Z16S at 0x3800 (FBW 4) over their 128 / 196 / "
                            "256 square, the texture slot's upper half (0x3800 .. 0x39FF at 256) on the PS2 too: the "
                            "slot is rewritten per draw (renderer-spec 3.1), after the list's render-to-texture",
}
# (session 110) sends that read texture blocks nothing before them in their picture drew or uploaded, on
# purpose (the image is loaded or drawn elsewhere): (send, the region's first block) -> what fills them
TEX_EXPECTED = {
    ("D_002A6960", 0x0E00): "brightfade.c case 2: the movie frame at 0x1180 (640 x 448 CT24), drawn there by the movie "
                            "overlay or func_0010b6c0 (renderer-spec 4.15 \"The 0x118000 area\")",
    ("D_002A6960", 0x1A00): "case 2's movie frame, as above: 640 x 448 CT24 from 0x1180 runs into the 3D target's "
                            "first blocks",
    ("D_002A6B70", 0x3600): "brightfade.c func_00106460: func_00106438 -> func_001091f8 just before the send uploads "
                            "the wipe's shape D_002C13A0 at 0x3600 (128 x 224, PSMT4)",
    ("D_002A6B70", 0x3A00): "func_00106460's shape CLUT, uploaded at 0x3A00 by func_001091f8 (func_00109180) with it",
}
# (session 110) a run-time send that reads what another drew just before it: send -> that send (the same variant)
TEX_AFTER = {"D_004F7C10": "D_004F7820"}
# (session 111) renderer B's step-3 callbacks (renderer-spec 4.3) draw their first sprite from the environment's
# TEX0: the part's texture step 2 (mdlgs.nostrict.c func_0015f488) just uploaded to 0x3600 (PSMT8, TBW 4) with
# its CLUT at 0x3700 (CT32 16 x 16) and pointed TEX0_1 at (STEP2_SRC's constants); their picture starts with
# that upload: send -> the part's size (None: the run-time variant's, "WxH").  The eye overlay's second sprite
# reads the eye image func_0015fa20(&D_005757A0) uploads between its two sends (64 x 64 PSMT8 at 0x3600, its
# CLUT at 0x3700, from the file: func_00175708), inside the blocks step 2's 128 x 128 part already covers, so
# session 110's TEX_EXPECTED entry for it is gone
STEP2_SRC = ("src/model/mdlgs.nostrict.c", "func_0015f488")
STEP2_AFTER = {"D_0035C4A0": (128, 128), "func_00135ed0": None}
# (session 111) the buffers a KH1_FS_U row's stretch assumes (u 0 .. 512 texels over the view's width, laid out
# like the 512-wide target): TEX0's TBP0 -> (its TBW, what it is); read as CT32 / CT24 (the same block order)
U_SOURCES = {0x1A00: (8, "the 3D target"), 0x0000: (8, "the display"),
             0x0E00: (8, "the Z area (a stored frame loaded 512 x 384 like the target)")}
U_PSMS = (0x00, 0x01)
# sends whose sprites read the TEX0 the send before them leaves (no TEX0 of their own): send -> the sends
# that can come before it (each one's last TEX0 of the sprite's context)
TEX_BEFORE = {"D_002A5AC0": ("D_002A5620", "D_002A5A90")}  # sceneeff.nostrict.c func_00103058, both modes
# (session 109) the render-to-texture sends outside the walk above (renderer-spec 3.4), checked the same way:
# - packets the game's own C builds at run time (tools/host/rtsends.c runs the builders under gcc -m32): the
#   shadow windows D_004F7820[i] / D_004F7C10[i] (func_001284a0 / func_00128738, one per size
#   D_002E27E0[i] from the ELF), and the texture crossfade func_00135ed0 for each image size below (the
#   model's texture, from the disc at run time: the slot 0x3600 holds up to 256 x 256);
CROSSFADE_SIZES = ((64, 64), (128, 128), (256, 128), (128, 256), (256, 256))
RT_SOURCES = ("tools/host/rtsends.c", "src/gfx/shadow.c", "src/gfx/gifpkt.c", "src/obj/objdraw.nostrict.c")
# - data packets the C finishes at run time: (file, the sends in order (one picture: the GS state carries
#   from one to the next), what they are); the file's `D_x.x0 = n;` / `.x3` / `.x4` stores give the tags
#   their QWC / ID / ADDR (the ELF holds zeros), and its `p->xNN = D_...` stores into the packet that
#   `p = (Pkt *)PLAT_UNCACHED(&D_x)` names move a sprite anywhere: its rectangle is its SCISSOR;
RT_DATA = (("src/gfx/texspot.nostrict.c", ("D_0035C4A0", "D_0035C550"),
            "texspot func_00175600: the eye overlay (renderer-spec 3.4 item 3)"),)
# - sends whose FRAME / XYZ words the C writes from a local: (the local, its values, why), each value's
#   writes evaluated (with the simple assignments before them in their function) instead of the data's
RT_BUILT = ("D_004F7820", "D_004F7C10", "func_00135ed0")
CVARS = {"D_002A6960": ("v", (512, 640), "brightfade.c case 2: func_001110d0's display width")}
# the block order inside a page: CT32 / CT24 (8 x 4 blocks of 8 x 8, a 64 x 32 page) and CT16 / CT16S
# (4 x 8 blocks of 16 x 8, a 64 x 64 page), GS manual 8.3
BLOCKS32 = ((0, 1, 4, 5, 16, 17, 20, 21), (2, 3, 6, 7, 18, 19, 22, 23),
            (8, 9, 12, 13, 24, 25, 28, 29), (10, 11, 14, 15, 26, 27, 30, 31))
BLOCKS16 = ((0, 2, 8, 10), (1, 3, 9, 11), (4, 6, 12, 14), (5, 7, 13, 15),
            (16, 18, 24, 26), (17, 19, 25, 27), (20, 22, 28, 30), (21, 23, 29, 31))
BLOCKS16S = ((0, 2, 16, 18), (1, 3, 17, 19), (8, 10, 24, 26), (9, 11, 25, 27),
             (4, 6, 20, 22), (5, 7, 21, 23), (12, 14, 28, 30), (13, 15, 29, 31))
# (session 110) the Z formats' block order is the colour one's with the block number XOR 24 (GS manual 8.3:
# the Z buffer's blocks start in the page's other half), and the 8 / 4 bit textures use the CT32 / CT16
# tables over 16 x 16 / 32 x 16 blocks (a 128 x 64 / 128 x 128 page); T8H / T4HL / T4HH live in CT32's bytes
_Z = lambda t: tuple(tuple(b ^ 24 for b in row) for row in t)  # noqa: E731
# PSM -> (block width, block height, the page's block order)
PSM_BLOCKS = {0x00: (8, 8, BLOCKS32), 0x01: (8, 8, BLOCKS32), 0x02: (16, 8, BLOCKS16),
              0x0A: (16, 8, BLOCKS16S), 0x13: (16, 16, BLOCKS32), 0x14: (32, 16, BLOCKS16),
              0x1B: (8, 8, BLOCKS32), 0x24: (8, 8, BLOCKS32), 0x2C: (8, 8, BLOCKS32),
              0x30: (8, 8, _Z(BLOCKS32)), 0x31: (8, 8, _Z(BLOCKS32)), 0x32: (16, 8, _Z(BLOCKS16)),
              0x3A: (16, 8, _Z(BLOCKS16S))}

# (session 112) the CLUT buffer (GS manual 3.4.6 / 4.3.4): TEX2's fields, the indexed PSMs (8 and 4 bit) and
# the 16 slots of 16 CT32 entries a load fills (an 8-bit CLUT all of them from CSA, a 4-bit one slot CSA)
TEX2_MASK = (0x3F << 20) | (0x3FFF << 37) | (0xF << 51) | (1 << 55) | (0x1F << 56) | (0x7 << 61)
PSM8, PSM4 = (0x13, 0x1B), (0x14, 0x24, 0x2C)
# sends whose sprites read a CLUT that no TEX0 / TEX2 in their picture loads, on purpose (the buffer holds it
# from another send's load): (send, the CLUT's CBP) -> who loads it
CLUT_EXPECTED = {}

# functions whose C writes both 4:3 edges on purpose (none today): "file:function" -> reason
LIT_EXEMPT = {}
LEFT, RIGHT = {0x7000, 0x6FE0, 0x6FC0}, {0x9000, 0x8FE0, 0x8FC0}
FUNC = re.compile(r"^[A-Za-z_][\w \*]*?\b(\w+)\s*\([^;{}]*\)\s*\{", re.M)
# a literal compared against (a loop bound, a range test) is not a coordinate
CMP = re.compile(r"[<>]=?\s*$")

SEND_C = re.compile(r"\bfunc_00106b18\s*\(\s*(?:\([^()]*\)\s*)?&?\s*(D_[0-9A-F]{8})\s*\)")
REF_C = re.compile(r"\bfunc_00106cd0\s*\(\s*(?:\([^()]*\)\s*)?&?\s*(D_[0-9A-F]{8})\s*,\s*(\d+|0x[0-9a-fA-F]+)\s*\)")
DECL = re.compile(r"\bextern\s+(u64|s64|u32|s32)\s+(D_[0-9A-F]{8})\s*\[\s*\]")
WRITE = re.compile(r"\b(D_[0-9A-F]{8})\s*\[\s*(\d+|0x[0-9a-fA-F]+)\s*\]\s*=(?!=)")
ROW = re.compile(r"\{\s*(D_[0-9A-F]{8})\s*,\s*([A-Z_0-9| ]+?)\s*,\s*\"([^\"]*)\"\s*(?:,\s*(-?\d+)\s*)?\}")
SIZE = {"u64": 8, "s64": 8, "u32": 4, "s32": 4}
XYZ_REGS = (0x04, 0x05, 0x0C, 0x0D)
# (session 109) a PACKED register's quadword as the A+D value it writes (GS manual 3.3.2): RGBAQ's four
# bytes, UV's two 14-bit fields, XYZ's x / y halfwords and 32-bit z (the run-time builders send these)
_XYZ = lambda lo, hi: (lo & 0xFFFF) | (lo >> 32 & 0xFFFF) << 16 | (hi & 0xFFFFFFFF) << 32  # noqa: E731
PACKED = {0x01: lambda lo, hi: (lo & 0xFF) | (lo >> 32 & 0xFF) << 8 | (hi & 0xFF) << 16 | (hi >> 32 & 0xFF) << 24,
          0x03: lambda lo, hi: (lo & 0x3FFF) | (lo >> 32 & 0x3FFF) << 16,
          0x04: _XYZ, 0x05: _XYZ, 0x0C: _XYZ, 0x0D: _XYZ}


def edge_literal(expr):
    """a 4:3 edge in an expression: a hex literal whose low halfword is one, or the decimal 28672 / 36864
    (the stored frame's float maths)"""
    return any(int(h, 16) & 0xFFFF in EDGES for h in re.findall(r"0x([0-9a-fA-F]+)", expr)) or \
        bool(re.search(r"(?<![\w.])(28672|36864)(\.0*f?)?(?![\w.])", expr))


def row_list(path):
    """fullscreen.c's rows as written: [(send, flags, name, off)]"""
    text = re.sub(r"/\*.*?\*/", "", open(path).read(), flags=re.S)
    m = re.search(r"\bkh1_fullscreen\[\]\s*=\s*\{(.*?)\n\};", text, re.S)
    if not m:
        sys.exit("fscheck: %s has no kh1_fullscreen[]" % path)
    rows = [(s, set(f.replace(" ", "").split("|")), n, int(o or 0)) for s, f, n, o in ROW.findall(m.group(1))]
    if len(rows) != len(re.findall(r"\{", m.group(1))):  # (#414) a row in a form ROW does not read would go unchecked
        sys.exit("fscheck: %s: %d rows, %d read" % (path, len(re.findall(r"\{", m.group(1))), len(rows)))
    return rows


def table(path):
    """fullscreen.c's rows: send -> (flags, name)"""
    return {s: (f, n) for s, f, n, _o in row_list(path)}


def ref_calls(img, layout):
    """(#414) the static packets the ELF queues by reference: (function, address, qwords) for each call of REF_FN
    with a0 built by lui / addiu; qwords is the last `li a1, n` before the call (its delay slot, then back to the
    call before), None when a1 is something else"""
    def word(a):
        return struct.unpack_from("<I", img.d, a - 0x100000 + 0x80)[0]
    out = []
    for site, fn, a in gp.callers(img, layout, REF_FN):
        n = None
        for pc in [site + 4] + list(range(site - 4, fn - 4, -4)):
            w = word(pc)
            if w >> 26 in (2, 3):
                break
            if w >> 16 == 0x2405:  # addiu a1, zero, n
                n = w & 0xFFFF
                break
        out.append((fn, a, n))
    return out


def c_sources(src):
    for dp, _dn, fn in sorted(os.walk(src)):
        for f in sorted(fn):
            if f.endswith(".c"):
                yield os.path.join(dp, f)


def header_sizes(inc):
    """the u64 / u32 arrays the headers declare (session 100: data_003D.h's D_003DAE40)"""
    sizes = {}
    for dp, _dn, fn in sorted(os.walk(inc)):
        for f in sorted(fn):
            if f.endswith(".h"):
                for t, n in DECL.findall(open(os.path.join(dp, f), errors="replace").read()):
                    sizes.setdefault(n, SIZE[t])
    return sizes


def scan_c(src, inc=os.path.join(ROOT, "include")):
    """the sends named in C, and every constant-index write: address -> [(word, expression, file:line)]; (#414) and
    the packets the C queues by reference: name -> (file, qwords)"""
    sends, writes, refs = {}, {}, {}
    hsizes = header_sizes(inc)
    for path in c_sources(src):
        text = open(path, errors="replace").read()
        rel = os.path.relpath(path, ROOT)
        for m in SEND_C.finditer(text):
            sends.setdefault(m.group(1), rel)
        for m in REF_C.finditer(text):
            refs.setdefault(m.group(1), (rel, int(m.group(2), 0)))
        sizes = dict(hsizes)
        sizes.update({n: SIZE[t] for t, n in DECL.findall(text)})
        for m in WRITE.finditer(text):
            sym, idx = m.group(1), int(m.group(2), 0)
            if sym not in sizes:
                continue
            end = text.find(";", m.end())
            expr = text[m.end():end]
            # a chained assignment's value is the last one
            expr = re.split(r"\bD_[0-9A-F]{8}\s*\[[^]]*\]\s*=(?!=)", expr)[-1].strip()
            line = text.count("\n", 0, m.start()) + 1
            addr = int(sym[2:], 16) + idx * sizes[sym]
            writes.setdefault(addr, []).append(("%s[%d]" % (sym, idx), expr, "%s:%d" % (rel, line)))
    return sends, writes, refs


def strip_ps2(text):
    """the text a port compiles: comments and `#ifdef KH1_PS2` (or `#ifndef`'s else) branches blanked,
    line numbers kept"""
    text = re.sub(r"/\*.*?\*/", lambda m: "\n" * m.group(0).count("\n"), text, flags=re.S)
    text = re.sub(r"//[^\n]*", "", text)
    out, stack = [], []
    for line in text.split("\n"):
        m = re.match(r"\s*#\s*(ifdef|ifndef|if|else|elif|endif)\b\s*(\S*)", line)
        if m:
            d, arg = m.groups()
            if d in ("ifdef", "ifndef", "if"):
                stack.append([arg == "KH1_PS2" and d != "if", d == "ifdef" and arg == "KH1_PS2"])
            elif d in ("else", "elif") and stack and stack[-1][0]:
                stack[-1][1] = not stack[-1][1]
            elif d == "endif" and stack:
                stack.pop()
            out.append("")
            continue
        out.append("" if any(drop for _ps2, drop in stack) else line)
    return "\n".join(out)


def literal_rects(src):
    """functions whose port C holds both a left and a right 4:3 edge literal: (file, function, line, lits)"""
    found = []
    for path in c_sources(src):
        text = strip_ps2(open(path, errors="replace").read())
        rel = os.path.relpath(path, ROOT) if path.startswith(ROOT) else path
        heads = [(m.start(), m.group(1)) for m in FUNC.finditer(text)] + [(len(text), None)]
        for (a, name), (b, _n) in zip(heads, heads[1:]):
            body = text[a:b]
            lo, hi = set(), set()
            for m in re.finditer(r"0x([0-9a-fA-F]+)", body):
                if CMP.search(body[max(0, m.start() - 4):m.start()]):
                    continue
                h = int(m.group(1), 16) & 0xFFFF
                (lo if h in LEFT else hi if h in RIGHT else set()).add(m.group(0))
            if lo and hi:
                found.append((rel, name, text.count("\n", 0, a) + 1, sorted(lo) + sorted(hi)))
    return found


def gif_regs(img, a, n):
    """(register, value, the value's address) for every register the GIF packets in n qwords at a write"""
    out, end = [], a + 16 * n
    while a < end:
        lo, hi = img.q(a)
        nloop, flg, nreg = gp.bits(lo, 0, 15), gp.bits(lo, 58, 2), gp.bits(lo, 60, 4) or 16
        pre, prim = gp.bits(lo, 46, 1), gp.bits(lo, 47, 11)
        rl = [gp.bits(hi, 4 * i, 4) for i in range(nreg)]
        a += 16
        if pre:
            out.append((0x00, prim, None))
        if flg == 0:
            for k in range(nloop * nreg):
                if a >= end:
                    break
                v, r = img.q(a)
                g = rl[k % nreg]
                out.append((r & 0xFF, v, a) if g == 0x0E else (g, PACKED.get(g, lambda lo, _hi: lo)(v, r), a))
                a += 16
        elif flg == 1:
            for k in range(nloop * nreg):
                q = img.q(a + 16 * (k // 2))
                out.append((rl[k % nreg], q[k % 2], a + 16 * (k // 2) + 8 * (k % 2)))
            a += ((nloop * nreg + 1) // 2) * 16
        else:
            a += 16 * nloop
    return out


def regs(img, head):
    """(register, value, the value's address) for every register a send's chain writes"""
    out, a, seen, stack = [], head, set(), []

    def payload(a, n):
        out.extend(gif_regs(img, a, n))

    for _ in range(1024):
        if a in seen or not img.ok(a):
            break
        seen.add(a)
        lo, _hi = img.q(a)
        qwc, tid, addr = lo & 0xFFFF, lo >> 28 & 7, lo >> 32 & 0x7FFFFFFF
        if tid in (0, 3, 4):
            if qwc and img.ok(addr, 16 * qwc):
                payload(addr, qwc)
            if tid == 0:
                break
            a += 16
        elif tid in (1, 7):
            if qwc:
                payload(a + 16, qwc)
            if tid == 7:
                break
            a += 16 + 16 * qwc
        elif tid == 2:
            if qwc:
                payload(a + 16, qwc)
            a = addr
        elif tid == 5:
            stack.append(a + 16 + 16 * qwc)
            a = addr
        elif tid == 6:
            if not stack:
                break
            a = stack.pop()
    return out


def sprites(img, head):
    return sprites_of(regs(img, head))


def sprites_of(rl):
    """each SPRITE a register list draws: (x0, x1, y0, y1 in sixteenths, u span in texels, textured, XYZ
    addresses, the two vertices' x, the FRAME and XYOFFSET its context's packet set (None: the
    environment's), the FRAME's address, the context's SCISSOR (None: the environment's), (session 110) its
    context's ZBUF, TEST and TEX0 (None: the environment's), its UV rectangle (u0, u1, v0, v1 in texels;
    None without two UV), PRIM's FST, its place in the register list, (session 111) its context)"""
    out, prim, vx, uv, env, at = [], 0, [], [], {}, {}
    for k, (r, v, a) in enumerate(rl):
        if r in (0x18, 0x19, 0x4C, 0x4D, 0x40, 0x41, 0x4E, 0x4F, 0x47, 0x48, 0x06, 0x07):
            env[r], at[r] = v, a
        elif r in (0x16, 0x17) and env.get(r - 0x10) is not None:  # (session 112) TEX2: TEX0's CLUT fields
            env[r - 0x10] = tex2_merge(env[r - 0x10], v)
        elif r == 0x00:
            prim, vx, uv = v & 0x7FF, [], []
        elif r == 0x03:
            uv.append((gp.bits(v, 0, 14) / 16, gp.bits(v, 16, 14) / 16))
        elif r in XYZ_REGS:
            vx.append((gp.bits(v, 0, 16), gp.bits(v, 16, 16), a))
            if prim & 7 == 6 and len(vx) == 2:
                (xa, ya, aa), (xb, yb, ab) = vx
                du = abs(uv[-1][0] - uv[-2][0]) if len(uv) >= 2 else 0
                uvr = (min(uv[-1][0], uv[-2][0]), max(uv[-1][0], uv[-2][0]), min(uv[-1][1], uv[-2][1]),
                       max(uv[-1][1], uv[-2][1])) if len(uv) >= 2 else None
                ctx = prim >> 9 & 1
                out.append((min(xa, xb), max(xa, xb), min(ya, yb), max(ya, yb), du, bool(prim & 0x10), (aa, ab),
                            (xa, xb), env.get(0x4C + ctx), env.get(0x18 + ctx), at.get(0x4C + ctx),
                            env.get(0x40 + ctx), env.get(0x4E + ctx), env.get(0x47 + ctx), env.get(0x06 + ctx),
                            uvr, bool(prim & 0x100), k, ctx))
                vx, uv = [], []
    return out


def tex2_merge(t, v):
    """(session 112) a TEX0 with a TEX2 write's fields (PSM, CBP, CPSM, CSM, CSA, CLD) in place of its own"""
    return t & ~TEX2_MASK | v & TEX2_MASK


def loads_of(rl):
    """(session 112) the writes that can load the CLUT buffer: (its place in the list, the register (TEX0_1 /
    TEX0_2 / TEX2_1 / TEX2_2), its value)"""
    return [(k, r, v) for k, (r, v, _a) in enumerate(rl) if r in (0x06, 0x07, 0x16, 0x17)]


def uploads_of(rl):
    """(session 110) each image transfer a register list starts (TRXDIR 0 host -> local, 2 local -> local):
    (its place in the list, DBP in blocks, DBW, DPSM, the destination's pixel rectangle)"""
    out, reg = [], {}
    for k, (r, v, _a) in enumerate(rl):
        if r in (0x50, 0x51, 0x52):
            reg[r] = v
        elif r == 0x53 and gp.bits(v, 0, 2) in (0, 2) and 0x50 in reg and 0x51 in reg and 0x52 in reg:
            bb, pos, trx = reg[0x50], reg[0x51], reg[0x52]
            x, y, w, h = gp.bits(pos, 32, 11), gp.bits(pos, 48, 11), gp.bits(trx, 0, 12), gp.bits(trx, 32, 12)
            out.append((k, gp.bits(bb, 32, 14), gp.bits(bb, 48, 6), gp.bits(bb, 56, 6), (x, x + w, y, y + h)))
    return out


def covers(spans, lo, hi):
    """the x spans together cover lo .. hi (gaps up to a pixel)"""
    at = None
    for a, b in sorted(spans):
        if at is None:
            if a > lo + SLACK:
                return False
            at = b
        elif a <= at + 16:
            at = max(at, b)
    return at is not None and at >= hi - SLACK


def is_half(s):
    return abs(s[0] - X0) <= SLACK and abs(s[1] - XH) <= SLACK and s[3] - s[2] <= 200 * 16


def classify(sp):
    """the send's kind ('full', 'half' or None) and its full-screen sprites, each with its own kind"""
    full = [s for s in sp if s[1] - s[0] >= 16 * 16 and not is_half(s)]
    half = [s for s in sp if is_half(s)]
    if full and covers([(s[0], s[1]) for s in full], X0, X1):
        full = [s for s in full if s[1] > X0 + SLACK and s[0] < X1 - SLACK]
        return "full", [(s, "full") for s in full] + [(s, "half") for s in half]
    if half:
        return "half", [(s, "half") for s in half]
    return None, []


def view_x(expr, side16, x):
    """a C-written XYZ word's x under the wide view, in sixteenths: its x (an xyz() / XYZ() macro's first
    argument, else the word's low halfword) with PLAT_VIEW_* at the margin; when it names a local too, the
    data's x (what the C gives on the PS2) moved by the same at the margin less at 0, the local 0 (it moves
    both alike); None when it does not evaluate"""
    if "PLAT_VIEW" not in expr:
        return x
    m = re.match(r"\s*(?:xyz|XYZ)\s*\((.*)\)\s*$", expr, re.S)
    x_expr = m.group(1) if m else expr
    if m:  # the first argument: up to the first comma at depth 0
        depth = 0
        for i, c in enumerate(x_expr):
            depth += c == "(" or -(c == ")")
            if c == "," and depth == 0:
                x_expr = x_expr[:i]
                break
    x_expr = re.sub(r"\(\s*(?:u|s)(?:8|16|32|64)\s*\)|\(\s*f32\s*\)", "", x_expr)
    x_expr = re.sub(r"\b(0x[0-9a-fA-F]+|\d+)[uUlL]+\b", r"\1", x_expr)
    names = {}

    def val(side):
        names.update({"PLAT_VIEW_SIDE16": side, "PLAT_VIEW_W16": 8192 + 2 * side, "PLAT_VIEW_GX0": X0 - side,
                      "PLAT_VIEW_GX1": X1 + side})
        e = re.sub(r"\b(?!0x)[A-Za-z_]\w*\b", lambda n: str(names.get(n.group(0), 0)), x_expr)
        if not re.fullmatch(r"[\s\dxa-fA-F()+\-*/|&<>.]*", e):
            return None
        try:
            v = eval(e.replace("/", "//"), {"__builtins__": {}})
        except (SyntaxError, ZeroDivisionError, TypeError):
            return None
        return int(v) & 0xFFFF if not m else int(v)

    a = val(side16)
    if a is None or not set(re.findall(r"\b(?!0x)[A-Za-z_]\w*\b", x_expr)) <= set(names):
        b = val(0)
        return None if a is None or b is None else x + a - b
    return a


def wide_x(p, flags, writes, side16):
    """a sprite's x range under the wide view, in sixteenths: data XYZ stretched by the send's row (KH1_FS_X
    about the canvas, KH1_FS_XS from its left edge), C-written XYZ moved by what their PLAT_VIEW_* give;
    None when a C write does not evaluate"""
    xs = []
    for x, w in zip(p[7], p[6]):
        if w in writes:
            vs = [view_x(e, side16, x) for _w, e, _at in writes[w]]
            if None in vs:
                return None
            xs += vs
        elif "KH1_FS_X" in flags:
            xs.append(X0 - side16 + (x - X0) * (8192 + 2 * side16) / 8192)
        elif "KH1_FS_XS" in flags:
            xs.append(X0 + (x - X0) * (8192 + 2 * side16) / 8192)
        else:
            xs.append(x)
    return min(xs), max(xs)


def overrun(sp, flags, writes, side16):
    """(session 107) a send drawn from its buffer's left edge past its FRAME's width (FBW x 64) under the
    wide view: (pixel x0, x1, FBW x 64) of the sprites drawn into one frame together (a set of columns is one
    picture), else None.  A send stretched over the view (its left edge before the buffer's) draws into the
    view's own target, which a port sizes to the view; one that keeps the left edge and grows to the right
    (a buffer of the PS2's width) runs into the blocks after it (5.1as).  The environment's frame (no FRAME
    in the packet) is the target or the display: the view's in a port, not checked"""
    by = {}
    for p in sp:
        if p[8] is None:
            continue
        xr = wide_x(p, flags, writes, side16)
        if xr is None:
            continue
        off = gp.bits(p[9], 0, 16) if p[9] is not None else X0
        by.setdefault(p[8] & 0xFFFFFFFF, []).append(((xr[0] - off) / 16, (xr[1] - off) / 16))
    for frame, rs in sorted(by.items()):
        px0, px1, width = min(r[0] for r in rs), max(r[1] for r in rs), gp.bits(frame, 16, 6) * 64
        if px0 >= -2 and px1 > width + 1:
            return px0, px1, width
    return None


def sprite_rect(p, flags, writes, side16, free=frozenset()):
    """(session 110, from frame_rects) one sprite's drawn pixel rectangle (x0, x1, y0, y1) in its frame, x
    under the wide view at side16; None when a C write does not evaluate, the SCISSOR leaves nothing or a
    moved sprite (`free`) has no SCISSOR"""
    xr = wide_x(p, flags, writes, side16)
    if xr is None:
        return None
    xo = gp.bits(p[9], 0, 16) if p[9] is not None else X0
    yo = gp.bits(p[9], 32, 16) if p[9] is not None else 0x7400
    r = [(xr[0] - xo) / 16, (xr[1] - xo) / 16, (p[2] - yo) / 16, (p[3] - yo) / 16]
    sc = p[11]
    stretched = flags & {"KH1_FS_X", "KH1_FS_XS"} or any(
        "PLAT_VIEW" in e for w in p[6] for _w, e, _at in writes.get(w, ()))
    if sc is not None and not stretched:
        s4 = (gp.bits(sc, 0, 11), gp.bits(sc, 16, 11) + 1, gp.bits(sc, 32, 11), gp.bits(sc, 48, 11) + 1)
        if free & set(p[6]):
            r = list(s4)
        r = [max(r[0], s4[0]), min(r[1], s4[1]), max(r[2], s4[2]), min(r[3], s4[3])]
        if r[0] >= r[1] or r[2] >= r[3]:
            return None
    elif free & set(p[6]):
        return None
    return tuple(r)


def z_writes(p):
    """(session 110) the sprite writes Z: its packets set its context's ZBUF with ZMSK 0, and its TEST (the
    packet's, else the environment's, assumed on) has ZTE; ZTST NEVER writes nothing"""
    if p[12] is None or gp.bits(p[12], 32, 1):
        return False
    return p[13] is None or (gp.bits(p[13], 16, 1) and gp.bits(p[13], 17, 2) != 0)


def target_rects(sp, flags, writes, side16, free=frozenset(), z=False):
    """(session 108) the pixel rectangle each FRAME the sprites set is drawn over: {(base, FBW, PSM): (x0, x1,
    y0, y1)}, x under the wide view at side16 (0: the PS2); a frame drawn from before its left edge
    (stretched over the view: the port's target is the view's size) or a C write that does not evaluate is
    left out.  (session 109) a sprite the view does not stretch is clipped by its context's SCISSOR when the
    packets set one, and a sprite with an XYZ word in `free` (moved by the C at run time) is its whole
    SCISSOR.  (session 110) z: the Z buffers the sprites write instead (z_writes; ZBP, the frame's FBW, the
    Z PSM), over the same rectangles"""
    by = {}
    for p in sp:
        if p[8] is None or (z and not z_writes(p)):
            continue
        r = sprite_rect(p, flags, writes, side16, free)
        if r is None:
            continue
        key = fmt(p[8]) if not z else (gp.bits(p[12], 0, 9) * 32, gp.bits(p[8], 16, 6), gp.bits(p[12], 24, 4) | 0x30)
        by.setdefault(key, []).append(r)
    out = {}
    for key, rs in by.items():
        x0, x1 = min(r[0] for r in rs), max(r[1] for r in rs)
        if x0 < -2:
            continue
        out[key] = (max(0, x0), x1, max(0, min(r[2] for r in rs)), max(r[3] for r in rs))
    return out


def frame_rects(sp, flags, writes, side16, free=frozenset()):
    """target_rects keyed by the FRAME word (session 108's form)"""
    out = {}
    for p in sp:
        if p[8] is not None:
            out.setdefault(fmt(p[8]), p[8] & 0xFFFFFFFF)
    return {out[k]: r for k, r in target_rects(sp, flags, writes, side16, free).items()}


def blocks(frame, rect):
    """the GS memory blocks (256 bytes each) the pixel rectangle covers in the frame (FBP, FBW, PSM): x past
    FBW x 64 runs into the next pages as on the GS; None for a PSM not in PSM_BLOCKS"""
    return blocks_at(fmt(frame), rect)


def fmt(frame):
    """a FRAME word as (base block, width in 64s, PSM)"""
    return gp.bits(frame, 0, 9) * 32, gp.bits(frame, 16, 6), gp.bits(frame, 24, 6)


def blocks_at(where, rect):
    """(session 110) blocks() for a buffer given as (base block, width in 64s, PSM): a frame, a Z buffer
    (PSM 0x30 ..), a texture or an upload's destination"""
    base, fbw, psm = where
    if psm not in PSM_BLOCKS:
        return None
    bw, bh, order = PSM_BLOCKS[psm]
    pw, ph = bw * len(order[0]), bh * len(order)
    x0, x1, y0, y1 = int(rect[0]), int(-(-rect[1] // 1)), int(rect[2]), int(-(-rect[3] // 1))
    out = set()
    for y in range(y0 - y0 % bh, y1, bh):
        for x in range(x0 - x0 % bw, x1, bw):
            page = (y // ph) * max(fbw * 64 // pw, 1) + x // pw
            out.add((base + page * 32 + order[y % ph // bh][x % pw // bw]) & 0x3FFF)
    return out


def region(b):
    return next((r for r in REGIONS if r[0] <= b < r[1]), None)


def spans(bs):
    """sorted blocks as 'lo .. hi' ranges (hi inclusive)"""
    out, run = [], None
    for b in sorted(bs):
        if run and b == run[1] + 1:
            run[1] = b
        else:
            run = [b, b]
            out.append(run)
    return ", ".join("0x%04X" % a if a == z else "0x%04X .. 0x%04X" % (a, z) for a, z in out)


# (session 116) every block a send's FRAME or ZBUF draws, PS2 and wide view: (key, label, function, "FRAME" /
# "ZBUF") -> blocks, filled by block_check for clut_cross
DRAWN = {}
# (session 116) render targets drawn over a boot or load CLUT (clutupload.py's list) on purpose: (send, the CLUT's
# writer) -> why the CLUT is right again before its readers. Nothing re-sends a boot or load CLUT unless it is
# listed here with the re-send, so any other overlap is a CLUT the PS2 reads broken too
RT_CLUT_EXPECTED = {
    ("D_004F7820", "func_001f2eb8"): "shadow.c func_001284a0: the shadow windows of 196 and 256 clear rows 224 .. 255 "
                                     "of the off-screen buffer, the window font's CLUT 0x3DFC with them; the windows "
                                     "re-send it (func_001f82b0 -> func_001f8270, renderer-spec 4.12) before they draw",
    ("D_0035C4A0", "func_001f2eb8"): "texspot: the eye overlay's 256 x 256 copy over the window font's CLUT 0x3DFC, "
                                     "re-sent as D_004F7820's",
    ("func_00135ed0", "func_001f2eb8"): "objdraw: a crossfade 256 high over the window font's CLUT 0x3DFC, re-sent as "
                                        "D_004F7820's",
}


def clut_cross(src, built_ok, verbose):
    """(session 116, renderer-spec 4.13 "Session 116") DRAWN against clutupload.py's boot and load CLUTs:
    (problems, overlaps found, unresolved CLUT destinations)"""
    sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
    import clutupload
    rows, cp, _seen, _where = clutupload.scan(src)
    static, unresolved = clutupload.static_cluts(rows)
    problems = ["clutupload: " + p for p in cp]
    for d, size, f in unresolved:
        if d not in clutupload.UNRESOLVED:
            problems.append("%s: a %s CLUT at %s (%s) whose blocks are not known: add it to clutupload.py's "
                            "SYMBOLIC or UNRESOLVED" % (f, clutupload.REVIEWED[f][0], d, size))
    found, used = 0, set()
    for (key, label, fn, what), bs in sorted(DRAWN.items(), key=lambda kv: kv[0][1:]):
        for blocks, when, writer, d in static:
            hit = bs & blocks
            if not hit:
                continue
            found += 1
            if verbose:
                print("%s (%s): its %s draws blocks %s, the %s CLUT %s (%s)%s" % (
                    label, fn, what, spans(hit), when, d, writer,
                    " (expected)" if (key, writer) in RT_CLUT_EXPECTED else ""))
            if (key, writer) in RT_CLUT_EXPECTED:
                used.add((key, writer))
            else:
                problems.append("%s (%s): its %s draws blocks %s over the %s CLUT %s (%s), which nothing re-sends: "
                                "broken on the PS2 too, or add the re-send to RT_CLUT_EXPECTED" % (
                                    label, fn, what, spans(hit), when, d, writer))
    for k in RT_CLUT_EXPECTED:
        if k not in used and (built_ok or k[0] not in RT_BUILT):
            problems.append("%s: in RT_CLUT_EXPECTED over %s's CLUT, but no longer drawn there" % k)
    return problems, found, unresolved


def block_check(s, fn, sp, flags, writes, side16, verbose, free=frozenset(), label=None):
    """(session 108) the problems of one send's drawn blocks, and the BLOCK_EXPECTED keys it used; label
    names a variant (session 109: a run-time build) in the messages, s stays BLOCK_EXPECTED's key.
    (session 110) the Z buffers its sprites write get the same check (ZBLOCK_EXPECTED)"""
    problems, used = [], set()
    key, s = s, label or s
    cfr = {fmt(p[8]) for p in sp if p[8] is not None and p[10] in writes}
    for z, what, expected in ((False, "FRAME", BLOCK_EXPECTED), (True, "ZBUF", ZBLOCK_EXPECTED)):
        ps2 = target_rects(sp, flags, writes, 0, free, z)
        wide = target_rects(sp, flags, writes, side16, free, z)
        for where in sorted(wide):
            bw, bp = blocks_at(where, wide[where]), blocks_at(where, ps2.get(where, wide[where]))
            if bw is None:
                problems.append("%s (%s): %s PSM 0x%02X has no block order in PSM_BLOCKS" % (s, fn, what, where[2]))
                continue
            DRAWN.setdefault((key, s, fn, what), set()).update(bw | bp)
            own = region(where[0])
            if z and own and own[0] != Z_REGION:
                if (key, own[0]) in expected:
                    used.add((z, key, own[0]))
                else:
                    problems.append("%s (%s): its ZBUF at 0x%04X is in %s, not the Z area: a live buffer, or add "
                                    "it to ZBLOCK_EXPECTED" % (s, fn, where[0], own[2]))
            if verbose:
                print("%s (%s): %s 0x%04X FBW %d PSM 0x%02X%s, blocks %s under the wide view (PS2: %s)" % (
                    s, fn, what, where[0], where[1], where[2],
                    " (written from C: the data's value)" if not z and where in cfr else "", spans(bw), spans(bp)))
            out = bw - bp
            if out:
                if (key, "wide") in expected:
                    used.add((z, key, "wide"))
                else:
                    problems.append("%s (%s): under the wide view its %s draws blocks %s, past the PS2's (%s): "
                                    "size its buffer to the view or add (send, \"wide\") to %sBLOCK_EXPECTED" % (
                                        s, fn, what, spans(out), spans(bp), "Z" if z else ""))
            for r in sorted({region(b) for b in bw} - {own}, key=lambda r: r[0] if r else -1):
                if r and (key, r[0]) in expected:
                    used.add((z, key, r[0]))
                    continue
                hit = {b for b in bw if region(b) == r}
                problems.append("%s (%s): its %s at 0x%04X (%s) draws blocks %s in %s: a live buffer, or add it "
                                "to %sBLOCK_EXPECTED" % (s, fn, what, where[0], own[2] if own else "?", spans(hit),
                                                         r[2] if r else "no region", "Z" if z else ""))
    return problems, used


def tex_rect(p):
    """(session 110) the texels a textured sprite reads: (TEX0's (TBP0, TBW, PSM), (u0, u1, v0, v1) inside
    its TW x TH), or a reason it cannot be read"""
    if not p[5]:
        return None, None
    if p[14] is None:
        return None, "the environment's TEX0"
    if not p[16] or p[15] is None:
        return None, "STQ coordinates"
    t = p[14]
    tw, th = 1 << gp.bits(t, 26, 4), 1 << gp.bits(t, 30, 4)
    u0, u1, v0, v1 = p[15]
    r = (max(0, int(u0)), min(tw, int(-(-u1 // 1)) or 1), max(0, int(v0)), min(th, int(-(-v1 // 1)) or 1))
    if r[0] >= r[1] or r[2] >= r[3]:
        return None, "UV outside its TW x TH"
    return ((gp.bits(t, 0, 14), gp.bits(t, 14, 6), gp.bits(t, 20, 6)), r), None


def clut_rect(t):
    """(session 110) the CLUT a TEX0 loads (CSM1): ((CBP, 1, CPSM), its rectangle in the CLUT's 16-wide
    buffer: 16 x 16 for PSMT8 / T8H, 8 x 2 for PSMT4 / T4HL / T4HH; session 112: from CBP's origin, CSA places
    it in the CLUT buffer, not in memory), or None"""
    psm, cbp, cpsm = gp.bits(t, 20, 6), gp.bits(t, 37, 14), gp.bits(t, 51, 4)
    if psm in PSM8:
        return (cbp, 1, cpsm), (0, 16, 0, 16)
    if psm in PSM4:
        return (cbp, 1, cpsm), (0, 8, 0, 2)
    return None


def clut_load(t, cbp01):
    """(session 112) what a TEX0 / TEX2 write does to the CLUT buffer (GS manual: CLD 1 loads, 2 / 3 load and
    copy CBP to CBP0 / CBP1, 4 / 5 load only when CBP differs from CBP0 / CBP1, then copy): the slots it
    fills ([] when it loads nothing), cbp01 updated in place (None: not known in this picture, taken as a
    load)"""
    psm, cbp, cld, csa = gp.bits(t, 20, 6), gp.bits(t, 37, 14), gp.bits(t, 61, 3), gp.bits(t, 56, 5)
    if psm not in PSM8 + PSM4 or cld == 0 or cld > 5:
        return []
    if cld in (4, 5) and cbp01[cld - 4] == cbp:
        return []
    if cld in (2, 3, 4, 5):
        cbp01[(cld - 2) % 2] = cbp
    return [(csa + i) % 16 for i in range(16)] if psm in PSM8 else [csa % 16]


def clut_reads(t):
    """(session 112) the CLUT buffer slots a sprite with this TEX0 reads, or [] for a PSM without a CLUT"""
    psm, csa = gp.bits(t, 20, 6), gp.bits(t, 56, 5)
    return [(csa + i) % 16 for i in range(16)] if psm in PSM8 else [csa % 16] if psm in PSM4 else []


def tex_check(s, fn, pics, verbose, label=None):
    """(session 110) the textures one picture's sprites read against the blocks drawn or uploaded before
    them in it (pics: [(sprites, uploads, flags, writes, free, check, loads)], in send order, the GS state
    carried; a picture with check False only draws: TEX_AFTER's send before this one); a read outside both
    is a finding unless (send, region's first block) is in TEX_EXPECTED.  At the PS2's coordinates: a
    sprite the wide view stretches reads the view's own target.  (session 112) The CLUT: each TEX0 / TEX2
    write (loads) that loads the CLUT buffer (clut_load) reads its CLUT's blocks then (against what is drawn
    or uploaded before it), and each sprite with an indexed PSM needs its slots loaded in the picture from
    its own CBP / CPSM (CSM1), else (send, CBP) is in CLUT_EXPECTED; a load with CSM2 is reported (not
    modelled).  Returns (problems, TEX_EXPECTED keys used, reads checked, reads skipped, CLUT reads checked,
    CLUT_EXPECTED keys used)"""
    problems, used, nread, nskip, nclut, cused = [], set(), 0, 0, 0, set()
    key, s = s, label or s
    have, slots, cbp01 = set(), [None] * 16, [None, None]
    ctx_t = {}

    def missing(miss, what):
        for r in sorted({region(b) for b in miss}, key=lambda r: r[0] if r else -1):
            if r and (key, r[0]) in TEX_EXPECTED:
                used.add((key, r[0]))
                continue
            problems.append("%s (%s): %s blocks %s in %s that nothing before it in the picture drew or uploaded: "
                            "add (send, region) to TEX_EXPECTED with what fills them" % (
                                s, fn, what, spans({b for b in miss if region(b) == r}), r[2] if r else "no region"))

    for pic in pics:
        sp, ups, flags, writes, free, check = pic[:6]
        lds = pic[6] if len(pic) > 6 else []
        ev = sorted([(p[17], 0, p) for p in sp] + [(u[0], 1, u) for u in ups] + [(l[0], 2, l) for l in lds],
                    key=lambda e: e[:2])
        for _k, kind, e in ev:
            if kind == 1:
                have |= blocks_at(e[1:4], e[4]) or set()
                continue
            if kind == 2:
                _k, r, v = e
                c = r & 1
                t = v if r < 0x10 else tex2_merge(ctx_t[c], v) if ctx_t.get(c) is not None else v
                if r < 0x10:
                    ctx_t[c] = v
                elif ctx_t.get(c) is not None:
                    ctx_t[c] = t
                fill = clut_load(t, cbp01)
                if not fill:
                    continue
                cl = clut_rect(t)
                if gp.bits(t, 55, 1):
                    problems.append("%s (%s): a CLUT load with CSM2 (CBP 0x%04X): not modelled" % (s, fn, cl[0][0]))
                    continue
                if verbose:
                    print("%s (%s): %s loads the CLUT from 0x%04X (CPSM 0x%X, CLD %d, slots %s)" % (
                        s, fn, "TEX0_%d" % (c + 1) if r < 0x10 else "TEX2_%d" % (c + 1), cl[0][0], cl[0][2],
                        gp.bits(t, 61, 3), "all" if len(fill) == 16 else fill[0]))
                if check:
                    missing((blocks_at(*cl) or set()) - have, "its CLUT load reads")
                for i in fill:
                    slots[i] = (cl[0][0], cl[0][2])
                continue
            p = e
            if p[5] and check:
                tr, why = tex_rect(p)
                stretched = flags & {"KH1_FS_X", "KH1_FS_XS"} or any(
                    "PLAT_VIEW" in x for w in p[6] for _w, x, _at in writes.get(w, ()))
                if p[14] is not None and clut_reads(p[14]):
                    nclut += 1
                    t = p[14]
                    want = (gp.bits(t, 37, 14), gp.bits(t, 51, 4))
                    bad = [i for i in clut_reads(t) if slots[i] != want]
                    if verbose:
                        print("%s (%s): reads the CLUT 0x%04X CPSM 0x%X (CSA %d, its TEX0's CLD %d)%s" % (
                            s, fn, want[0], want[1], gp.bits(t, 56, 5), gp.bits(t, 61, 3),
                            ", not loaded in the picture" if bad else ""))
                    if bad:
                        if (key, want[0]) in CLUT_EXPECTED:
                            cused.add((key, want[0]))
                        else:
                            problems.append("%s (%s): a sprite reads the CLUT 0x%04X (CSA %d) that no TEX0 / TEX2 "
                                            "in its picture loads (slots %s hold %s): add (send, CBP) to "
                                            "CLUT_EXPECTED with who loads it" % (
                                                s, fn, want[0], gp.bits(t, 56, 5), bad[0],
                                                "0x%04X" % slots[bad[0]][0] if slots[bad[0]] else "nothing"))
                if tr is None or stretched:
                    nskip += 1
                    if verbose:
                        print("%s (%s): a textured sprite not checked (%s)" % (s, fn, why or "stretched by the view"))
                else:
                    nread += 1
                    rb = blocks_at(*tr)
                    if rb is None:
                        problems.append("%s (%s): TEX0 PSM 0x%02X has no block order in PSM_BLOCKS" % (
                            s, fn, tr[0][2]))
                    else:
                        miss = rb - have
                        if verbose:
                            print("%s (%s): reads TEX0 0x%04X TBW %d PSM 0x%02X texels %g .. %g x %g .. %g: blocks "
                                  "%s%s" % (s, fn, tr[0][0], tr[0][1], tr[0][2], tr[1][0], tr[1][1], tr[1][2],
                                            tr[1][3], spans(rb), ", not drawn before: " + spans(miss) if miss else ""))
                        missing(miss, "reads")
            if p[8] is not None:
                r = sprite_rect(p, flags, writes, 0, free)
                if r is not None:
                    have |= blocks_at(fmt(p[8]), r) or set()
    return problems, used, nread, nskip, nclut, cused


def step2_regs(src):
    """(session 111) renderer B's step 2 (STEP2_SRC) as a register-list builder for a part of w x h: the CLUT
    and texture uploads and TEX0_1, from the C's constants; (None, a problem) when they are not found"""
    path, name = STEP2_SRC
    text = open(os.path.join(src, os.path.relpath(path, "src")), errors="replace").read()
    m = re.search(r"\b%s\s*\([^)]*\)\s*\{(.*?)\n\}" % name, text, re.S)
    body = m.group(1) if m else ""
    bb = [int(v, 16) << int(n) for v, n in re.findall(r"->x20\s*=\s*\(u64\)(0x[0-9a-fA-F]+)\s*<<\s*(\d+)\s*;", body)]
    t0 = re.search(r"->x40\s*=\s*\(\(u64\)t->x2 << 26\) \| \(\(u64\)t->x3 << 30\) \| (0x[0-9a-fA-F]+)ULL;", body)
    if len(bb) != 2 or not t0:
        return None, "%s %s: step 2's uploads / TEX0_1 not found: the callbacks' first sprites are not checked" % (
            path, name)
    tex0 = int(t0.group(1), 16)

    def build(w, h):
        lg = lambda n: max(n - 1, 0).bit_length()  # noqa: E731
        return [(0x50, bb[0], None), (0x51, 0, None), (0x52, 16 | 16 << 32, None), (0x53, 0, None),
                (0x50, bb[1], None), (0x51, 0, None), (0x52, w | h << 32, None), (0x53, 0, None),
                (0x06, tex0 | lg(w) << 26 | lg(h) << 30, None)]
    return build, None


def last_tex0(rl, ctx):
    """(session 111) the last TEX0 a register list writes for a context, or None"""
    return next((v for r, v, _a in reversed(rl) if r == 0x06 + ctx), None)


def source_check(s, fn, sp, flags, own, before, verbose):
    """(session 111) the buffers a send's textured sprites read against its fullscreen.c row: with KH1_FS_U each
    reads a U_SOURCES buffer at its TBW (the u-stretch's 512 texels are the target's width), with KH1_FS_UOWN
    a capture's own buffer (own: {(block, FBW): the capture}); without KH1_FS_U a full-screen sprite reading
    one of them over more than a texel is a copy the view does not stretch.  before: the TEX0 per context
    the sends before leave (TEX_BEFORE: {context: {TEX0}}), for a sprite with the environment's.  Returns (problems, reads)"""
    problems, n = [], 0
    for p in sp:
        if not p[5]:
            continue
        ts = {p[14]} if p[14] is not None else set(before.get(p[18], ()))
        if not ts:
            if "KH1_FS_U" in flags:
                problems.append("%s (%s): a stretched sprite with the environment's TEX0: add the sends before it to "
                                "TEX_BEFORE" % (s, fn))
            continue
        for t in ts:
            tbp, tbw, psm = gp.bits(t, 0, 14), gp.bits(t, 14, 6), gp.bits(t, 20, 6)
            src = U_SOURCES.get(tbp)
            cap = own.get((tbp, tbw))
            if "KH1_FS_U" in flags:
                n += 1
                what = "%s (%s): reads TEX0 0x%04X TBW %d PSM 0x%02X" % (s, fn, tbp, tbw, psm)
                if verbose:
                    print("%s: %s" % (what, src[1] if src else cap or "?"))
                if psm not in U_PSMS:
                    problems.append("%s under KH1_FS_U: not the target's CT32 / CT24 block order" % what)
                elif "KH1_FS_UOWN" in flags:
                    if not cap:
                        problems.append("%s under KH1_FS_UOWN: no capture's own buffer (%s)" % (
                            what, src[1] if src else (region(tbp) or (0, 0, "no region"))[2]))
                elif not src:
                    problems.append("%s under KH1_FS_U: a texture, not a buffer laid out like the target (%s)" % (
                        what, cap and "a capture's own buffer: KH1_FS_UOWN" or (region(tbp) or (0, 0, "no region"))[2]))
                elif tbw != src[0]:
                    problems.append("%s under KH1_FS_U: %s is %d wide (TBW %d)" % (what, src[1], src[0] * 64, src[0]))
            elif p[4] > 1 and (src and tbw == src[0] or cap) and s not in EXEMPT:
                problems.append("%s (%s): a full-screen sprite copies %s (u over %g texels) and its row has no "
                                "KH1_FS_U" % (s, fn, src[1] if src else cap, p[4]))
    return problems, n


class Overlay:
    """(session 109) the ELF's image with run-time state on top: 8-byte words the C stores ({address:
    value}) and buffers it builds ([(address, bytes)]), for regs()"""

    def __init__(self, base, words=None, bufs=()):
        self.base, self.words, self.bufs = base, dict(words or {}), list(bufs)

    def ok(self, a, n=16):
        return any(v <= a and a + n <= v + len(d) for v, d in self.bufs) or self.base.ok(a, n)

    def q(self, a):
        for v, d in self.bufs:
            if v <= a and a + 16 <= v + len(d):
                return struct.unpack_from("<QQ", d, a - v)
        lo, hi = self.base.q(a)
        return self.words.get(a, lo), self.words.get(a + 8, hi)


def c_eval(expr, names):
    """a C integer expression of literals and the given names (casts and suffixes dropped), as 64 bits;
    None when it holds anything else"""
    e = re.sub(r"\(\s*(?:u|s)(?:8|16|32|64)\s*\)", "", expr)
    e = re.sub(r"\b(0x[0-9a-fA-F]+|\d+)[uUlL]+\b", r"\1", e)
    e = re.sub(r"\b(?!0x)[A-Za-z_]\w*\b", lambda n: str(names[n.group(0)]) if n.group(0) in names else "?", e)
    if not re.fullmatch(r"[\s\dxa-fA-F()+\-*/|&<>~]*", e):
        return None
    try:
        return int(eval(e.replace("/", "//"), {"__builtins__": {}})) & (1 << 64) - 1
    except (SyntaxError, ZeroDivisionError, TypeError):
        return None


def cvar_words(s, var, value, writes, addrs):
    """(session 109) the C's writes of a send's words (addrs) with the local var = value: ({address: value},
    the words that do not evaluate). Each write's locals come from the simple `name = expr;` lines before it
    in its function, evaluated in order"""
    words, bad = {}, []
    for a in sorted(addrs & set(writes)):
        for word, expr, at in writes[a]:
            path, line = at.rsplit(":", 1)
            lines = open(os.path.join(ROOT, path), errors="replace").read().split("\n")[:int(line) - 1]
            body = []
            for ln in reversed(lines):
                if re.match(r"^[A-Za-z_].*\)\s*\{\s*$", ln):
                    break
                body.append(ln)
            names = {var: value}
            for ln in reversed(body):
                m = re.match(r"^\s*([a-z]\w*)\s*=\s*([^;=]+);\s*$", ln)
                if m and m.group(1) != var:
                    v = c_eval(m.group(2), names)
                    if v is not None:
                        names[m.group(1)] = v
            v = c_eval(expr, names)
            if v is None:
                bad.append("%s = %s (%s)" % (word, expr, at))
            else:
                words[a] = v
    return words, bad


def rt_data(img, src):
    """(session 109) RT_DATA's sends: [(name, register list, free XYZ addresses)] with the C's tag stores;
    a problem string for a file that no longer has them"""
    out, problems = [], []
    for path, chain, what in RT_DATA:
        text = open(os.path.join(src, os.path.relpath(path, "src")), errors="replace").read()
        words = {}
        for name in chain:
            a = int(name[2:], 16)
            st = {f: int(v, 0) for n, f, v in re.findall(r"\b(D_[0-9A-F]{8})\.x([034])\s*=\s*(\w+)\s*;", text)
                  if n == name}
            if "0" not in st or "3" not in st:
                problems.append("%s: %s's tag stores (.x0 / .x3) not found: %s is not walked" % (path, name, what))
                break
            lo = img.q(a)[0]
            lo = (lo & ~0xFFFF) | st["0"]
            lo = (lo & ~(0xFF << 24)) | st["3"] << 24
            if "4" in st:
                lo = (lo & 0xFFFFFFFF) | (st["4"] & 0xFFFFFFFF) << 32
            words[a] = lo
        else:
            free = set()
            m = re.search(r"\bp\s*=\s*\([^)]*\)\s*PLAT_UNCACHED\s*\(\s*&\s*(D_[0-9A-F]{8})\s*\)", text)
            if m:
                free = {int(m.group(1)[2:], 16) + int(o, 16)
                        for o in re.findall(r"\bp->x([0-9a-f]+)\s*=\s*D_[0-9A-F]{8}\.[ab]\b", text)}
            ov = Overlay(img, words)
            rl = [r for name in chain for r in regs(ov, int(name[2:], 16))]
            out.append((chain[0], "+".join(chain), rl, free, what))
    return out, problems


def rt_built(img, cc):
    """(session 109) the run-time builders' chains from tools/host/rtsends.c: [(name, variant, register
    list)], or a note why they were skipped"""
    lo, hi = img.q(0x002E27E0)
    sizes = struct.unpack("<4i", struct.pack("<QQ", lo, hi))[:3]
    args = [str(w) for w in sizes] + [str(n) for wh in CROSSFADE_SIZES for n in wh]
    with tempfile.TemporaryDirectory() as tmp:
        exe = os.path.join(tmp, "rtsends")
        cmd = [cc, "-m32", "-malign-double", "-std=gnu89", "-O1", "-w", "-fno-strict-aliasing", "-ffunction-sections",
               "-fdata-sections", "-DKH1_HOST", "-I" + os.path.join(ROOT, "include"), "-I" + os.path.join(ROOT, "host", "include"), "-I" + os.path.join(ROOT, "src"),
               "-Wl,--gc-sections", "-o", exe] + [os.path.join(ROOT, f) for f in RT_SOURCES] + ["-lm"]
        try:
            r = subprocess.run(cmd, capture_output=True, text=True)
            if r.returncode:
                return None, "%s -m32 failed (gcc-multilib?): the run-time builders were not checked" % cc
            out = subprocess.run([exe] + args, capture_output=True, text=True, check=True).stdout
        except (OSError, subprocess.CalledProcessError) as e:
            return None, "rtsends: %s: the run-time builders were not checked" % e
    chains = {}
    for line in out.splitlines():
        f = line.split()
        if len(f) == 5 and f[0] == "CHAIN":
            va = int(f[3], 16)
            ov = Overlay(img, bufs=[(va, bytes.fromhex(f[4]))])
            chains.setdefault((f[1], f[2]), []).extend(regs(ov, va))
    return [(n, v, rl) for (n, v), rl in chains.items()], "%d run-time builds (shadow sizes %s)" % (
        len(chains), "/".join(map(str, sizes)))


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--elf", default=os.path.join(ROOT, "SLPS_251.98"))
    ap.add_argument("--layout", default=os.path.join(ROOT, "layout.tsv"))
    ap.add_argument("--table", default=os.path.join(ROOT, "host", "port", "fullscreen.c"))
    ap.add_argument("--src", default=os.path.join(ROOT, "src"))
    ap.add_argument("--side16", type=int, default=1325,
                    help="the wide view's margin in canvas sixteenths (1325: 960 x 544, host/port/view.c)")
    ap.add_argument("--cc", default=os.environ.get("CC", "gcc"), help="the host C compiler (with -m32) for "
                    "tools/host/rtsends.c")
    ap.add_argument("-v", action="store_true")
    args = ap.parse_args()
    img = gp.Image(Path(args.elf))
    rows = table(args.table)
    offs = {s: o for s, _f, _n, o in row_list(args.table)}
    csends, writes, crefs = scan_c(args.src)
    sends = {}
    for _site, fn, a in gp.callers(img, Path(args.layout), SEND_FN):
        sends.setdefault("D_%08X" % a, "func_%08x" % fn)
    for s, f in csends.items():
        sends.setdefault(s, f)
    for fn, reg in OTHER_SENDERS:
        for _site, f, a in gp.callers(img, Path(args.layout), fn, reg):
            if img.ok(a):
                sends.setdefault("D_%08X" % a, "func_%08x" % f)

    problems, nfull, overs, bused, nframed = [], 0, set(), set(), 0
    tused, ntex, nskip, nsrc, nclut, cused = set(), 0, 0, 0, 0, set()
    # (#414) the packets queued by reference: name -> (who queues it, its qwords), beside the sends in `who`
    refs = {}
    for fn, a, n in ref_calls(img, Path(args.layout)):
        s = "D_%08X" % a
        n = n if n is not None else crefs.get(s, (None, None))[1]
        if n is None:
            problems.append("%s (func_%08x): queued by reference with a length neither the ELF nor the C gives" % (s, fn))
        elif img.ok(a, 16 * n):
            refs.setdefault(s, ("func_%08x, by reference" % fn, n))
    for s, (f, n) in crefs.items():
        if img.ok(int(s[2:], 16), 16 * n):
            refs.setdefault(s, ("%s, by reference" % f, n))
    who = {s: f for s, (f, _n) in refs.items()}
    who.update(sends)

    def walk(s):
        """the registers a send's chain, or a packet queued by reference, writes"""
        a = int(s[2:], 16)
        return regs(img, a) if s in sends else gif_regs(img, a, refs[s][1])

    def row(s):
        """the row that stretches s: a send's own, or for a packet queued by reference one with KH1_FS_REF"""
        flags, name = rows.get(s, (set(), None))
        return (flags, name) if ("KH1_FS_REF" in flags) == (s not in sends) else (set(), None)
    # (session 111) the captures' own buffers: the FRAME of every half-size sprite in the walk
    own = {}
    for s in sorted(who):
        a = int(s[2:], 16)
        if img.ok(a):
            for p, k in classify(sprites_of(walk(s)))[1]:
                if k == "half" and p[8] is not None:
                    own.setdefault(fmt(p[8])[:2], "%s's buffer" % s)
    step2, why = step2_regs(args.src)
    if why:
        problems.append(why)

    def tex(key, fn, pics, label=None):
        nonlocal problems, tused, ntex, nskip, nclut, cused
        tp, tu, nr, ns, nc, cu = tex_check(key, fn, pics, args.v, label)
        problems += tp
        tused |= tu
        ntex += nr
        nskip += ns
        nclut += nc
        cused |= cu
    for s in sorted(who):
        a = int(s[2:], 16)
        if not img.ok(a):
            continue
        allsp = sprites_of(walk(s))
        kind, sp = classify(allsp)
        if any(p[8] is not None for p in allsp):
            nframed += 1
            if s in CVARS:  # the C's values instead of the data's (session 109)
                var, values, _why = CVARS[s]
                addrs = {w for p in allsp for w in p[6] + (p[10],)}
                for v in values:
                    words, bad = cvar_words(s, var, v, writes, addrs)
                    problems += ["%s (%s): %s does not evaluate with %s = %d" % (s, sends[s], b, var, v) for b in bad]
                    wl = {a: e for a, e in writes.items() if a not in words}
                    rl = regs(Overlay(img, words), a)
                    lab = "%s (%s = %d)" % (s, var, v)
                    bp, bu = block_check(s, sends[s], sprites_of(rl), rows.get(s, (set(), None))[0],
                                         wl, args.side16, args.v, label=lab)
                    problems += bp
                    bused |= bu
                    tex(s, sends[s], [(sprites_of(rl), uploads_of(rl), rows.get(s, (set(), None))[0], wl,
                                       frozenset(), True, loads_of(rl))], lab)
            else:
                bp, bu = block_check(s, who[s], allsp, row(s)[0], writes, args.side16, args.v)
                problems += bp
                bused |= bu
                rl = walk(s)
                tex(s, who[s], [(allsp, uploads_of(rl), row(s)[0], writes, frozenset(), True, loads_of(rl))])
        flags, name = row(s)
        if "KH1_FS_U" in flags or kind:
            before = {}
            for b in TEX_BEFORE.get(s, ()):
                rb = regs(img, int(b[2:], 16))
                for c in (0, 1):
                    if last_tex0(rb, c) is not None:
                        before.setdefault(c, set()).add(last_tex0(rb, c))
            if s in TEX_BEFORE and all(p[14] is not None for p in allsp if p[5]):
                problems.append("%s: in TEX_BEFORE, but its sprites set their own TEX0" % s)
            sp_ = [p for p in allsp if p[5]] if "KH1_FS_U" in flags else [p for p, _k in sp]
            sp_p, n = source_check(s, who[s], sp_, flags, own, before, args.v)
            problems += sp_p
            nsrc += n
        if not kind:
            continue
        nfull += 1
        static = [(p, k) for p, k in sp if not any(w in writes for w in p[6])]
        textured = [p for p, _k in sp if p[5] and p[4] >= 255]
        cw = sorted({w for p, _k in sp for w in p[6] if w in writes})
        if args.v:
            print("%s %s (%s): %d sprites, %d with data XYZ, %d C-written XYZ words, %d copies; row %s%s" % (
                s, kind, who[s], len(sp), len(static), len(cw), len(textured),
                "|".join(sorted(flags)) or "none", " (exempt)" if s in EXEMPT else ""))
        o = overrun([p for p, _k in sp], flags, writes, args.side16)
        if o:
            overs.add(s)
            if args.v:
                print("%s (%s): draws x %.1f .. %.1f under the wide view, past its frame's %d%s" % (
                    s, who[s], o[0], o[1], o[2], " (expected)" if s in OVER_EXPECTED else ""))
            if s not in OVER_EXPECTED:
                problems.append("%s (%s): drawn past its frame's width under the wide view (x %.1f .. %.1f, "
                                "FBW x 64 = %d): size its buffer to the view or add it to OVER_EXPECTED" % (
                                    s, who[s], o[0], o[1], o[2]))
        if s in EXEMPT:
            if name:
                problems.append("%s is in EXEMPT and has a row (%s)" % (s, name))
            continue
        for k, want in (("full", "KH1_FS_X"), ("half", "KH1_FS_XS")):
            n = sum(1 for _p, kk in static if kk == k)
            if n and want not in flags:
                problems.append("%s (%s): %d %s sprite(s) with XYZ in data, and no %s row%s in %s" % (
                    s, who[s], n, k, want, "" if s in sends else " with KH1_FS_REF", os.path.relpath(args.table, ROOT)))
        if not static and flags & {"KH1_FS_X", "KH1_FS_XS"}:  # all from C: the C names the view instead
            problems.append("%s (%s): its XYZ are written from C, but its row stretches X too" % (s, who[s]))
        if textured and "KH1_FS_U" not in flags:
            problems.append("%s (%s): %d copy sprite(s) (u over %g texels) and no KH1_FS_U row" % (
                s, who[s], len(textured), max(p[4] for p in textured)))
        if "KH1_FS_X" in flags:  # (#414, #546) the offset the row keeps, from both edges of every strip in data
            xu = [(p[0] - X0, 16 * p[15][0], p[1] - X0, 16 * p[15][1]) for p, k in static
                  if k == "full" and "KH1_FS_U" in flags and p[5] and p[15]]
            # one texel a pixel: X's own start (below 0) when u starts at 0, else u's own; a copy that scales keeps none
            want = (min(t[0] for t in xu) or min(t[1] for t in xu)) if len(
                {x - u for t in xu for x, u in (t[:2], t[2:])}) == 1 else 0
            if want != offs[s]:
                problems.append("%s (%s): its row keeps an offset of %d sixteenths, the packet has %g" % (
                    s, who[s], offs[s], want))
        for p, k in sp:
            ws = [x for w in p[6] for x in writes.get(w, [])]
            if not ws:
                continue
            if k == "half":
                # a buffer of its own: its left edge stays 0x7000, its right edge is the view's half
                if not any("PLAT_VIEW" in e for _w, e, _at in ws):
                    problems.append("%s (%s): the half-size sprite's XYZ written from C (%s) without the view's "
                                    "width (PLAT_VIEW_W16 / 2)" % (s, who[s], ws[0][2]))
                continue
            for word, expr, where in ws:
                if flags & {"KH1_FS_X", "KH1_FS_XS"}:
                    # session 100: a send stretched by its row (static sprites beside C-written ones, the
                    # stored frame's zoom) keeps canvas units in C; the view there would count twice
                    if "PLAT_VIEW" in expr:
                        problems.append("%s (%s) writes %s = %s: the view's edge in a send its row stretches "
                                        "(canvas units there)" % (where, s, word, expr))
                    continue
                if "PLAT_VIEW" in expr or any(kk == word and pp in expr for kk, pp in WRITE_EXEMPT):
                    continue
                if edge_literal(expr):
                    problems.append("%s (%s) writes %s = %s: a 4:3 edge, not the view's (PLAT_VIEW_GX0 / GX1)" % (
                        where, s, word, expr))
    # (session 109) the render-to-texture sends outside the walk: data the C finishes, then the run-time builds
    nrt = 0
    data, dp = rt_data(img, args.src)
    problems += dp
    for key, label, rl, free, what in data:
        sp = sprites_of(rl)
        nrt += 1
        bp, bu = block_check(key, what.split(":")[0], sp, set(), {}, args.side16, args.v, frozenset(free), label)
        problems += bp
        bused |= bu
        if key in STEP2_AFTER and step2:  # (session 111) the part's texture renderer B's step 2 left
            rl = step2(*STEP2_AFTER[key]) + rl
            sp = sprites_of(rl)
        tex(key, what.split(":")[0], [(sp, uploads_of(rl), set(), {}, frozenset(free), True, loads_of(rl))], label)
    built, note = rt_built(img, args.cc)
    print("fscheck: " + note)
    byname = {(n, v): rl for n, v, rl in built or ()}
    for name, var, rl in built or ():
        nrt += 1
        bp, bu = block_check(name, "run time", sprites_of(rl), set(), {}, args.side16, args.v,
                             label="%s[%s]" % (name, var))
        problems += bp
        bused |= bu
        pics = [(sprites_of(r), uploads_of(r), set(), {}, frozenset(), False, loads_of(r))
                for r in [byname.get((TEX_AFTER.get(name), var))] if r is not None]
        if name in STEP2_AFTER and step2:  # (session 111) as the eye overlay's, at the variant's size
            rl = step2(*(STEP2_AFTER[name] or map(int, var.split("x")))) + rl
        tex(name, "run time", pics + [(sprites_of(rl), uploads_of(rl), set(), {}, frozenset(), True, loads_of(rl))],
            "%s[%s]" % (name, var))
    cx, ncx, unres = clut_cross(args.src, built is not None, args.v)
    problems += cx
    for s, (f, name) in rows.items():
        if "KH1_FS_REF" in f and s not in refs:
            problems.append("%s (%s): a row by reference (KH1_FS_REF), but %s" % (
                s, name, "it is a send's start" if s in sends else "nothing queues it"))
        elif "KH1_FS_REF" not in f and s not in sends:
            problems.append("%s (%s): a row in the table, but no send of it%s" % (
                s, name, ": queued by reference, it needs KH1_FS_REF" if s in refs else ""))
    for s in OVER_EXPECTED:
        if s not in overs:
            problems.append("%s: in OVER_EXPECTED, but no longer drawn past its frame's width" % s)
    for z, exp in ((False, BLOCK_EXPECTED), (True, ZBLOCK_EXPECTED)):
        for k in exp:
            if (z,) + k not in bused and (built is not None or k[0] not in RT_BUILT):
                problems.append("%s: in %sBLOCK_EXPECTED for %s, but no longer drawn there" % (
                    k[0], "Z" if z else "", "0x%04X" % k[1] if k[1] != "wide" else "the wide view"))
    for k in TEX_EXPECTED:
        if k not in tused and (built is not None or k[0] not in RT_BUILT):
            problems.append("%s: in TEX_EXPECTED for 0x%04X, but no longer read there" % k)
    for k in CLUT_EXPECTED:
        if k not in cused and (built is not None or k[0] not in RT_BUILT):
            problems.append("%s: in CLUT_EXPECTED for 0x%04X, but its CLUT is now loaded in the picture" % k)
    for s in EXEMPT:
        if s not in sends:
            problems.append("%s: in EXEMPT, but no send of it" % s)
    lits = literal_rects(args.src)
    for rel, name, line, ls in lits:
        key = "%s:%s" % (os.path.basename(rel), name)
        if args.v:
            print("%s:%d %s: both 4:3 edges as literals (%s)%s" % (rel, line, name, ", ".join(ls),
                                                                   " (exempt)" if key in LIT_EXEMPT else ""))
        if key not in LIT_EXEMPT:
            problems.append("%s:%d %s writes both 4:3 edges (%s): a full-screen rectangle built in C names the "
                            "view (PLAT_VIEW_GX0 / GX1) or is in LIT_EXEMPT" % (rel, line, name, ", ".join(ls)))
    for k in LIT_EXEMPT:
        if not any("%s:%s" % (os.path.basename(r), n) == k for r, n, _l, _ls in lits):
            problems.append("%s: in LIT_EXEMPT, but no longer writes both edges" % k)
    for p in problems:
        print("fscheck: " + p)
    print("fscheck: %d sends, %d packets queued by reference, %d full-screen (%d rows, %d exempt), %d C rectangles with both 4:3 edges, "
          "%d drawn past their frame's width (%d expected), %d sends setting FRAME and %d render-to-texture "
          "sends from the C (%d block overlaps expected), %d texture reads checked (%d skipped, %d from "
          "outside expected), %d stretched reads' sources checked, %d CLUT reads checked (%d loaded elsewhere), "
          "%d render-target overlaps of a boot or load CLUT (%d expected; %d CLUT uploads at blocks the C does not "
          "give), %d problems" % (
              len(sends), len(refs), nfull, len(rows), len(EXEMPT), len(lits), len(overs), len(overs & set(OVER_EXPECTED)),
              nframed, nrt, len(bused), ntex, nskip, len(tused), nsrc, nclut, len(cused), ncx, len(RT_CLUT_EXPECTED), len(unres), len(problems)))
    sys.exit(1 if problems else 0)


if __name__ == "__main__":
    main()
