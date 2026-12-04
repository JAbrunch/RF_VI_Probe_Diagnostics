"""GUI measurement JSON shows both V and I channels without probe calibration."""
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'host'))
from protocol import RECORD_BYTES, latest_measurement, pack_header, parse_header  # noqa: E402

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


if __name__ == '__main__':
    unittest.main()
