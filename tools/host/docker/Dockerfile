# The port's host test image: `make test` (tests/port_selftest.sh) on x86-64 Linux, including the
# gcc -m32 tests, the vita-port-kit runner test (tests/vita/hw_game_test.sh: shasum, git) and the
# NEON sections under qemu-arm. Build it with tools/host/docker/build.sh (docs/host-container.md).
# It is a superset of the older hand-made kh1-host-tc image (same Debian release and packages).
FROM debian:bookworm

ENV DEBIAN_FRONTEND=noninteractive LANG=C.UTF-8

# i386: libc6:i386 / libstdc++5:i386 run the 32-bit host binaries (as kh1-host-tc did).
# -m32 comes from gcc-multilib's two parts (lib32gcc-12-dev, libc6-dev-i386), not the metapackage:
# Debian's gcc-12-multilib conflicts with the ARM cross compiler (gcc-12-arm-linux-gnueabihf).
RUN dpkg --add-architecture i386 \
 && apt-get update \
 && apt-get install -y --no-install-recommends \
      make gcc lib32gcc-12-dev libc6-dev-i386 binutils valgrind file \
      libc6:i386 libstdc++5:i386 binutils-mips-linux-gnu \
      python3 perl git \
      curl ca-certificates xz-utils bzip2 \
      gcc-arm-linux-gnueabihf libc6-dev-armhf-cross qemu-user-static \
 && rm -rf /var/lib/apt/lists/*

# gcc-multilib would also have linked /usr/include/asm to the x86-64 kernel headers (-m32 includes <asm/...>).
RUN [ -e /usr/include/asm ] || ln -s x86_64-linux-gnu/asm /usr/include/asm

# port_selftest.sh looks for `qemu-arm`; Debian's qemu-user-static names it qemu-arm-static. The wrapper:
# - -B 0x100000000: in the kh1fast VM this amd64 image itself runs emulated, and qemu-arm's default 4 GiB
#   guest space at 0x8000 cannot be reserved there ("Unable to reserve 0xfffff000 bytes"); a guest base
#   above 4 GiB works (on a native x86-64 host too). -R instead trips an assertion in bookworm's qemu 7.2.
#   It is a flag, not QEMU_GUEST_BASE in the environment, so the VM's own x86 emulation never sees it.
# - -L: the ARM sysroot, for any test not linked -static.
RUN printf '#!/bin/sh\nexec qemu-arm-static -B 0x100000000 -L /usr/arm-linux-gnueabihf "$@"\n' > /usr/local/bin/qemu-arm \
 && chmod +x /usr/local/bin/qemu-arm \
 && command -v shasum && command -v git && command -v arm-linux-gnueabihf-gcc && qemu-arm-static --version | head -n 1

# The checkout is bind-mounted from the Mac (another owner): let git read it.
RUN git config --system --add safe.directory '*'

WORKDIR /w
CMD ["bash"]
