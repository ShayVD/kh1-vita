# The PS Vita port of Kingdom Hearts Final Mix. The game's C lives in the kh1-decomp submodule (decomp/):
# src, ovl, nonmatchings, shift, include, out and the .tsv tables at this root are links into it, so the
# tools see one tree. Put your own SLPS_251.98 and LIBSSL.IRX in decomp/ (they are never committed).
PYTHON ?= $(shell if test -x "$(HOME)/.cache/codex-runtimes/codex-primary-runtime/dependencies/python/bin/python3"; then echo "$(HOME)/.cache/codex-runtimes/codex-primary-runtime/dependencies/python/bin/python3"; else command -v python3; fi)
PY ?= $(PYTHON)
DECOMP := decomp

.PHONY: all help decomp-inputs host-census vita vita-armcheck test check-assets
all: vita

help:
	@echo "make vpk RELEASE=0.0.4 - build PT-BR versionado em build/VPK/ (sem sobrescrever)"
	@echo "make deps             recompila a vitaGL local (fork ggdrn/vitaGL-KH1), sem instalacao global"
	@echo "make import           valida o submodulo e a area build/work/"
	@echo "make vita             out/vita/kh1-decomp.vpk (needs VITASDK; docs/vita-build.md)"
	@echo "make host-census      compile the game C with gcc -m32 (KH1_HOST), link out/host/kh1-host"
	@echo "make vita-armcheck    the same code for ARM Linux, out/armlinux/kh1-arm, for qemu-arm"
	@echo "make test             the port's self-tests (no game data needed)"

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

check-assets:
	@tools/check_no_assets.sh && echo "no-assets check: PASS"

.PHONY: vpk deps import
vpk:
	@"$(PYTHON)" scripts/build_vpk.py $(if $(RELEASE),--version "$(RELEASE)",)
deps:
	@"$(PYTHON)" scripts/prepare_vitagl.py
import:
	@"$(PYTHON)" scripts/import_decomp.py
