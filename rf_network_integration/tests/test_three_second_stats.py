"""Nonoverlapping GUI mean/variance, phase wrap and reset behavior."""
import math
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'host'))
from power_averaging import RunningMoments, ThreeSecondStatistics, PowerAverager
from protocol import pack_header, parse_header
from simulator import sample_record


class ThreeSecondStatsTests(unittest.TestCase):
    def test_exact_nonoverlapping_window_and_population_variance(self):
        stats = ThreeSecondStatistics()
        # First three samples belong to [0, 3); boundary sample begins next window.
        stats.add(0.0, 10.0, 1.0, 0.0, 10.0)
        stats.add(1.0, 12.0, 2.0, 10.0, 20.0)
        stats.add(2.0, 14.0, 3.0, 20.0, 30.0)
        self.assertIsNone(stats.completed)
        stats.add(3.0, 20.0, 4.0, 30.0, 40.0)
        snap = stats.completed
        self.assertEqual(snap['sample_count'], 3)
        self.assertEqual(snap['window_seconds'], 3.0)
        self.assertAlmostEqual(snap['voltage_rms_v']['mean'], 12)
        self.assertAlmostEqual(snap['voltage_rms_v']['variance'], 8/3)
        self.assertAlmostEqual(snap['voltage_rms_v']['std_dev'], math.sqrt(8/3))
        self.assertAlmostEqual(snap['current_rms_a']['mean'], 2)
        self.assertAlmostEqual(snap['current_rms_a']['variance'], 2/3)
        self.assertAlmostEqual(snap['current_rms_a']['std_dev'], math.sqrt(2/3))
        self.assertAlmostEqual(snap['phase_deg']['mean'], 10)
        self.assertAlmostEqual(snap['phase_deg']['variance'], 200/3)
        self.assertAlmostEqual(snap['phase_deg']['std_dev'], math.sqrt(200/3))
        self.assertAlmostEqual(snap['real_power_w']['mean'], 20)
        self.assertAlmostEqual(snap['real_power_w']['variance'], 200/3)
        self.assertAlmostEqual(snap['real_power_w']['std_dev'], math.sqrt(200/3))
        stats.add(3.5, 20, 4, 30, 40)
        self.assertIs(stats.completed, snap)  # Snapshot stays constant between 3s updates.
        stats.reset()
        self.assertIsNone(stats.completed)

    def test_wrap_safe_phase_variance(self):
        stats = ThreeSecondStatistics()
        stats.add(0, 1, 1, 179, 1)
        stats.add(1, 1, 1, -179, 1)
        stats.add(3, 1, 1, -179, 1)
        phase = stats.completed['phase_deg']
        self.assertAlmostEqual(phase['mean'], -180, places=10)
        self.assertAlmostEqual(phase['variance'], 1, places=10)
        self.assertAlmostEqual(phase['std_dev'], 1, places=10)

    def test_welford_stability_large_dc_offset(self):
        stats = RunningMoments()
        for v in (1e10, 1e10 + 2, 1e10 + 4):
            stats.add(v)
        self.assertAlmostEqual(stats.result()['variance'], 8/3)
        self.assertAlmostEqual(stats.result()['std_dev'], math.sqrt(8/3))

    def test_power_averager_integration_and_reset(self):
        avg = PowerAverager()
        # Simulate an accelerated acquisition with one sample per nominal second.
        for index in range(4):
            header = parse_header(pack_header(5, index, index, 7_000_000, 1, rate=1))
            avg.add_frame(sample_record(45.0, 7_000_000), header, 10, 0.1, 0)
        snap = avg.statistics.completed
        self.assertIsNotNone(snap)
        self.assertEqual(snap['sample_count'], 3)
        self.assertAlmostEqual(snap['phase_deg']['mean'], 45, places=5)
        self.assertAlmostEqual(snap['phase_deg']['variance'], 0, places=5)
        self.assertAlmostEqual(snap['real_power_w']['variance'], 0, places=5)
        self.assertAlmostEqual(snap['real_power_w']['std_dev'], 0, places=5)
        # New run invalidates old statistical snapshot.
        new_header = parse_header(pack_header(6, 0, 0, 7_000_000, 1, rate=1))
        avg.add_frame(sample_record(0, 7_000_000), new_header, 10, .1, 0)
        self.assertIsNone(avg.statistics.completed)
        # A settling block must not add samples.
        settling_header = parse_header(pack_header(6, 1, 1, 7_000_000, 1, rate=1, flags=2))
        avg.add_frame(sample_record(0, 7_000_000), settling_header, 10, .1, 0)
        self.assertEqual(avg.statistics.voltage.count, 1)

if __name__ == '__main__':
    unittest.main()
