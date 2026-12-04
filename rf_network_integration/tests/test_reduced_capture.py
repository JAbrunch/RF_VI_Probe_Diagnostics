import socket
import sys
import tempfile
import threading
import time
import unittest
from pathlib import Path
from types import SimpleNamespace
from unittest.mock import Mock, patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'host'))
from bridge import Recorder
from export_csv import rows
from protocol import pack_header
from simulator import sample_record


class ReducedCaptureTests(unittest.TestCase):
    def test_stop_after_five_reduced_frames(self):
        with tempfile.TemporaryDirectory() as directory:
            recorder = Recorder(SimpleNamespace(
                capture=Path(directory) / 'capture.rvi', source='hardware',
                board='127.0.0.1', control_port=7000, data_port=7001,
                voltage_scale=None, current_v_per_a=None))
            status = dict(ok=True, run_id=1, completed_blocks=5,
                          queued_blocks=0, running=False, fault=0, incomplete=False)
            recorder.board.command = Mock(return_value=status)
            rx, tx = socket.socketpair()
            first = 0
            frames = []
            for seq, count in enumerate((205, 205, 205, 205, 204)):
                header = pack_header(1, seq, first, 6_500_000, count, rate=5000)
                frames.append(header + sample_record() * count)
                first += count
            with tx, patch('bridge.socket.create_connection', return_value=rx):
                thread = threading.Thread(target=recorder.receive)
                recorder.thread = thread
                thread.start()
                try:
                    self.assertTrue(recorder.connected_event.wait(1))
                    tx.sendall(b''.join(frames[:-1]))
                    deadline = time.monotonic() + 2
                    while recorder.run_counts.get(1) != 820:
                        if time.monotonic() > deadline:
                            self.fail('receiver did not record four frames')
                        time.sleep(0.01)
                    with patch('bridge.time.monotonic', side_effect=[0, 1, 11]):
                        with self.assertRaises(TimeoutError):
                            recorder.stop_and_verify()
                    self.assertNotIn(1, recorder.completed_runs)
                    tx.sendall(frames[-1])
                    recorder.stop_and_verify()
                    self.assertEqual(recorder.run_blocks[1], 5)
                    self.assertEqual(recorder.run_counts[1], 1024)
                    self.assertEqual(len(list(rows(recorder.capture))), 1024)
                finally:
                    recorder.stop_event.set()
                    tx.shutdown(socket.SHUT_WR)
                    thread.join(2)
                    recorder.close()
