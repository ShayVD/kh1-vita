# Arms, legs and waists that are missing (#569, #381)

A character stands there without an arm, a leg or the waist, whole otherwise, for as long as it is there. Made anew, in
the next room or scene, it is most likely whole. Two players reported it: issue 381 on v0.3 (legs and waist) and issue
569 on v0.4.0 and v0.4.6 (Goofy, Jasmine and Maleficent, each short of other pieces).

**The cause this page fixes is one word of memory nobody writes.** Where the PS2 answers 0 whatever that word holds, the
Vita answers "not a number" for some values, and every bone below it is lost. The port now puts such a word to 0
(`aimfix=1`, the default) and says so in the log.

**It happens by itself, and the fix cures it.** Walk from Monstro's Chamber 3 into Chamber 4 with nothing put in by hand
("A natural case", below), and Goofy has no legs, trousers or hat. With `aimfix=1` he is whole, and the log names the two
words. On a Vita the same walk showed the same loss before the fix.

**What is not known:** whether each of the players' scenes had this cause. Their logs of v0.4.6 have been read, but that
version does not log the word. Everything they do show fits: the missing pieces hang on one aim bone, no part was refused,
no draw was left out, and both characters stood in a room that writes such words all the time ("Who leaves such a word").

## The fault

1. A new character gets three blocks from the game's heap, 64 bytes a bone each (`func_001617c0`,
   `decomp/src/model/mdldraw.nostrict.c`). The heap (`decomp/src/util/heap.c`) hands a block out as it is, with whatever
   was in it. One of them, `x150`, holds each bone's scale, angles and place, four rows of four words.
2. The game writes three words of a row. **Nobody ever writes the fourth word of the place** (`x150[bone].t[3]`): not
   `func_001617c0`, not the motions, not the blends.
3. The skeleton's pass (`func_001636d0`, `host/ovr/ik.c`) reads it for one kind of bone: an **aim** bone, which points
   at a joint. A character has two to four, at the top of an arm or a leg. The pass copies all four words of the place
   into the bone's matrix, and the two products after that multiply the fourth by 0.
4. The PS2's VU0 has no infinity and no NaN, so 0 times anything is 0. On the Vita's float unit 0 times an infinity or a
   NaN is a NaN. When the word's exponent bits are all set (`7f8.....` to `7fffffff`, `ff8.....` to `ffffffff`), the
   bone's matrix is a NaN, and so is the matrix of every bone below it.
5. Nothing writes the word again, so the limb is gone until the character is made anew, in other memory.

Every other value is harmless: the products then give the same bits as with a 0.

**Why a piece on another bone can go too.** The native objects' packed matrices (`natobjpack=1`) have no light rows of
their own. The shader reads the next bone's matrix there and multiplies it by a normal of 0 (`no_grp_build`,
`host/port/natobj.c`). With a NaN in it, the colour of the bone before it in the pack is a NaN. So Goofy's waistband,
the red band of his goggles and a part of the other leg go with the leg under bone 170. With `natobjpack=0`, which has a
matrix of zeros after each bone, only that leg goes.

**Weapons and shadows go with the limb.** A weapon's matrix is multiplied by the hand's, and the shadow is drawn from
the same matrices.

## Who leaves such a word

| Word | From |
| --- | --- |
| `fffffffe` | Letters. Each letter's packet has this word twice, always in the fourth place of a row (`text/fldtext.c`, `xyz`). Captions, message windows and menus make them every picture in blocks of the same heap (`gfx/dmapool.c`) |
| `fffffffe` | The slow change of colours in an animated wall texture (`func_00102118`, `decomp/src/gfx/texanim.c`): two packets a texture and picture, in blocks of the same heap that are given back at once. The word is the last one of a block of 64 bytes |
| `fffffffe` | The swaying picture under water and in heat (`func_001032b0`, `decomp/src/gfx/sceneeff.c`), every picture, in the same pool as the letters' packets |
| four bytes like a picture's, `ff91ceff` or `7f81a48f` | The picture behind the main menu: 256 x 192 with 24 bits a pixel, 0x24000 bytes of the same heap, given back when the menu closes (`game/pause.c`, `screen/capture.c` `func_0010a3e8`). Bright pixels make such words |
| `7fc00000`, `ffc00000` | A NaN the Vita made: an earlier dead limb, or an actor whose place was one (`nanwatch` lines). A model's matrices for one picture are in the same heap (`host/ovr/mdl.c`) |
| any other | Not known yet: worth a note on #569 |

The writers of the second and third row need no text on the screen. 27 of the disc's 252 rooms have one of them. The
wall textures: Monstro's six Chambers, Agrabah's Lamp Chamber and the Core of its cave, Hollow Bastion's Lift Stop and
End of the World's Giant Crevasse. The sway: all of Atlantica and the same Core. The log counts the first kind
(`clutcpu=1: N palette cross-fade sprites`, one word each). Its packets are blocks of their own, which begin at multiples
of 128 bytes, two bones, so its words land on bones with an even number only: Goofy's 154 and 170 and Jasmine's 10 can be
theirs, Maleficent's 205 cannot. Letters and the sway write anywhere in their pool and can reach any bone. What wrote
Maleficent's is not known.

