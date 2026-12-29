# The shader cache: what a finished game leaves, and what to do with it

A player finished the whole game on the Vita and sent their vitaGL shader cache (`shaders-vitagl/v4/`: 211 files, 51
in `v/`, 160 in `f/`, 148 KB). This report reads it against the code, measures it, and lists the actions the evidence
supports. The player's files are input only. They are not in the repo and never go into it.

## 1. How the cache is named and used

**The port's cache is not vitaGL's fixed-function (FFP) cache.** vitaGL has two of them:

| cache | key | folder | written by |
| --- | --- | --- | --- |
| FFP shaders | `vert_shader_mask` / `frag_shader_mask` + combiner mask (the GL state bits) | `ux0:data/shader_cache/v31/` (`FFP_SHADER_CACHE_MAGIC` 31) | `ffp.c` (lines 823-1054) |
| custom shaders (`glShaderSource` + `glCompileShader`) | **XXH3_64 of the shader's source text** | `<root>/v4/` (`SHADER_CACHE_MAGIC` 4) | `custom_shaders.c` |

The port draws only through its own Cg shaders, so only the second cache applies. The player's folder holds only that
cache.

- **The path.** `host/vita/vgl_ui.c` sets the root with `vglSetShaderCachePath("ux0:data/kh1/shaders-vitagl")`.
  `shadercache=DIR` in config.txt is a test switch that points it elsewhere. `vglInit` adds `v<SHADER_CACHE_MAGIC>`
  (`vgl.c:237`). That makes `ux0:data/kh1/shaders-vitagl/v4/`.
- **The name.** `glCompileShader` (`custom_shaders.c:2347`) and the fork's `vglCompileShaderCacheKH1` (`:2393`) both
  build `%s/%s/%02X/%016llX.gxp`:
  - `v` or `f` for the shader's type;
  - the hash's top byte as a subfolder;
  - `XXH3_64bits(source, length)` with the length taken without the terminating zero.

  The name holds **no state bits**. It is a content hash, so a state can be recovered only by regenerating every
  candidate source and hashing it (section 2).
- **`v4`.** The version of `serialize_shader`'s file layout (`shared.h:305`, "increase whenever serialize_shader's
  layout changes"), not of the shaders. The layout is:
  1. `u32` matrix-uniform count and their parameter indices;
  2. `u32` uniform-block count and the blocks;
  3. the binding map, for GLSL only;
  4. the sized samplers, only with `HAVE_GLSL_TEXTURE_SIZE`;
  5. the GXP program.

  All 211 files have this layout: the GXP starts at byte 8 and runs to the end of the file.
- **Who compiles what** (`host/vita/vitagl.c`):
  - **Vertex shaders.** All 50 variants (`kh1_shader_vert_cg`, 0-49) compile in `kh1_vita_gxm_init` before the first
    frame, on every start.
  - **Fragment shaders.** They come from `kh1_shader_frag_cg(key)` through `vgl_shader.h`'s adapter (`frag_text`).
    Each compiles at its key's first draw, or at start for the keys in `progkeys.bin` (`progwarm=1`). Since #164, a
    key new to this console compiles on the `kh1_progasync` worker, which writes the cache file. Until it is done, the
    draws that need it are skipped.
  - **The UI.** `vgl_ui.c` compiles one vertex and one fragment shader at `vita2d_init`.
- **What a compile costs** (`docs/shader-prewarm.md`, measured on the Vita):
  - A cache read: 2-9 ms.
  - A compile by the runtime compiler: ~0.3-0.46 s per fragment shader. On a cold cache, the 49 vertex shaders took
    19.6 s at start.

## 2. The inventory

**Tools.** Neither is part of any build.

- `tools/vita/shaderkeys.c` hashes every source this commit can generate:
  - the 50 vertex variants;
  - the UI pair;
  - every fragment key over its fields, both `fasthalf` settings, and the frame-read keys in mode 1.

  It prints the state for each cache file whose name matches.
- `tools/vita/gxpstat.py` reads each file's GXP header: instruction counts, registers and parameter names. The header
  offsets follow Vita3K's `SceGxmProgram`. On all 211 files the primary program's offset and length land at the end of
  the program. No GXP disassembler is installed, so the counts come from the header, not from a disassembly.

### Vertex shaders: 51 of 51 match this commit

All 50 `kh1_shader_vert_cg` variants and the UI vertex shader are in the cache, under the exact hashes this commit's
sources give.

**Which vertex variants the game uses cannot be read from the cache.** Every start compiles all 50, so the cache always
holds all 50.

The sizes (instructions: primary + secondary program, one 64-bit USSE instruction each):

