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

def free_port():
    with socket.socket() as s:
        s.bind(('127.0.0.1', 0))
        return s.getsockname()[1]

class EndToEndTests(unittest.TestCase):
    def test_record_frequency_change_and_csv(self):
        control, data, http = free_port(), free_port(), free_port()
        with tempfile.TemporaryDirectory() as directory:
            capture = Path(directory) / 'capture.rvi'
            sim = subprocess.Popen([sys.executable, str(HOST / 'simulator.py'),
                '--control-port', str(control), '--data-port', str(data), '--fragment'],
                stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
            bridge = None
            try:
                self.assertIn('SIMULATION', sim.stdout.readline())
                bridge = subprocess.Popen([sys.executable, str(HOST / 'bridge.py'),
                    '--board', '127.0.0.1', '--control-port', str(control), '--data-port', str(data),
                    '--port', str(http), '--capture', str(capture), '--source', 'simulation'],
                    stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
                base = f'http://127.0.0.1:{http}'
                def request(path, payload=None):
                    r = urllib.request.Request(base + path,
                        data=None if payload is None else json.dumps(payload).encode(),
                        headers={} if payload is None else {'Content-Type': 'application/json'})
                    with urllib.request.urlopen(r, timeout=15) as response:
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
                self.assertEqual(json.loads(request('/api/measurements'))['frequency_limits_hz'],
                                 [0.000001, 20_000_000])
                request('/api/frequency', {'frequency_hz': 0.000001})
                request('/api/acquisition', {'action': 'start'})
                time.sleep(.16)
                changed = json.loads(request('/api/frequency', {'frequency_hz': 20_000_000}))
                self.assertTrue(changed['applied'])
                time.sleep(.13)
                request('/api/acquisition', {'action': 'stop'})
                snapshot = json.loads(request('/api/measurements'))
                rows = list(csv.DictReader(io.StringIO(request('/api/export.csv').decode())))
                self.assertEqual(len(rows), snapshot['recorded_records'])
                self.assertGreater(len(rows), 4096)
                self.assertEqual({r['configured_frequency_hz'] for r in rows}, {'1e-06', '20000000'})
                manifest = json.loads(Path(str(capture) + '.json').read_text())
                self.assertTrue(manifest['all_runs_verified'])
                for invalid in (0, 0.0000009, 1.0000001, 20_000_001):
                    with self.assertRaises(urllib.error.HTTPError) as caught:
                        request('/api/frequency', {'frequency_hz': invalid})
                    with caught.exception as response:
                        self.assertEqual(response.code, 400)
                request('/api/acquisition', {'action': 'start'})
                time.sleep(.06)
                sim.terminate(); sim.wait(timeout=5)
                deadline = time.monotonic() + 5
                while not json.loads(request('/api/measurements'))['recording_error']:
                    if time.monotonic() > deadline:
                        self.fail('disconnect was not detected')
                    time.sleep(.02)
            finally:
                for process in (bridge, sim):
                    if process is not None:
                        if process.poll() is None:
                            process.terminate()
                        process.communicate(timeout=5)

if __name__ == '__main__':
    unittest.main()
