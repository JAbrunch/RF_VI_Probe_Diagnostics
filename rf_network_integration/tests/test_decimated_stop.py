"""Stop must verify a run whose frames are decimated on the board (PS_DECIMATION_FACTOR=20)."""
import csv
import io
import json
import socket
import subprocess
import sys
import tempfile
import time
import unittest
import urllib.error
import urllib.request
from pathlib import Path

HOST = Path(__file__).resolve().parents[1] / 'host'
sys.path.insert(0, str(HOST))
from simulator import decimated_frame  # noqa: E402


def free_port():
    with socket.socket() as s:
        s.bind(('127.0.0.1', 0))
        return s.getsockname()[1]


class DecimatedFramingTests(unittest.TestCase):
    def test_frame_sizes_match_firmware(self):
        # Five 4096-record blocks at factor 20: 205,205,205,205,204 records, continuous.
        frames = [decimated_frame(n, 20) for n in range(5)]
        self.assertEqual([count for _, count in frames], [205, 205, 205, 205, 204])
        expected_first = 0
        for first, count in frames:
            self.assertEqual(first, expected_first)
            expected_first += count
        self.assertEqual(expected_first, 5 * 4096 // 20)


class DecimatedStopTests(unittest.TestCase):
    def test_stop_verifies_decimated_run(self):
        control, data, http = free_port(), free_port(), free_port()
        with tempfile.TemporaryDirectory() as directory:
            capture = Path(directory) / 'capture.rvi'
            sim = subprocess.Popen([sys.executable, str(HOST / 'simulator.py'),
                '--control-port', str(control), '--data-port', str(data), '--decimation', '20'],
                stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
            bridge = None
            try:
                self.assertIn('SIMULATION', sim.stdout.readline())
                bridge = subprocess.Popen([sys.executable, str(HOST / 'bridge.py'),
                    '--board', '127.0.0.1', '--control-port', str(control), '--data-port', str(data),
                    '--port', str(http), '--capture', str(capture), '--source', 'hardware'],
                    stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
                base = f'http://127.0.0.1:{http}'

                def request(path, payload=None):
                    r = urllib.request.Request(base + path,
                        data=None if payload is None else json.dumps(payload).encode(),
                        headers={} if payload is None else {'Content-Type': 'application/json'})
                    with urllib.request.urlopen(r, timeout=20) as response:
                        return response.read()

                deadline = time.monotonic() + 5
                while True:
                    try:
                        if json.loads(request('/api/measurements'))['connected']:
                            break
                    except (OSError, urllib.error.URLError):
                        pass
                    if time.monotonic() > deadline:
                        self.fail('bridge startup timeout')
                    time.sleep(.03)

                for _ in range(2):  # second run checks reuse after a verified Stop
                    request('/api/acquisition', {'action': 'start'})
                    time.sleep(.25)
                    try:
                        request('/api/acquisition', {'action': 'stop'})
                    except urllib.error.HTTPError as exc:
                        self.fail(f'stop rejected a complete decimated run: {exc.read().decode()}')

                snapshot = json.loads(request('/api/measurements'))
                rows = list(csv.DictReader(io.StringIO(request('/api/export.csv').decode())))
                self.assertEqual(len(rows), snapshot['recorded_records'])
                manifest = json.loads(Path(str(capture) + '.json').read_text())
                self.assertTrue(manifest['all_runs_verified'])
                self.assertEqual(len(manifest['complete_runs']), 2)
                for count in manifest['run_record_counts'].values():
                    self.assertGreater(count, 0)
                    self.assertLess(count, 4096)  # decimated, not full-rate
            finally:
                for process in (bridge, sim):
                    if process is not None:
                        if process.poll() is None:
                            process.terminate()
                        process.communicate(timeout=5)


if __name__ == '__main__':
    unittest.main()