| variants | instructions | file |
| --- | --- | --- |
| 0-6, the plain ring's (pos / col / uv / stq / fog) | 5-9 | 0.3 KB |
| 7-13, native | 42-49 (+2) | 0.7-0.8 KB |
| 35-41, map | 36-98 (+2-5) | 0.7-1.3 KB |
| 14-20, skinned | 59-73 (+4-13) | 0.9-1.2 KB |
| 28-34, lit | 36-143 (+2-5) | 0.7-1.7 KB |
| 21-27, four-bone | 108-125 (+4-13) | 1.4-1.7 KB |
| 42-48, five-bone | 132-147 (+4-13) | 1.6-1.9 KB |
| 49, PPP quad | 226 (+20) | 2.5 KB |
| UI | 5 | 0.3 KB |

### Fragment shaders: 155 of 160 decoded

The 155 decoded fragment shaders are 154 generated keys plus the UI shader: 139 found by the search without
frame reads (mode 0) and 16 more by the frame-read search (mode 2). Each shader is one distinct state. The
cache does not record how many draws used each one, so the counts below are **distinct shaders, not draw counts**.
The breakdown below covers the 139 without a frame read; the frame reads have their own bullet.

- **The fast form dominates.** 115 shaders use the fast form; 79 of those are "direct", reading the texel straight from
  the interpolated coordinate. 23 use the exact form.
- **`fasthalf`.** Every fast-form match has `half=1`, the Vita's default. (The 24 `half=0` hits are exact-form shaders,
  where `half` is not read.)