How often is not known. Of 11 changes out of such a room in our console pictures one lost limbs. Made-up casts of real
models, laid over the heaps of six real PS2 memory images, lost a limb in
0.1 to 5.5 % of the loads. That is an order of magnitude, not a rate for the Vita.

## The fix

`ik_aim_words` in `host/ovr/ik.c`, at the top of the pass and so before both of its forms (the port's, and the game's
own C with `neon=` without bit 10) and before the check mode. It looks at the flags of each bone. For an aim bone that
stands at its own place, it reads the word, and an infinity or a NaN becomes 0, the VU0's answer.

- `aimfix=1` is the default; `aimfix=0` leaves the word as it was before this fix.
- Its cost, counted in the ARM object code (`-O2`): 7 instructions a bone, one of them a load of the flags the pass
  reads next anyway; 6 more with two loads for each of the two to four aim bones. It touches no other bone's row, so the
  pass's prefetch (`ikpf`) finds the cache as before. No time was measured.
- The mask `IK_AIM` names the bones whose word the pass reads: in the disc's 4,079 motions four bones in 3,909, two in
  169, one in one. A bone that takes its place from a joint also aims, but its word is never read, so it is neither
  changed nor counted (no motion on the disc has one).

## Reading the log

The lines come only in a window in which a word was put to 0, and only beside the native renderer's lines. So a log of a
build with this fix that has none had no bad word, but for two cases in which the word is put to 0 without a line: with
`renderer=gs`, or where the native shaders cannot be used; and after the last window before the game ends or crashes. A
log of an older build says nothing either way: all its counters look healthy while the limb is missing.

```
kh1-vita: aimfix=1: 4 aim bones' fourth words read as an infinity or a NaN, put to 0 (4 this run)
kh1-vita: aimfix: fffffffe in bone 16 of 293 of xa_ex_0010.mdls
```

- The first line counts the words since the last such line, and in the run. Each one is a limb that would have been
  missing until the character was made anew.
- The second kind names the first 16 of a run: the word (see the table above), the bone (from 0), the model's number of
  bones and its file. `a model with no actor` stands for one outside the game's actors, such as a menu's.
- Which limb a bone holds, for the models looked at (almost every motion on the disc aims four bones, the rest one or
  two):

  | Model | Arms | Legs |
  | --- | --- | --- |
  | Sora, `xa_ex_0010`; in scenes `xa_ex_7010` | 92, 197; 92, 312 | 16, 42 |
  | Donald, `xa_ex_0040` | 105, 142 | 13, 23 |
  | Goofy, `xa_ex_0050` | 18, 105 | 154, 170 (with the waistband) |
  | Jasmine, `xa_al_1000` | 10, 87 | 129, 139 |
  | Maleficent, `xa_ex_1090`; in scenes `xa_ex_7170` | 8, 107; 8, 205 (the right one) | none |

- **What it proves.** If such a line names the model of a character a player saw broken in the same scene on an older
  build, the scene had this cause. A limb that is missing on a build with `aimfix=1` has another one: then look at the
  `[O4] natobj` lines (parts refused, `reserve full`), at skipped draws, and run with `natobjsk=1`, whose `bad` counts a
  skinned mesh's draws with a matrix that is no number.

## The test key

`aimbad=1` **changes the game** and is for tests only; 0 is the default. It puts `fffffffe` into the fourth word of
every bone of each new character, as letters would. With `aimfix=0` the limbs are then missing; with `aimfix=1` the
picture is right. `aimbad=N` with N above 1 does it to bone N alone. The log says `aimbad=1 is ON` whenever it did
something.

On the host the two are `KH1_HOST_AIMFIX` and `KH1_HOST_AIMBAD`, and the counts are printed at the end.

## What was checked

`tests/host/aimbone_test.c` runs the real pass and the game's own C on made-up skeletons. Six bad words give the bits a
0 gives and are counted once. Six finite words change nothing. 600 skeletons with random flags show that the guard
misses no word the pass reads, and changes no other but that of a two-bone IK's second bone, which nothing reads.
Without the fix the test fails for all six bad words in both forms. Twelve mutants of `ik.c` are each caught.

In Vita3K:

