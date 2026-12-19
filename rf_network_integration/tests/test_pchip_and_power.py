"""Host-only regression checks for restored PCHIP and complex-power path."""
import math
import sys
import unittest
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'host'))
from calibration import FrequencyCalibration
from power_averaging import PowerAverager
from protocol import pack_header,parse_header,latest_measurement
from simulator import sample_record

class CalibrationAndPowerTests(unittest.TestCase):
    def test_measured_points_and_pchip_intermediate(self):
        csv = Path(__file__).resolve().parents[1]/'full_assembly_S11_calibration_complete_phase.csv'
        cal=FrequencyCalibration.from_csv(csv)
        at4=cal.values_at(4_000_000)
        self.assertAlmostEqual(at4['phase_offset_deg'], 40.306879,places=5)
        at6111=cal.values_at(6_111_000)
        self.assertAlmostEqual(at6111['voltage_scale'],33905.19530,places=2)
        self.assertAlmostEqual(at6111['current_v_per_a'],0.00453574586,places=9)
        self.assertAlmostEqual(at6111['phase_offset_deg'],57.295064,places=4)
        self.assertIsNone(cal.values_at(9_000_000)['phase_offset_deg'])
    def test_unwrapped_phase(self):
        cal=FrequencyCalibration([(4_000_000,{'phase_offset_deg':179}),
                                  (6_000_000,{'phase_offset_deg':-179}),
                                  (8_000_000,{'phase_offset_deg':-176})])
        self.assertGreater(abs(cal.values_at(5_000_000)['phase_offset_deg']),170)
    def test_complex_power_average_and_run_reset(self):
        h=parse_header(pack_header(1,0,0,4_000_000,2,rate=100))
        avg=PowerAverager(window_seconds=1)
        pair=sample_record(0,4_000_000)+sample_record(90,4_000_000)
        # 0.1V peak ADC on V, 0.025V peak ADC on I.
        # Vscale 10, Isense 0.1 -> apparent = .125 VA.
        out=avg.add_frame(pair,h,10,.1,0)
        self.assertAlmostEqual(out['real'],.0625,places=5)
        self.assertAlmostEqual(out['reactive'],.0625,places=5)
        self.assertAlmostEqual(out['apparent'],.125,places=5)
        self.assertTrue(out['real_error_bound_w']>0)
        self.assertEqual(out['averaged_records'],2)
        h2=parse_header(pack_header(2,0,0,4_000_000,1,rate=100))
        out2=avg.add_frame(sample_record(90,4_000_000),h2,10,.1,0)
        self.assertEqual(out2['averaged_records'],1)
    def test_no_claimed_phase_uncertainty_without_calibration(self):
        h=parse_header(pack_header(1,0,0,4_000_000,1))
        avg=PowerAverager()
        out=avg.add_frame(sample_record(30,4_000_000),h,10,.1,None)
        self.assertFalse(out['phase_calibrated'])
        self.assertIsNone(out['real_error_bound_w'])
    def test_gui_phase_and_csv_row(self):
        h=parse_header(pack_header(1,0,0,4_000_000,1))
        m=latest_measurement(sample_record(45,4_000_000),h,10,.1,
                             calibration=FrequencyCalibration([(4_000_000,{'phase_offset_deg':30})]))
        self.assertAlmostEqual(m['phase_difference_deg'],15,places=5)
        self.assertTrue(m['phase_calibrated'])

if __name__=='__main__':unittest.main()
