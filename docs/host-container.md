# The host test container

`make test` (tests/port_selftest.sh) is written for x86-64 Linux: GNU `sed -i`, `gcc -m32` for the 32-bit host
tests, and, when `arm-linux-gnueabihf-gcc` and `qemu-arm` are on the PATH, the NEON sections under qemu-arm. On this
Mac it runs in a Linux container in the `kh1fast` colima profile. The recipe for that image is
`tools/host/docker/Dockerfile` (issue #175).

## What the image has

Debian bookworm (amd64), as the older hand-made `kh1-host-tc` image, with all of its packages plus what `make test`
needed and that image lacked:

| Need | Package(s) |
| --- | --- |
| `make`, `gcc`, `gcc -m32` | make, gcc, lib32gcc-12-dev, libc6-dev-i386 |
| 32-bit runtime, MIPS binutils, valgrind | libc6:i386, libstdc++5:i386, binutils-mips-linux-gnu, valgrind |
| python3 | python3 |
| `shasum` (vita-port-kit's hw_run.sh) | perl |
| `git` (tools/check_no_assets.sh, hw_run.sh) | git |
| ARM cross compiler | gcc-arm-linux-gnueabihf, libc6-dev-armhf-cross |
| `qemu-arm` | qemu-user-static (`qemu-arm` is a wrapper round its `qemu-arm-static`, below) |

Three details:

- `-m32` support is installed as gcc-multilib's two parts, not the `gcc-multilib` package: on Debian
  `gcc-12-multilib` conflicts with `gcc-12-arm-linux-gnueabihf`, and apt refuses to install both.
- `/usr/include/asm` is linked to the x86-64 kernel headers, as `gcc-multilib` would have done (-m32 programs
  include `<asm/errno.h>` through `<errno.h>`).
- `qemu-arm` runs `qemu-arm-static -B 0x100000000 -L /usr/arm-linux-gnueabihf`. In the kh1fast VM (an arm64 VM)
  this amd64 image itself runs emulated, and qemu-arm's default 4 GiB guest space at 0x8000 cannot be reserved
  there (`Unable to reserve 0xfffff000 bytes of virtual address space at 0x8000`); a guest base above 4 GiB
  works. `-R` (a smaller reservation) instead hits an assertion in bookworm's qemu 7.2 (`end - 1 <=
  GUEST_ADDR_MAX`). The flag is passed on the command line rather than as `QEMU_GUEST_BASE`, so the VM's own
  x86 emulation does not pick it up from the environment.
- `git config --system safe.directory '*'`: the checkout is mounted from the Mac under another owner.

## Build

```sh
tools/host/docker/build.sh            # tag kh1-host-test:1
tools/host/docker/build.sh kh1-host-test:2
```

The script uses the kh1fast socket (`unix://$HOME/.colima/kh1fast/docker.sock`) unless `DOCKER_HOST` is set, builds
for `linux/amd64`, and ends with a smoke check (a `-m32` program with libc and libm, a static NEON program under
`qemu-arm`, `shasum`, `git`). It refuses the `kh1-host-tc` tag: other sessions still use that image, and this one
does not replace it. Start the profile first if it is down (`colima start kh1fast`). A first build takes a few
minutes (mostly apt downloads); bump the tag when the recipe changes, so a running session's image is not swapped
under it.

## Run

```sh
tools/host/docker/run.sh                       # make test
tools/host/docker/run.sh bash -c 'make test 2>&1 | tail -n 40'
IMAGE=kh1-host-test:2 tools/host/docker/run.sh
```

`run.sh` mounts the checkout at its own absolute path (not `/w`) and works there. A git worktree's `.git` is a file
naming the main repository's `.git/worktrees/<name>`, and its submodules' gitdirs are relative paths into that
directory, so for a worktree the script also mounts the main repository's `.git` read-only at its own path. Without
that, `git ls-files` (tools/check_no_assets.sh, the first step of `make test`) fails in the container.

The equivalent by hand, for a plain clone:

```sh
DOCKER_HOST=unix://$HOME/.colima/kh1fast/docker.sock docker run --rm --platform linux/amd64 \
  -v "$PWD:$PWD" -w "$PWD" kh1-host-test:1 make test
```

The VM's 4 CPUs are shared with other sessions; check `docker ps` first, and never stop a container you did not
start. The 32-bit binaries run under qemu-i386 (Rosetta runs no 32-bit code), so the -m32 sections are slow.

## Known failures

Checked 2026-11-18 (image `kh1-host-test:1`): `make test` passes the no-assets check and every step up to and
including `hw_game_test` and the perfcount, HUD, long, CLUT and CLUT-upload checks, then stops at ps2mc_test
(below). A full run takes about 20 minutes with the VM shared. The NEON tests were not reached by that run;
vu0r_mat_test built with arm-linux-gnueabihf-gcc passes under the image's `qemu-arm`.

- Under load, gcc has crashed once in the emulated VM (`internal compiler error: Segmentation fault`) on a file
  that then compiled three times out of three: rerun before suspecting the change.

- `tests/host/ps2mc_test.py` (the memory card reader's mc_test): fails only as a 32-bit binary under qemu-i386
  (directory reads); built 64-bit it passes. Issue #171.
- On macOS itself (not in the container), `make test` stops at the first GNU-only `sed -i` in
  tests/port_selftest.sh. Issue #170.
