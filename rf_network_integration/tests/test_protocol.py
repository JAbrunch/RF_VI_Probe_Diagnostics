import io
import socket
import sys
import tempfile
import threading
import unittest
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'host'))
from protocol import HEADER, Continuity, parse_header, pack_header, recv_exact, decode_record
from export_csv import export
from simulator import sample_record

class ProtocolTests(unittest.TestCase):
    def test_fragmented_stream_and_negative_phase(self):
        left, right = socket.socketpair()
        frame = pack_header(1, 0, 0, 4_000_000, 1) + sample_record()
        def send():
            with left:
                for i in range(0, len(frame), 3):
                    left.sendall(frame[i:i+3])
        t = threading.Thread(target=send); t.start()
        with right:
            h = parse_header(recv_exact(right, HEADER.size))
            row = decode_record(recv_exact(right, h['length']), h, 0)
        t.join()
        self.assertEqual(HEADER.size, 64)
        self.assertLess(row['current_phase_raw'], 0)
        self.assertAlmostEqual(row['voltage_input_peak_v'], 0.1, places=10)
        self.assertAlmostEqual(row['raw_phase_difference_deg'], 15, places=8)
        self.assertIsNone(row['real_power_w'])

    def test_continuity_and_bad_header(self):
        c = Continuity()
        c.check(parse_header(pack_header(1, 0, 0, 4_000_000, 1)))
        with self.assertRaises(ValueError):
            c.check(parse_header(pack_header(1, 2, 2, 4_000_000, 1)))
        bad = bytearray(pack_header(1, 0, 0, 4_000_000, 1)); bad[0] = 0
        with self.assertRaises(ValueError):
            parse_header(bad)

    def test_all_records_exported_and_truncation_detected(self):
        with tempfile.TemporaryDirectory() as d:
            p = Path(d) / 'capture.rvi'
            p.write_bytes(pack_header(1, 0, 0, 4_000_000, 3) + sample_record() * 3)
            out = io.StringIO()
            self.assertEqual(export(p, out), 3)
            self.assertEqual(len(out.getvalue().splitlines()), 4)
            p.write_bytes(p.read_bytes()[:-1])
            with self.assertRaises(ValueError):
                export(p, io.StringIO())

    def test_explicit_sensor_scaling(self):
        h = parse_header(pack_header(1, 0, 0, 4_000_000, 1))
        row = decode_record(sample_record(), h, 0, voltage_scale=10, current_v_per_a=0.1)
        self.assertAlmostEqual(row['physical_voltage_peak_v'], 1, places=8)
        self.assertAlmostEqual(row['physical_current_peak_a'], .25, places=8)
        self.assertIsNotNone(row['real_power_w'])

if __name__ == '__main__':
    unittest.main()
