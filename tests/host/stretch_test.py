"""tools/vita/stretch.py: interpolated stretches and the load-end anchor; no Vita or game assets required."""
import importlib.util
from pathlib import Path
import unittest

spec = importlib.util.spec_from_file_location("stretch", Path(__file__).resolve().parents[2] / "tools/vita/stretch.py")
stretch = importlib.util.module_from_spec(spec)
spec.loader.exec_module(stretch)


def window(ms, frame, reads, shown, dropped=0):
    return (f"kh1-vita: gametime=1: 120 vblanks given to the game in 50 hooks (2.40 a hook, the most 3), {dropped} over "
            f"the cap of 5 dropped (0 of them in a load)\n"
            f"kh1-vita: watchdog {ms} ms: frame {frame}, {reads} disc reads, 10 sends (last 0x0), {shown} shown; "
            f"0 ms vblank wait, 0 ms present\n")


LOG = (window(0, 0, 0, 0)
       + "kh1-host: room change 3 at frame 50: world 3 room 0 area -1 entrance 0\n"
       + "kh1-host: PlatCdRead lsn 1, 2 sectors, frame 60\n"
       + "kh1-host: PlatCdRead lsn 3, 2 sectors, frame 100\n"
       + window(2000, 120, 2, 20, dropped=30)
       + "kh1-host: PlatCdRead lsn 5, 2 sectors, frame 900\n"  # a later read, not the load's (800 frames on)
       + window(4000, 240, 2, 70)
       + window(6000, 360, 2, 120))


class StretchTest(unittest.TestCase):
    def setUp(self):
        self.windows, self.reads, self.rooms = stretch.parse(LOG)

    def test_parse(self):
        self.assertEqual(len(self.windows), 4)
        self.assertEqual(self.windows[1], (2000, 120, 2, 20, 30))
        self.assertEqual(self.reads, [60, 100, 900])
        self.assertEqual(self.rooms, [(50, 3, 0)])

    def test_interpolated_ends(self):
        # frames 180-300: halfway through the third window to halfway through the fourth: 2 s, 50 pictures
        r = stretch.stretch(self.windows, self.reads, 180, 300)
        self.assertAlmostEqual(r['fps'], 25.0)
        self.assertAlmostEqual(r['seconds'], 2.0)
        self.assertAlmostEqual(r['speed'], 120 / 2.0 / 59.94)
        self.assertEqual(r['dropped'], 0)

    def test_dropped_and_reads_of_overlapping_windows(self):
        r = stretch.stretch(self.windows, self.reads, 60, 180)
        self.assertEqual(r['dropped'], 30)
        self.assertEqual(r['reads'], 2)

    def test_outside(self):
        self.assertIsNone(stretch.stretch(self.windows, self.reads, 300, 400))

    def test_anchor_room_is_the_loads_last_read(self):
        self.assertEqual(stretch.anchor(self.reads, self.rooms, room=(3, 0)), 100)

    def test_anchor_reads(self):
        self.assertEqual(stretch.anchor(self.reads, self.rooms, read_range=(0, 500)), 100)


if __name__ == "__main__":
    unittest.main()
