#!/usr/bin/env bash
# Builds the host test image (Dockerfile next to this script) in the kh1fast colima VM.
#   tools/host/docker/build.sh [tag]       default tag: kh1-host-test:1
# DOCKER_HOST defaults to the kh1fast profile's socket; set it to use another daemon.
# It never touches the older kh1-host-tc image other sessions use.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
tag=${1:-kh1-host-test:1}
case "$tag" in kh1-host-tc|kh1-host-tc:*) echo "build.sh: refusing to retag $tag (other sessions use it)" >&2; exit 2;; esac
export DOCKER_HOST=${DOCKER_HOST:-unix://$HOME/.colima/kh1fast/docker.sock}
docker build --platform linux/amd64 -t "$tag" "$here"
# smoke check: gcc -m32 (32-bit long, libc and libm headers), a static NEON binary under qemu-arm, shasum, git
docker run --rm --platform linux/amd64 "$tag" bash -c '
  set -e
  printf "#include <stdio.h>\n#include <errno.h>\n#include <math.h>\nint main(void){return sizeof(long) != 4 || errno;}\n" > /tmp/t.c
  gcc -m32 -Wall -Werror /tmp/t.c -o /tmp/t -lm && /tmp/t
  printf "int main(void){return 0;}\n" > /tmp/a.c
  arm-linux-gnueabihf-gcc -static -mcpu=cortex-a9 -mfpu=neon -mfloat-abi=hard /tmp/a.c -o /tmp/a && qemu-arm /tmp/a
  echo x | shasum > /dev/null
  git --version; python3 --version; arm-linux-gnueabihf-gcc --version | head -n 1'
echo "built $tag"
