"""Build firmware/src/capture_ring.c for the host and run its DMA-model scenarios."""
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
FIRMWARE = ROOT / 'firmware' / 'src'
HARNESS = Path(__file__).resolve().parent / 'firmware_host'


@unittest.skipUnless(shutil.which('cc'), 'host C compiler not available')
class FirmwareCaptureRingTest(unittest.TestCase):
    def test_capture_ring_scenarios(self):
        with tempfile.TemporaryDirectory() as tmp:
            exe = Path(tmp) / 'test_capture_ring'
            build = subprocess.run(
                ['cc', '-std=gnu11', '-O1', '-Wall', '-Wextra', '-Werror',
                 '-I', str(HARNESS / 'stubs'), '-I', str(FIRMWARE),
                 str(HARNESS / 'test_capture_ring.c'), str(FIRMWARE / 'capture_ring.c'),
                 '-o', str(exe)],
                capture_output=True, text=True)
            self.assertEqual(build.returncode, 0, build.stderr)
            run = subprocess.run([str(exe)], capture_output=True, text=True, timeout=60)
            self.assertEqual(run.returncode, 0, run.stdout + run.stderr)


if __name__ == '__main__':
    unittest.main()
