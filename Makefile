# The PS Vita port of Kingdom Hearts Final Mix. The game's C lives in the kh1-decomp submodule (decomp/):
# src, ovl, nonmatchings, shift, include, out and the .tsv tables at this root are links into it, so the
# tools see one tree. Put your own SLPS_251.98 and LIBSSL.IRX in decomp/ (they are never committed).
PY ?= python3
DECOMP := decomp
# One VPK for every supported disc (docs/disc-support.md): the language comes from the user's disc at boot. LANG is
# not read (it is usually the shell's locale anyway).

.PHONY: all help decomp-inputs host-census vita vita-armcheck test test-linux test-linux-full test-linux-link check-assets
all: vita

help:
	@echo "make vpk RELEASE=0.3.8 build a versioned VPK into build/VPK/ (never overwrites an existing one): one VPK for"
	@echo "                      every supported disc, its data loaded from the user's disc at boot (docs/disc-support.md)"
	@echo "make vpk RELEASE=0.3.8 NAME=KH_VITA_REMIX_0.3.8   the same, with the package named NAME.vpk"
	@echo "make vpk RELEASE=0.4.5 NAME=KH_VITA_REMIX_v0.4.5 PUBLIC=1   a public release: the plain bubble title and"
	@echo "                      APP_VER from the version (0.4.5 -> 00.45), as x.y.0 releases get by themselves"
	@echo "                      reads one supported disc image for the translated programs: KH1_ISO=/path/x.iso, else"
	@echo "                      the first of runtime/iso/*.iso, runtime/ux0/data/kh1/kh1.iso, out/en.iso"
	@echo "make deps             build the local vitaGL (fork ggdrn/vitaGL-KH1) without installing it into the SDK"
	@echo "make import           check the decomp submodule pin and the build/work/ output area"
	@echo "make vita             the same as make vpk (needs VITASDK and make deps; docs/vita-build.md)"
	@echo "make host-census      compile the game C with gcc -m32 (KH1_HOST), link out/host/kh1-host"
	@echo "make vita-armcheck    the same code for ARM Linux, out/armlinux/kh1-arm, for qemu-arm"
	@echo "make test             the port's self-tests (no game data needed)"
	@echo "make test-linux       make test in the kh1-host-test container: the quick set (about 19-42 min), 60-minute limit"
	@echo "make test-linux-full  every test, the ARM NEON ones under qemu-arm too, 90-minute limit"
	@echo "make test-linux-link  every test's compile and link in the container, nothing run (minutes): run it at merge"

# What the port needs from a PS2 build: the data pieces cut from the ELF and the symbol tables. The
# links here reach the user's files in decomp/, made locally because the names must never be committed.
decomp-inputs:
	@test -f $(DECOMP)/Makefile || { echo "error: run git submodule update --init" >&2; exit 1; }
	@mkdir -p $(DECOMP)/out
	@ln -sfn $(DECOMP)/SLPS_251.98 SLPS_251.98
	@ln -sfn $(DECOMP)/LIBSSL.IRX LIBSSL.IRX
	@$(MAKE) --no-print-directory -C $(DECOMP) port-inputs
	@test -f out/gen/data.tsv || { echo "error: out/gen/data.tsv is missing: run make in decomp/ (the PS2 build)" >&2; exit 1; }

host-census: decomp-inputs
	@$(PY) -I tools/host/census.py --exe

# The VPK holds bytes of the user's ELF: never share it.
vita: vpk

vita-armcheck: decomp-inputs
	@$(PY) -I tools/vita/build.py --linux-arm

test: check-assets
	@$(PY) tests/host/config_profiles_test.py
	@mkdir -p $(DECOMP)/out
	@tests/port_selftest.sh

# The Linux selftest in the colima kh1fast container, with a limit that ends the container (docs/host-container.md).
# For an outer alarm, run tests/host/linux_selftest.sh directly: make does not pass SIGALRM on to it.
test-linux:
	@tests/host/linux_selftest.sh
test-linux-full:
	@tests/host/linux_selftest.sh --full
# #420: the quick set's compiles and links alone (gcc -m32 as on the Vita's 32 bits), for a merge: macOS make test skips
# every -m32 test, so a name a linked file starts to need breaks only the Linux link
test-linux-link:
	@tests/host/linux_selftest.sh --link

check-assets:
	@tools/check_no_assets.sh && echo "no-assets check: PASS"

.PHONY: vpk deps import
vpk:
	@$(PY) scripts/build_vpk.py $(if $(RELEASE),--version "$(RELEASE)",) $(if $(NAME),--name "$(NAME)",) $(if $(KH1_ISO),--iso "$(KH1_ISO)",) $(if $(PUBLIC),--public,)
deps:
	@$(PY) scripts/prepare_vitagl.py
import:
	@$(PY) scripts/import_decomp.py
