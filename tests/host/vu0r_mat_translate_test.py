"""Verify b3870's 13 kernel rewrites and 28 counter insertions are reversible."""
import importlib.util
from pathlib import Path
import re
import unittest

ROOT = Path(__file__).resolve().parents[2]
spec = importlib.util.spec_from_file_location("vu0r_translate", ROOT / "tools/host/vu0r_translate.py")
tr = importlib.util.module_from_spec(spec)
spec.loader.exec_module(tr)


def expand(n, d, x, a, b, c, e, flags=0):
    rows = [f"vu_fmac(PLAT_VU0_MUL, -1, 15, {a}, {x}, 0, 0);",
            f"vu_fmac(PLAT_VU0_MADD, -1, 15, {b}, {x}, 1, 0);",
            f"vu_fmac(PLAT_VU0_MADD, {-1 if n == 4 else d}, 15, {c}, {x}, 2, 0);"]
    if n == 4:
        rows.append(f"vu_fmac(PLAT_VU0_MADD, {d}, 15, {e}, {x}, 3, {flags});")
    return rows


class RewriteTest(unittest.TestCase):
    def test_eligible_and_aliases(self):
        for n in (3, 4):
            for d in (0, 1, 2, 3, 4, 5):
                self.assertEqual(tr.fuse_matrices(expand(n, d, 1, 2, 3, 4, 5)),
                                 [f"vu_mat({n}, {d}, 1, 2, 3, 4, {5 if n == 4 else 0});"])
                if n == 4:
                    self.assertEqual(tr.fuse_matrices(expand(n,d,1,2,3,4,5,1)),
                                     [f"vu_mat_mac({d}, 1, 2, 3, 4, 5);"])

    def test_no_crossing_state_or_control_boundaries(self):
        base = expand(4, 1, 1, 2, 3, 4, 5)
        for boundary in ("L_001B4000:;", "PlatVu0.q = qp_;", "vr_sw(0, 0);"):
            for at in (1, 2, 3):
                rows = base[:at] + [boundary] + base[at:]
                self.assertEqual(tr.fuse_matrices(rows), rows)
        for old, new in ((", 15,", ", 14,"), (", 0);", ", 1);"),
                         (", 1, 1, 0);", ", 6, 1, 0);")):
            rows = list(base)
            rows[1] = rows[1].replace(old, new)
            self.assertNotEqual(rows, base)
            self.assertEqual(tr.fuse_matrices(rows), rows)

    def test_real_builder_reversible_and_other_builders_unchanged(self):
        tabs = tr.load_jtables(ROOT / "src/data/data_0048.s")
        fuse = tr.fuse_matrices
        coverage = tr.add_coverage
        for name, asm, nargs in tr.FUNCS:
            ins = tr.load_func(ROOT / "src/asm" / asm, name)
            current = "\n".join(tr.Fn(name, ins, nargs, tabs, set()).emit())
            tr.fuse_matrices = lambda body: body
            tr.add_coverage = lambda body: body
            try:
                original = "\n".join(tr.Fn(name, ins, nargs, tabs, set()).emit())
            finally:
                tr.fuse_matrices = fuse
                tr.add_coverage = coverage
            if name == "func_001b3870":
                self.assertEqual(current.count("if(kh1_vu0r_cover)"), 28)
                current = "\n".join(line for line in current.splitlines() if "if(kh1_vu0r_cover)" not in line)
                self.assertEqual(current.count("vu_mat(4,"), 6)
                self.assertEqual(current.count("vu_mat(3,"), 3)
                self.assertEqual(current.count("vu_mat_mac("), 4)
                current = re.sub(r"vu_mat_mac\((\d+), (\d+), (\d+), (\d+), (\d+), (\d+)\);",
                                 lambda m: "\n    ".join(expand(4,*map(int,m.groups()),1)),current)
                current = re.sub(r"vu_mat\((\d+), (\d+), (\d+), (\d+), (\d+), (\d+), (\d+)\);",
                                 lambda m: "\n    ".join(expand(*map(int, m.groups()))), current)
            self.assertEqual(current, original)

    def test_coverage_ids_and_original_pcs(self):
        self.assertEqual([i for i, pc in tr.COVER_POINTS], list(range(28)))
        self.assertEqual(tr.COVER_POINTS[0], (0, 0x001B3870))
        self.assertEqual(len({pc for i, pc in tr.COVER_POINTS}), 28)
        with self.assertRaises(tr.Unsupported):
            tr.add_coverage([])


if __name__ == "__main__":
    unittest.main()