| Run | Keys | Seen |
| --- | --- | --- |
| Deep Jungle fight, pictures 3201 and 3501 | none | the same bytes as the build before the fix |
| | `aimbad=1 aimfix=0` | Sora, Donald and Goofy without arms and legs, with heads and bodies; the Keyblade, the staff, the shield and the limbs' shadows gone |
| | `aimbad=1` | the same bytes as with no key; four words each for the three |
| | `aimbad=170 aimfix=0` | Goofy alone: one leg, a part of the other, the waistband and the red goggles band gone |
| | `aimbad=170 aimfix=0 natobjpack=0` | the leg alone |
| Destiny Islands' last night, pictures 3600 and 5000 | `aimbad=1 aimfix=0` | Sora, Kairi and Riku without arms and legs, whole otherwise; 197 of `natobjsk=1`'s 336 mesh rows with a matrix that is no number |
| | `aimbad=1` | the same bytes as with no key; 0 of 336 such rows |

With no key set, Destiny Islands (3600, 5000) and Traverse Town (3900, 4500, 5100) also give the same bytes as the build
before the fix, and in the gate's windows of its routes `di3scene` and `tt` every work counter is the same.

The Destiny Islands pictures need `natvbjoin=0` in the installed Vita3K (#453): without it they are torn with or without
these keys, and with the build before the fix.

### A natural case

`goto=12,7,17;12,8,24@4356 saveslot=5 skipscenes=1` stands in Monstro's Chamber 3 for about 1,600 frames and then goes to
Chamber 4. No test key puts a word anywhere.

| Where | Build | Seen in Chamber 4 |
| --- | --- | --- |
| Vita3K, held pictures 4750 to 5298 | 0.8.328, `aimfix=0` | Goofy without both legs, the trousers, the top of his hat and the band of his goggles, in 5 of 5 |
| | 0.8.328 | whole in 5 of 5; the log: `fffffffe in bone 154 of 191 of xa_ex_0050.mdls`, the same in bone 170 |
| A Vita, the same frames | 0.8.325, before the fix | the same pieces missing in 5 of 5; whole in 8 of 8 in Chamber 3 before it |

Coming from End of the World's first room, which has no such texture, he was whole in 3 of 3 on the Vita (0.8.324).

### The test key on a Vita

0.8.328, the Deep Jungle fight: `aimbad=170 aimfix=0` takes one leg and breaks off the other. `aimbad=170` leaves both
whole in the three pictures that show Goofy, and the log has `fffffffe in bone 170 of 191 of xa_ex_0050.mdls`.

## Is there another word like it?

Read in the code, not run, except where it says so. "Its own" means a word nobody writes that is later multiplied by 0.

| Code | A word of its own | Can it reach a picture? |
| --- | --- | --- |
| An aim bone's `x150` place, fourth word | yes | yes: this fault, fixed |
| `x150` scale row, fourth word | written by the pass only for the second bone of a two-bone IK; the blends copy and mix it | no: the blends use it for that bone alone, as an angle, and every pass writes it first. No motion on the disc has flag bit 26 (pass over the bone) on such an IK's first bone, no code sets it, and a blend starts only once a motion was posed (`obj/objmotion.nostrict.c` `func_00130660`) |
| The fourth words of `x150`'s other rows | yes | no: never read (the test puts bad words there) |
| The matrices `x154`, `x158` before the first pass and after a blend | whole matrices | no: with a poisoned heap no bit changed in 13,066 pairs of motions, 4,500 blends and 1,800 special cases |
| `skel.nostrict.c`, `host/ovr/skel.c`, the head's look `func_00163150` | no | no, but their products carry a NaN on |
| Weapons and other things on a bone (`obj/objdraw.c` `func_00136cc0`) | no | only with a dead limb's matrix; right again with the fix |
| Map objects | no | with bones they use the same pass and guard; without bones their matrix is written whole |
| Characters of the menus, the journal and the room's objects | no | the same `func_001617c0`, pass and guard |
| Gummi parts (`host/ovr/wmpose.c`, `gummi/ship.c`) | the course curve's matrix has one | no: it feeds only a word that is then replaced |
| The shadow (`func_00127960`, `func_00120ef0`) | no | only with a dead limb; right again with the fix |
| The matrices a model draws with (`func_001606d0`) | a bone without bit 30 in its parent word stays unwritten | only if a mesh named such a bone; `natobjsk=1` counts 0 of them in a healthy run |
| `func_00162ab8` (`model/mtxutil.nostrict.c`) | **yes**: two of the four words of its local `n`, the third times a 0 | perhaps: the two texture spots of `gfx/texspot.c` could land in a wrong place, no limb. Not run and not fixed |

**Can the last bone of a pack read past its end?** No. `no_grp_build` puts a matrix of zeros after the last bone and
counts it, so the row the shader reads there is 0. Parts with light have their own light rows after each bone.

## Versions

`host/ovr/ik.c`, `motion.c` and `forms.h` are the same files in v0.3, v0.4.0, v0.4.5 and v0.4.6, and the game's C that
makes the characters did not change either. So the fault is in all four, and issue 381 on v0.3 (legs and waist: what one
word on Goofy's bone 170 takes) fits it. That issue was closed as resolved by v0.4.0, which has the same code. Why v0.4.6
looks worse to the player of issue 569 than v0.4.0 is not explained: which characters are hit depends on what was in
memory before.
