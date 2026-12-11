# The PS Vita port of Kingdom Hearts Final Mix. The game's C lives in the kh1-decomp submodule (decomp/):
# src, ovl, nonmatchings, shift, include, out and the .tsv tables at this root are links into it, so the
# tools see one tree. Put your own SLPS_251.98 and LIBSSL.IRX in decomp/ (they are never committed).
PY ?= python3
DECOMP := decomp
# The build's language: `make vita` (English, the default) or `make vita LANG=ptbr`. LANG is usually the
# shell's locale (en_US.UTF-8 and so on), so anything but ptbr means en.
KH1_LANG := $(if $(filter ptbr,$(LANG)),ptbr,$(if $(filter eniso,$(LANG)),eniso,en))

.PHONY: all help decomp-inputs host-census vita vita-armcheck test test-linux test-linux-full check-assets
all: vita

help:
	@echo "make vpk RELEASE=0.0.4 build a versioned VPK into build/VPK/ (never overwrites an existing one)"
	@echo "make vpk RELEASE=0.3.0 NAME=KH_VITA_REMIX_0.3_EN   the same, with the package named NAME.vpk"
	@echo "                      English needs your disc image for wm.x / gb.x: KH1_ISO=/path/en.iso or out/en.iso"
	@echo "                      (KH1_ALLOW_NO_GUMMI=1 builds without them, the Gummi programs on the interpreter)"
	@echo "make deps             build the local vitaGL (fork ggdrn/vitaGL-KH1) without installing it into the SDK"
	@echo "make import           check the decomp submodule pin and the build/work/ output area"
	@echo "make vita             out/vita/kh1-decomp.vpk, English (needs VITASDK and make deps; docs/vita-build.md)"
	@echo "make vita LANG=ptbr   the PT-BR build (reads runtime/ux0/data/kh1/kh1.iso)"
	@echo "make host-census      compile the game C with gcc -m32 (KH1_HOST), link out/host/kh1-host"
	@echo "make vita-armcheck    the same code for ARM Linux, out/armlinux/kh1-arm, for qemu-arm"
	@echo "make test             the port's self-tests (no game data needed)"
	@echo "make test-linux       make test in the kh1-host-test container: the quick set (about 19-42 min), 60-minute limit"
	@echo "make test-linux-full  every test, the ARM NEON ones under qemu-arm too, 90-minute limit"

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
	@mkdir -p $(DECOMP)/out
	@tests/port_selftest.sh

# The Linux selftest in the colima kh1fast container, with a limit that ends the container (docs/host-container.md).
# For an outer alarm, run tests/host/linux_selftest.sh directly: make does not pass SIGALRM on to it.
test-linux:
	@tests/host/linux_selftest.sh
test-linux-full:
	@tests/host/linux_selftest.sh --full

check-assets:
	@tools/check_no_assets.sh && echo "no-assets check: PASS"

.PHONY: vpk deps import
vpk:
	@$(PY) scripts/build_vpk.py --lang $(KH1_LANG) $(if $(RELEASE),--version "$(RELEASE)",) $(if $(NAME),--name "$(NAME)",)
deps:
	@$(PY) scripts/prepare_vitagl.py
import:
	@$(PY) scripts/import_decomp.py
