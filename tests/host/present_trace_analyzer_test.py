import importlib.util
from pathlib import Path
import unittest

spec = importlib.util.spec_from_file_location("trace", Path(__file__).resolve().parents[2]/"scripts/analyze_present_trace.py")
trace = importlib.util.module_from_spec(spec)
spec.loader.exec_module(trace)
RAW = b"""# pid=1234abcd nonce=99 capture=1 samples=4 capacity_stop=0 clock=sceKernelGetProcessTimeWide units=us event=cpu-swap-return
picture,observed_game_frame,swap_return_us,interval_us,present_cpu_us
1,10,1000,0,100
2,12,11000,10000,200
3,14,41000,30000,100
4,16,61000,20000,200
# end samples=4
"""
LOG = "kh1-presenttrace: export complete 4 samples; capacity_stop=0; pid=1234abcd nonce=99 capture=1"


class TraceTest(unittest.TestCase):
    def test_exact_intervals_and_percentiles(self):
        r = trace.analyze(RAW, LOG)
        self.assertEqual(r["interval_ms"], dict(p50=20, p95=30, p99=30, max=30))
        self.assertEqual(r["picture_fps"], 50)

    def test_both_endpoints_must_be_in_phase(self):
        self.assertEqual(trace.analyze(RAW, LOG, 12, 16)["selected_intervals"], 2)
        self.assertEqual(trace.analyze(RAW, LOG, 14, 14)["selected_intervals"], 0)

    def test_truncation_and_wrong_launch(self):
        with self.assertRaises(ValueError): trace.analyze(RAW.rsplit(b"# end", 1)[0], LOG)
        with self.assertRaises(ValueError): trace.analyze(RAW, LOG.replace("nonce=99", "nonce=100"))
        with self.assertRaises(ValueError): trace.analyze(RAW, LOG.replace("capture=1", "capture=10"))

    def test_inconsistent_timestamps_are_rejected(self):
        with self.assertRaises(ValueError): trace.analyze(RAW.replace(b"11000,10000", b"11000,9999"), LOG)


if __name__ == "__main__":
    unittest.main()
