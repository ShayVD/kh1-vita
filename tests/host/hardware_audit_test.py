"""Watchdog boundary and completeness checks; no Vita or game assets required."""
import importlib.util
from pathlib import Path
import unittest

spec = importlib.util.spec_from_file_location("audit", Path(__file__).resolve().parents[2] / "scripts/analyze_hardware_audit.py")
audit = importlib.util.module_from_spec(spec)
spec.loader.exec_module(audit)


def report(t, frame, shown, complete=True):
    return f"""kh1-vita: watchdog {t} ms: frame {frame}, 3 disc reads, 10 sends (last 0x0), {shown} shown;
kh1-vita: rec/submit (recthread=0): recording 400 ms on the gpu thread (0 of it copying), submit 600 ms (40 frames) on the gpu thread
kh1-vita: gpu ops: begin 10 ms (20), draw 30 ms (100)
kh1-vita: threads: game 800 ms (core 0), gs worker 500 ms (core 1), gpu 1100 ms (core 2)
""" + ("kh1-vita: log: 1 writes, 2 ms in them; 0 bad DMA sends\n" if complete else "")


class AuditTest(unittest.TestCase):
    def test_cumulative_pictures_but_interval_costs(self):
        rows = audit.intervals(audit.reports(report(2000, 50, 30) + report(4000, 90, 50)))
        summary = audit.summarize(rows)
        self.assertEqual(summary["picture_fps"], 10)
        self.assertEqual(summary["per_picture"]["record_ms"], 20)
        self.assertEqual(summary["totals"]["draw_calls"], 100)
        self.assertEqual(summary["thread_busy_pct"]["graphics_cpu_ms"], 55)

    def test_map_plan_interval_counters(self):
        line = ("kh1-vita: natgridplan=1: 5 plans reused, 2 built, 100 batch orders reused; materials 30 reused, 4 interned\n"
                "kh1-vita: natjcplan=1: 8 descriptor hits, 3 lookup misses, 90 record hashes avoided\n")
        text = report(2000, 50, 30) + report(4000, 90, 50) + line + report(6000, 130, 70) + line
        s = audit.summarize(audit.intervals(audit.reports(text)))
        self.assertEqual(s["totals"]["map_plan_hits_count"], 10)
        self.assertEqual(s["totals"]["map_material_builds_count"], 8)
        self.assertEqual(s["per_picture"]["map_record_hashes_avoided_count"], 4.5)

    def test_partial_final_report_is_excluded(self):
        text = report(2000, 50, 30) + report(4000, 90, 50) + report(6000, 130, 70, False)
        self.assertEqual(len(audit.intervals(audit.reports(text))), 1)

    def test_restart_cannot_make_a_negative_interval(self):
        self.assertEqual(audit.intervals(audit.reports(report(4000, 90, 50) + report(2000, 50, 30))), [])

    def test_cache_gauges_are_not_added_as_work(self):
        line = "kh1-vita: natjc=1: 10 map ops, 8 from kept lists (20 runs with no join), 1 lists made, 0 dropped (an entry they name freed), 3 no room; 8192 KiB of 8192 in use, 2000 entries; check mode 0 differing\n"
        text = report(2000, 50, 30) + line + report(4000, 90, 50) + line + report(6000, 130, 70) + line
        summary = audit.summarize(audit.intervals(audit.reports(text)))
        self.assertEqual(summary["totals"]["jc_no_room_count"], 6)
        self.assertNotIn("jc_used_kib", summary["totals"])
        self.assertEqual(summary["gauges"]["jc_used_kib"]["last"], 8192)

    def test_queue_occupancy_kept_separate_from_cpu(self):
        line = "kh1-vita: gpu busy: 1400 ms of the window with work queued (fence poll every 0.5 ms)\n"
        summary = audit.summarize(audit.intervals(audit.reports(report(2000, 50, 30) + report(4000, 90, 50) + line)))
        self.assertEqual(summary["gpu_queue_occupied_pct"], 70)
        self.assertNotIn("gpu_queued_ms", summary["thread_busy_pct"])

    def test_diagnostic_reasons_overlap_and_residency_is_a_gauge(self):
        line = "kh1-vita: jcdiag kind=1: attempts=3 success=2 failed=1; reasons gpu-cap=1 gpu-span=0 cpu-cap=0 cpu-span=0 entries=1 gpu-oversize=0 cpu-oversize=0; blocked-by=0/0/1; resident GPU=64 bytes CPU=2 qwords entries=2\n"
        s = audit.summarize(audit.intervals(audit.reports(report(2000, 50, 30) + report(4000, 90, 50) + line)))
        self.assertEqual(s["totals"]["jcdiag_1_failed_count"], 1)
        self.assertEqual(s["totals"]["jcdiag_1_gpu_cap_count"], 1)
        self.assertEqual(s["totals"]["jcdiag_1_entry_limit_count"], 1)
        self.assertEqual(s["gauges"]["jcdiag_1_resident_gpu_bytes"]["last"], 64)


if __name__ == "__main__":
    unittest.main()