- **Texture format:**

  | format | shaders |
  | --- | --- |
  | P8 | 50 |
  | RGBA8 | 38 (one of them the kept background's copy) |
  | P4 | 28 |
  | flat (no texture) | 14 (two of them DATE's set-up and clear) |
  | A1B5G5R5 | 8 |

  TEXA alpha appears in 20 shaders.
- **Texture function** (124 textured shaders): modulate 89, decal 14, highlight 10, highlight2 10, copy 1. TCC is on in 101. UV coordinates in
  60, ST/Q in 64.
- **Other state:**

  | state | shaders |
  | --- | --- |
  | fog | 37 |
  | `lin` (native draws, w-divided colour) | 34 |
  | alpha test with a discard | 39: 34 GREATER, 2 LESS, 2 GEQUAL, 1 NOTEQUAL |
  | REGION / CLAMP steps on an axis | 19 |

- **Blend pre-scale.** `320` (Cs × As, the usual alpha blend) in 80; none in 36; `321` in 14; others in 8.
- **DATE.** One set-up shader and one clear.
- **Frame reads (16, all exact form).**
  - Five are fetch 2, the shadow casters' per-bit mask `fbmsk 00000001`: flat, flat with a discard, flat with fog and
    a discard, an RGBA8 texture, and an RGBA8 + TEXA one with fog and `lin`.
  - Eleven are fetch 1, a FETCH blend that the shader runs itself, with ALPHA bytes `11`, `41`, `44` (three of them
    also with the mask), `58`, `64` and `d8`.

  So every `KH1ShaderKey` field family is in use, the frame-read ones included.

**The heaviest fragment shaders are small.**

- The heaviest are the frame reads, 70-76 instructions: `tex rgba8+texa` or `tex p8`, `modulate tcc stq fog lin
  discard-fail`, `fetch 44 fbmsk 00000001`. Next are the fetch-2 version of the first (65) and `fetch 41` (52).
- Without a frame read, the largest is 43 + 4 instructions: `tex rgba8 modulate tcc stq fog lin fast discard-fail
  greater pre 320`. The next ten are 39-42 with the same shape, the textured native draws with fog and an alpha test.
- Median: 17 instructions. Fast form median 15; exact form median 28.
- The lightest: the kept background's copy (1), DATE's clear (2), flat (5).

**The 5 fragment files no searched key names.**

- They are small: 7-17 instructions.
- Two have no parameters; three read `tex`, one of them also `u_b`. None reads `u_gltex`, which the adapter adds to
  every fragment source (an unused uniform is dropped from the GXP, so this proves nothing).
- They may come from a key with a field value outside the search's ranges, or from a `shadergen.c` before 2026-11-23,
  when it last changed.

Either way they cost nothing. vitaGL reads a file only under the name of a source this build generates, so a file no
source names is never read.

## 3. Is the cache portable to another console and firmware?

**Evidence for:**

- The cache key is the source text, nothing about the console. Any build with the same `shadergen.c`, `vgl_shader.h`
  and `vgl_ui.c` asks for the same 51 vertex names. 51 of 51 matched this commit.
- The files contain:
  - the serialised uniform indices;
  - the GXP program: the SGX543 code, parameter table and literals.

  They hold no console ID, no firmware version and no address. `unserialize_shader` hands the program to
  `sceGxmShaderPatcherRegisterProgram` as it is.
- GXP is the format retail games ship precompiled, and every Vita and PS TV has the same GPU.

**Limits:**

- vitaGL reads a cache file without checking it, and a bad file is a crash. The build therefore takes only files that
  pass `tools/vita/shaderseed.py`'s layout check. All 211 pass.
- The layout changes if the vitaGL build flags change (`HAVE_GLSL_TEXTURE_SIZE`, for example) without a new
  `SHADER_CACHE_MAGIC`. The console's own cache has the same weakness.
- **Not yet tested on a second console.**

## 4. The plan

### A. Ship a prebuilt cache in the VPK (implemented, on by default)

**Evidence.**

- 51 of 51 vertex shaders and 154 + 1 fragment shaders match this commit's sources.
- A cold cache costs 19.6 s of vertex compiles at the first start, measured in `docs/shader-prewarm.md`.
- A cold cache also costs ~0.35 s of worker compile per new fragment shader. Its draws are skipped meanwhile, so an
  object or effect appears 0.3-1 s late.

**The change.**

1. **Build.** `tools/vita/build.py`, through `tools/vita/shaderseed.py`, packs a cache folder as `app0:shaders/`. The
   folder comes from outside the repo:
   - `KH1_SHADER_SEED=DIR`;
   - otherwise `runtime/shaders-vitagl/` if it exists;
   - `KH1_SHADER_SEED=0` packs none.

   It takes only the `v<SHADER_CACHE_MAGIC>` folder of the vitaGL being built, and only files with vitaGL's name and
   layout. It writes the list to `app0:shaders/seed.txt`, whose first line names the set with a SHA-256 over the names
   and bytes.
2. **Boot.** `host/vita/vgl_ui.c` `seed_shader_cache`, right after `vglInit` and before the first shader compile:
   - It copies each listed file that the cache lacks, through a `.tmp` name and a rename.
   - It never overwrites the console's own file: the same name is the same source.
   - It then copies `seed.txt` into the cache, so every later start reads two small files and stops.
   - If any copy failed, the list is not stored and the next start tries again.
   - It logs `kh1-vgl: shaderseed=1: N shaders listed ..., K copied ..., in T ms`.
3. **Switch.** `shaderseed=0` in config.txt turns the copy off. For a cold-cache comparison, combine it with
   `shadercache=` pointing at a new folder.
4. **Tests.** `tests/host/shaderseed_test.c` covers the list's lines, the accepted paths (no `..`, the hash's
   subfolder, upper-case hex) and the copy-once check. It runs in `tests/port_selftest.sh`.

**Gain (estimated, to measure on the console).**

- **A new install:** the first start drops from ~19.6 s of vertex compiles to ~51 cache reads, about 0.1-0.5 s, plus
  the one-time copy of 211 files (148 KB), not measured.
- **Rooms reached for the first time:** up to 154 fragment compiles (about 54 s of worker time over the whole game)
  become cache reads, so nothing is drawn late the first time.
- **The VPK:** ~150 KB more.

**v0.4.6's seed (2026-12-28).** 237 files: v0.4.5's 211 and 26 more. The generator had not changed since v0.4.5, but
the start had: a new install with the 211 still compiled 12 fragment shaders.

- The 211 are byte for byte the files that Vita3K's cache holds under the same names, so a shader compiled there is as
  good as one compiled on a console.
- The 26 come from that cache: the 12 that the release build compiled at its start, and 14 more that routes had asked
  for and `tools/vita/shaderkeys.c` (mode 0) finds in the current sources. Shaders made in bulk by tests were left out.
- Vita3K, the first start of a new install (`shadercache=` a new folder, `shaderlog=1`): 197 shaders ready in 4,221 ms
  with the 211 (12 compiled, 2,422 ms the first of them), in 15 ms with the 237 (none compiled). Frame ~235 came at
  15.3 s, not 20.0 s. The copy took 90 ms.
- The owner's Vita, the first start after the update: 24 copied and 213 found in 2,805 ms, before the first picture and
  only once. A new install's 237 copies have not been timed on a console. If all of that time went into the 24 copies
  (117 ms each), they would take up to 28 s; v0.4.5 already copied 211.

**Risks.**

- **A stale seed.** Any change to `shadergen.c`'s output, to `vgl_shader.h`'s adapter or to the UI shaders renames
  the shaders. A seed from an older build then helps only for the shaders that did not change. The rest are dead
  weight, never a wrong shader. Run `tools/vita/shaderkeys.c` on the seed to see what still matches.

  Since 2026-12-29 (#563, #564) the generator writes two more kinds: a draw that reads a render target's alpha back (the
  ground under every character's shadow, the Stealth Sneak's cloak: mode 0 names them) and one that tests DATE itself (the
  Gummi ship's talking heads, fades: frame reads, mode 1 or 2). v0.4.6's seed has none of them: a new install compiles each at
  its first use until a seed made with this generator replaces it.

  Each release that changes the generator needs a fresh seed: play that build on a console (or use item B's bake),
  then repack. Adding the seed does not change the sources, so the rebuild with the seed is valid.
- **A bad file crashes vitaGL's reader.** The build checks the layout. The console's own files are never replaced.
- **First-boot copy time on a slow memory card:** unmeasured. The log line gives it.

**Console test.**

1. Install the 0.4.7 VPK built with `KH1_SHADER_SEED`. Then, without deleting the console's cache, start the game with
   `shadercache=ux0:data/kh1/shaders-seedtest` in config.txt; the folder must not exist yet.
2. Read the `shaderseed=1` line and `shaderlog=1`'s per-shader times (2-9 ms each, not ~300 ms).
3. Repeat with `shaderseed=0` and a new folder for the cold baseline.
4. A second start must log no copy.

### B. Prewarm at boot (exists; one extension, not implemented)

**Evidence.** `progwarm=1` (#152) and `progasync=1` (#164) already build a console's known programs at start, and
compile new fragment shaders off the GPU thread. With item A, a new install's first start still has no `progkeys.bin`,
so its programs link at first draw. Each costs a cache read plus a link, 2-9 ms, inside loads.

**Possible next step.** Ship a `progkeys.bin` seed. That needs the player's `ux0:data/kh1/progkeys.bin`, which pairs
each fragment key with a vertex variant. The shader cache alone does not give the pairing; it was not sent.

A related idea: a "bake" mode that compiles the 154 decoded fragment keys from a key list at start. It would make a
fresh seed for a new `shadergen.c` without replaying the game.

**Gain:** small, a few hundred ms spread over the first loads. **Risk:** low.

**Recommendation:** ask the player for `progkeys.bin` before building this.

### C. Replace heavy variants with hand-written shaders (not supported by the evidence)

- **Fragment shaders are already small.** The median is 17 instructions, and 115 of 154 use the fast form. The
  heaviest, 70-76, are frame reads: the shader runs the GS blend formula on the target's pixel because the GPU's blend
  cannot. A hand-written shader would have to do the same work.
- **The heaviest vertex shaders run per vertex, not per pixel.** These are PPP 226, five-bone ~147 and lit ~143.
- **No measurement shows GPU shader time limiting the frame rate.** The frame rate is mostly bound by the game's CPU
  work, with GS-worker waits.
- **Hand-written shaders would lose `tests/host/shadergen_test.c`'s check.** That test runs the generated text against
  the GS models.

Revisit this only if a GPU profile (`gpuprof`) shows a fill-bound scene. The candidates would then be:

- the `fetch 44` frame reads, 70-76 instructions;
- the 40-47 instruction `fog lin discard` textured shaders.

### D. Remove unused FFP state bits (not applicable)

- The port does not use vitaGL's FFP, so FFP state bits cost nothing here. Its shaders live in another folder, and the
  player's folder had none.
- In the port's own `KH1ShaderKey`, every field the generator reads appears in the decoded set, the frame-read
  fields included.
- Removing a field would not make shaders faster. It would only merge variants that the generator writes differently.

**Recommendation:** no action.

## 5. Reproducing this

1. Write the hashes to a file. The list is the cache's file names without `.gxp`; for example, from the cache folder,
   `find v4 -name '*.gxp'`, then strip the folders and the extension.
2. Build the hasher (on the host, from the repo root, with `third_party/vitaGL` checked out):

   ```bash
   cc -O2 -w -std=gnu99 -DKH1_HOST -Idecomp/include -Ihost/include -Ihost/vita -Ithird_party/vitaGL/source/utils -o /tmp/shaderkeys tools/vita/shaderkeys.c host/port/shadergen.c host/port/vertex.c host/port/depth.c
   ```

3. Decode the cache:

   ```bash
   /tmp/shaderkeys hashes.txt > keys.txt
   ```

   Mode 0, the default, takes about 4 minutes on an M-series Mac. Pass `2` as a second argument for the frame reads
   only (about 280 M keys, roughly 35 minutes); `1` runs both. It ends as soon as every file is named.

4. Measure the files:

   ```bash
   python3 -I tools/vita/gxpstat.py CACHE/v4 keys.txt > table.tsv
   ```
