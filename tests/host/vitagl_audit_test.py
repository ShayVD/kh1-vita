"""scripts/audit_vitagl_backend.py's checks on small made-up inputs; no Vita toolchain, vitaGL or game data needed."""
import importlib.util
import sys
from pathlib import Path
import unittest

sys.dont_write_bytecode = True
spec = importlib.util.spec_from_file_location(
    "vitagl_audit", Path(__file__).resolve().parents[2] / "scripts/audit_vitagl_backend.py")
audit = importlib.util.module_from_spec(spec)
spec.loader.exec_module(audit)

HEADER = """
#define KH1_GXM_CALLS 16384 /* a limit, no operation */
enum { OTHER_A, OTHER_B };
enum {
    KH1_GXM_BEGIN_SCENE, KH1_GXM_END_SCENE, /* KH1_GXM_IN_A_COMMENT, */
    KH1_GXM_DRAW, KH1_GXM_OPS
};
"""
DISPATCH = """
static void dump(int op) {
    switch (op) { case KH1_GXM_DRAW: break; %s }
}
static void frame(int op) {
    switch (op) {
#ifdef A
        case KH1_GXM_BEGIN_SCENE: {
#else
        case KH1_GXM_BEGIN_SCENE: { /* both branches open the block */
#endif
            break;
        }
        case KH1_GXM_END_SCENE: break;
        %s
    }
}
"""
DRAW_CASE = "case KH1_GXM_DRAW: break;"
POOL = """
/* sceGxmDraw( in a comment */
static const char *s = "sceGxmDraw(";
static void __attribute__((noinline)) bigpool_make(void) {
    if (sceGxmMapMemory(base, size, 3) < 0) { return; }
    %s
}
static int rt_fits(int n) {
    if (sceGxmCreateRenderTarget(&p, &rt) >= 0) { sceGxmDestroyRenderTarget(rt); return 1; }
    return 0;
}
static void other(void) { %s }
%s
"""


def pool(inside="", other="", outside=""):
    return POOL % (inside, other, outside)


class Case(unittest.TestCase):
    def fails(self, words, check, *args):
        with self.assertRaisesRegex(AssertionError, words):
            check(*args)


class Operations(Case):
    def test_every_operation_has_its_case(self):
        cases = audit.check_operations(HEADER, DISPATCH % ("", DRAW_CASE))
        self.assertEqual(cases, {"KH1_GXM_BEGIN_SCENE", "KH1_GXM_END_SCENE", "KH1_GXM_DRAW"})

    def test_unrelated_macro_passes(self):
        audit.check_operations(HEADER + "#define KH1_GXM_KEEP_NEW 3\n", DISPATCH % ("", DRAW_CASE))

    def test_new_operation_without_a_case_fails(self):
        header = HEADER.replace("KH1_GXM_DRAW,", "KH1_GXM_DRAW, KH1_GXM_NEW2 = 7,")
        self.fails("without a case: .*KH1_GXM_NEW2", audit.check_operations, header, DISPATCH % ("", DRAW_CASE))
        audit.check_operations(header, DISPATCH % ("", DRAW_CASE + " case KH1_GXM_NEW2: break;"))

    def test_missing_case_fails_though_another_switch_has_it(self):
        self.fails("without a case: .*KH1_GXM_DRAW", audit.check_operations, HEADER, DISPATCH % ("", ""))

    def test_case_in_a_comment_fails(self):
        self.fails("without a case: .*KH1_GXM_DRAW", audit.check_operations, HEADER,
                   DISPATCH % ("", "/* " + DRAW_CASE + " */"))

    def test_case_that_is_no_operation_fails(self):
        self.fails("no operation: .*KH1_GXM_GONE", audit.check_operations, HEADER,
                   DISPATCH % ("", DRAW_CASE + " case KH1_GXM_GONE: break;"))

    def test_operation_after_the_count_fails(self):
        self.fails("must run from", audit.check_operations, HEADER.replace("KH1_GXM_OPS", "KH1_GXM_OPS, KH1_GXM_LATE"),
                   DISPATCH % ("", DRAW_CASE))


class Sources(Case):
    def test_the_allowed_mapping_passes(self):
        audit.check_source("vitagl.c", pool())

    def test_a_second_mapping_fails(self):
        call = "sceGxmMapMemory(b, n, 3);"
        for text in (pool(inside=call), pool(other=call)):
            self.fails("vitagl.c: direct GXM use", audit.check_source, "vitagl.c", text)

    def test_the_mapping_in_another_function_or_file_fails(self):
        moved = pool().replace("bigpool_make", "bigpool_other")
        self.fails("vitagl.c: direct GXM use", audit.check_source, "vitagl.c", moved)
        self.fails("menu.c: direct GXM use", audit.check_source, "menu.c", pool())

    def test_a_second_trial_render_target_fails(self):
        self.fails("vitagl.c: direct GXM use", audit.check_source, "vitagl.c", pool(other="sceGxmCreateRenderTarget(&p, &rt);"))
        moved = pool().replace("rt_fits", "rt_other")
        self.fails("vitagl.c: direct GXM use", audit.check_source, "vitagl.c", moved)

    def test_the_mapping_gone_fails(self):
        self.fails("vitagl.c: direct GXM use", audit.check_source, "vitagl.c", "int x;")

    def test_a_draw_fails_wherever_it_is(self):
        for text in (pool(inside="sceGxmDraw(c);"), pool(other="sceGxmDraw (c);"),
                     pool(other="draw = sceGxmDraw;"), pool(outside="static void *t[] = {(void *)sceGxmDraw};"),
                     pool(outside="#define D(c) \\\n    sceGxmDraw(c)")):
            self.fails("sceGxmDraw", audit.check_source, "vitagl.c", text)

    def test_another_file_may_make_no_call(self):
        audit.check_source("new.c", "int f(void) { return 0; } /* sceGxmFinish() */")
        self.fails("new.c: direct GXM use", audit.check_source, "new.c", "int f(void) { sceGxmFinish(c); }")

    def test_braces_that_do_not_balance_fail(self):
        self.fails("unbalanced", audit.check_source, "new.c", "int f(void) { {")


class Symbols(Case):
    MAP = "".join("         U %s\n" % s for s in
                  ("sceGxmCreateRenderTarget", "sceGxmDestroyRenderTarget", "sceGxmMapMemory", "memcpy"))

    def test_the_allowed_import_passes(self):
        audit.check_imports("vitagl.c", self.MAP)
        audit.check_imports("menu.c", "         U memcpy\n")

    def test_a_forbidden_import_fails(self):
        self.fails("sceGxmDraw", audit.check_imports, "vitagl.c", self.MAP + "         U sceGxmDraw\n")
        self.fails("sceGxmMapMemory", audit.check_imports, "menu.c", self.MAP)

    def test_an_extension_missing_from_the_library_fails(self):
        listing = "".join(f"00000000 T {s}\n" for s in audit.EXTENSIONS)
        audit.check_extensions(listing)
        self.fails("vglGetSceneFence", audit.check_extensions, listing.replace("T vglGetSceneFence", "T vglOther"))


if __name__ == "__main__":
    unittest.main()
