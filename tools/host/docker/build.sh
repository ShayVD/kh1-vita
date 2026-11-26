#!/usr/bin/env bash
# Builds the host test image (Dockerfile next to this script) in the kh1fast colima VM.
#   tools/host/docker/build.sh [tag]       default tag: kh1-host-test:1
# DOCKER_HOST defaults to the kh1fast profile's socket; set it to use another daemon.
# It never touches the older kh1-host-tc image other sessions use.
# The build and the smoke run wait their turn in the machine's Docker queue (run.sh, docs/host-container.md);
# ENCORE_DQ=0 skips it.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
q=$here/../../../third_party/encore-docker/tools/docker/queue.py
# ENCORE_DQ=0 is checked here too: queue.py then execs the script without setting ENCORE_DQ_HELD, so the
# snippet in Encore's README alone would wrap the script again and again.
[ -n "${ENCORE_DQ_HELD:-}" ] || [ "${ENCORE_DQ:-1}" = 0 ] || ENCORE_DQ_LABEL="kh1-vita: build.sh ${*:-kh1-host-test:1}" exec python3 -I "$q" "$0" "$@"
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
