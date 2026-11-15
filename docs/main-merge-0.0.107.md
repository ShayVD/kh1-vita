# Main integration for the next user build

Merged main `290f25d` into `feat-vitaGL` at `afc9cc3`. The integration retains
split index caches, opaque map plans, descriptor hints, primitive preparation,
join diagnostics and the existing performance switches. Main contributes
source-key texture lookup, target sampling bounds, kept CLUT capacity, native
VU0 builders, depth lifting, DMA diagnostics and widescreen fixes.

## Integration corrections

- Keep one copy of the texture-cache layout index fields; the automatic merge
  duplicated them around the source-binding fields.
- Apply depth lifting after conversion in ordinary and bulk primitive paths,
  and per triangle in strips. Initialize lifting after every context reset,
  including `primprep=0`.
- Preserve natjc kept-list extension, but reject UV-scaled commands using
  `sk != 0`, including boundary diagnostics. The older wide-target flag alone
  does not describe every command that needs texture-coordinate scaling.
- Preserve both sets of configuration controls and telemetry. Retain the
  larger VU0 log buffer needed by the native-builder counters.
- Provide the new DMA timing globals in the VU1-disabled test stub and give
  the native-builder translator an explicit decomp root in the test runner.

Regression coverage includes a UV-scaled kept list with `wtex=0`, plus
primitive/strip depth lifting with preparation enabled and disabled and bulk
recording enabled and disabled. Tests use synthetic geometry, not device
performance measurements.

Validation logs are under `build/reports/merge-main-290f25d/` (ignored).
The full-suite attempt stopped on missing test-stub symbols, corrected here;
that attempt is not a complete suite pass. Targeted tests cover texture lookup,
vertex/depth conversion, command recording and index-cache plans/partitioning.
No Vita package or hardware run was produced: the user requested compilation
locally. Build a new PT-BR package with Python 3.12 and `--version 0.0.107`.
