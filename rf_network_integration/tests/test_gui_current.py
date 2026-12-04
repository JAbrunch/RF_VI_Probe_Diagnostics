"""GUI measurement JSON shows both V and I channels without probe calibration."""
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'host'))
from protocol import RECORD_BYTES, latest_measurement, pack_header, parse_header  # noqa: E402
from simulator import sample_record  # noqa: E402

GAIN = 2375291424.0 * 0.9999523162841797 * 0.4999713897705078 * 8192.0


def record(i_peak_v, v_peak_v, i_phase=0, v_phase=0):
    return (int(i_peak_v * GAIN).to_bytes(6, 'little') + i_phase.to_bytes(6, 'little', signed=True) +
            int(v_peak_v * GAIN).to_bytes(6, 'little') + v_phase.to_bytes(6, 'little', signed=True))


class CurrentChannelTests(unittest.TestCase):
    def setUp(self):
        self.h = parse_header(pack_header(1, 0, 0, 6_500_000, 1))
        self.payload = record(0.050, 0.200)
        self.assertEqual(len(self.payload), RECORD_BYTES)

    def test_uncalibrated_current_reports_adc_input(self):
        m = latest_measurement(self.payload, self.h)
        self.assertIsNone(m['current']['peak_ma'])
        self.assertEqual(m['current_kind'], 'ADC input')
        self.assertAlmostEqual(m['current']['input_peak_mv'], 50.0, places=2)
        self.assertAlmostEqual(m['current']['input_rms_mv'], 50.0 / 2 ** 0.5, places=2)
        self.assertAlmostEqual(m['voltage']['peak_mv'], 200.0, places=2)
        self.assertIsNotNone(m['phase_difference_deg'])

    def test_calibrated_current_reports_amps(self):
        m = latest_measurement(self.payload, self.h, current_v_per_a=0.1)
        self.assertEqual(m['current_kind'], 'Physical current')
        self.assertAlmostEqual(m['current']['peak_ma'], 500.0, places=1)


class SimulatedPhaseAndPowerTests(unittest.TestCase):
    def test_requested_phase_is_displayed_at_any_frequency(self):
        for frequency in (1_000, 4_000_000, 6_500_000, 20_000_000):
            for phase in (30.0, -45.0, 0.0):
                h = parse_header(pack_header(1, 0, 0, frequency, 1))
                m = latest_measurement(sample_record(phase, frequency), h)
                self.assertAlmostEqual(m['phase_difference_deg'], phase, places=6)

    def test_uncalibrated_power_is_product_of_adc_rms(self):
        h = parse_header(pack_header(1, 0, 0, 6_500_000, 1))
        p = latest_measurement(sample_record(30.0, 6_500_000), h)['power']
        self.assertFalse(p['calibrated'])
        self.assertAlmostEqual(p['apparent'], 70.7107 * 17.6777, places=1)  # 100 mV x 25 mV peak
        self.assertAlmostEqual(p['power_factor'], 0.866025, places=5)
        self.assertAlmostEqual(p['real'], p['apparent'] * 0.866025, places=2)

    def test_calibrated_power_in_watts(self):
        h = parse_header(pack_header(1, 0, 0, 6_500_000, 1))
        p = latest_measurement(sample_record(60.0, 6_500_000), h, 10, 0.1)['power']
        # 1 V peak and 0.25 A peak -> 0.125 VA, cos 60 = 0.5 -> 0.0625 W
        self.assertEqual((p['apparent_unit'], p['real_unit']), ('VA', 'W'))
        self.assertAlmostEqual(p['apparent'], 0.125, places=6)
        self.assertAlmostEqual(p['real'], 0.0625, places=6)


if __name__ == '__main__':
    unittest.main()
