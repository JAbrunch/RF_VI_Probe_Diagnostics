"""Board TCP receiver + durable binary recording + browser HTTP API. Standard library only."""
import argparse
import csv
import io
import json
import math
import os
import socket
import threading
import time
from decimal import Decimal
from datetime import datetime, timezone
from http.server import SimpleHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from urllib.parse import urlsplit
from protocol import MICROHERTZ_PER_HZ, frequency_microhertz
from protocol import HARDWARE_FREQUENCY_HZ, INTENDED_FREQUENCY_HZ, SIMULATION_FREQUENCY_HZ
from protocol import HEADER, Continuity, recv_exact, parse_header, latest_measurement
from export_csv import rows, GUI_CSV_FIELDS, gui_csv_row
from calibration import FrequencyCalibration, resolve_calibration
from power_averaging import PowerAverager

class Board:
    def __init__(self, address, control_port):
        self.address, self.port = address, control_port
        self.lock = threading.Lock()
        self.sock = None
        self.request_id = 0

    def command(self, command):
        with self.lock:
            try:
                if self.sock is None:
                    self.sock = socket.create_connection((self.address, self.port), timeout=3)
                self.request_id += 1
                self.sock.sendall(f'{self.request_id} {command}\n'.encode('ascii'))
                raw = bytearray()
                while not raw.endswith(b'\n'):
                    raw.extend(recv_exact(self.sock, 1))
                    if len(raw) > 2048:
                        raise ValueError('oversized command reply')
                result = json.loads(raw)
                if result.get('id') != self.request_id:
                    raise ValueError('command reply ID mismatch')
                return result
            except Exception:
                if self.sock is not None:
                    self.sock.close()
                self.sock = None
                # Never silently retry START or frequency commands with uncertain outcome.
                raise

class Recorder:
    def __init__(self, args):
        self.args = args
        self.frequency_limits = (SIMULATION_FREQUENCY_HZ if args.source == 'simulation'
                                 else HARDWARE_FREQUENCY_HZ)
        self.board = Board(args.board, args.control_port)
        self.lock = threading.Lock()
        self.operation_lock = threading.Lock()
        self.manifest_lock = threading.Lock()
        self.connected = False
        self.error = None
        self.latest = None
        self.received = 0.0
        self.frames = self.records = self.safe_bytes = 0
        self.latest_run = None
        self.power_averager = PowerAverager(
            getattr(args, 'power_window_seconds', 1.0),
            getattr(args, 'assumed_voltage_error_pct', 2.0),
            getattr(args, 'assumed_current_error_pct', 2.0),
            getattr(args, 'assumed_phase_error_deg', 1.0))
        self.run_counts = {}
        # Blocks received per run (last sequence + 1). Continuity() has already
        # rejected gaps, so this equals the number of DMA blocks that arrived.
        self.run_blocks = {}
        self.completed_runs = set()
        self.connected_event = threading.Event()
        self.stop_event = threading.Event()
        self.capture = Path(args.capture).resolve()
        self.capture.parent.mkdir(parents=True, exist_ok=True)
        # Never overwrite an earlier recording.
        self.file = self.capture.open('xb', buffering=0)
        self.manifest = Path(str(self.capture) + '.json')
        self.write_manifest()

    def write_manifest(self):
        with self.lock:
            data = dict(source=self.args.source, capture=str(self.capture),
                        frames=self.frames, records=self.records, error=self.error,
                        complete_runs=sorted(self.completed_runs),
                        all_runs_verified=self.error is None and bool(self.run_counts) and
                            all(r in self.completed_runs for r in self.run_counts),
                        run_record_counts=self.run_counts,
                        voltage_scale=self.args.voltage_scale,
                        current_v_per_a=self.args.current_v_per_a,
                        calibration_csv=getattr(self.args, 'calibration_csv', None),
                        interpolation='pchip' if getattr(self.args, 'calibration', None) else None,
                        calibration_table=(self.args.calibration.snapshot()
                                           if getattr(self.args, 'calibration', None) else None),
                        note='Nominal sample timing only. Calibration and sensor response require lab validation.')
        with self.manifest_lock:
            temporary = Path(str(self.manifest) + '.tmp')
            temporary.write_text(json.dumps(data, indent=2) + '\n')
            temporary.replace(self.manifest)

    def receive(self):
        try:
            continuity = Continuity()
            with socket.create_connection((self.args.board, self.args.data_port), timeout=3) as sock:
                sock.settimeout(1)
                with self.lock:
                    self.connected = True
                self.connected_event.set()
                # Exact-read timeouts cannot discard partial data: keep the socket
                # blocking after connect. close/shutdown is used on application exit.
                sock.settimeout(None)
                self.data_socket = sock
                while not self.stop_event.is_set():
                    raw = recv_exact(sock, HEADER.size)
                    h = parse_header(raw, self.frequency_limits)
                    payload = recv_exact(sock, h['length'])
                    continuity.check(h)
                    # Data is recorded before GUI decoding. Binary file is authoritative;
                    # CSV conversion runs separately from the high-rate receiver.
                    frame = raw + payload
                    view = memoryview(frame)
                    while view:
                        n = self.file.write(view)
                        if not n:
                            raise OSError('short capture write')
                        view = view[n:]
                    latest = latest_measurement(payload, h, self.args.voltage_scale,
                                                self.args.current_v_per_a, self.args.source,
                                                getattr(self.args, 'calibration', None))
                    vs, cs, phase = resolve_calibration(
                        h['frequency'], getattr(self.args, 'calibration', None),
                        self.args.voltage_scale, self.args.current_v_per_a)
                    averaged = self.power_averager.add_frame(payload, h, vs, cs, phase)
                    if averaged is not None:
                        latest['power'] = averaged
                    # Last completed 3-second window, computed from the very
                    # same subsampled calibrated records as the power display.
                    latest['statistics'] = self.power_averager.statistics.completed
                    with self.lock:
                        self.safe_bytes += len(frame)
                        self.frames += 1
                        self.records += h['count']
                        self.run_counts[h['run_id']] = self.run_counts.get(h['run_id'], 0) + h['count']
                        if not (h['fault'] or h['flags'] & 4):
                            self.run_blocks[h['run_id']] = h['sequence'] + 1
                        self.latest_run = h['run_id']
                        self.latest, self.received = latest, time.monotonic()
                    if h['fault'] or h['flags'] & 4:
                        raise ValueError('board reported acquisition fault; recording incomplete')
        except Exception as exc:
            if not self.stop_event.is_set():
                with self.lock:
                    self.error = str(exc)
                try:
                    self.board.command('STOP')
                except Exception:
                    pass
        finally:
            with self.lock:
                self.connected = False
            self.write_manifest()

    def stop_and_verify(self):
        response = self.board.command('STOP')
        if not response['ok']:
            raise ValueError(response['error'])
        deadline = time.monotonic() + 10
        while time.monotonic() < deadline:
            status = self.board.command('STATUS')
            if status['fault'] or status['incomplete']:
                raise ValueError('board reports incomplete capture; restart application after inspection')
            # One frame per completed DMA block. Record counts per frame depend on
            # board-side decimation (205/204 at 20x), so compare frames, not records.
            expected = status['completed_blocks']
            with self.lock:
                if self.error:
                    raise ValueError(self.error)
                received = self.run_blocks.get(status['run_id'], 0)
            if not status['running'] and status['queued_blocks'] == 0 and received == expected:
                os.fsync(self.file.fileno())
                with self.lock:
                    self.completed_runs.add(status['run_id'])
                self.write_manifest()
                return status
            time.sleep(0.05)
        raise TimeoutError('stop/drain verification timed out; no completeness claim')

    def operation(self, name, frequency=None):
        with self.operation_lock:
            if name == 'start':
                with self.lock:
                    if not self.connected or self.error:
                        raise ValueError('healthy data receiver required')
                result = self.board.command('START')
                if result['ok']:
                    with self.lock:
                        self.run_counts.setdefault(result['run_id'], 0)
            elif name == 'stop':
                return self.stop_and_verify()
            else:
                result = self.board.command('STATUS')
            if not result['ok']:
                raise ValueError(result['error'])
            return result

    def set_frequency(self, frequency):
        # One serialized operation, including the initial running-state snapshot.
        with self.operation_lock:
            status = self.board.command('STATUS')
            running = status['running']
            self.stop_and_verify()
            result = self.board.command(f'SET_FREQUENCY {frequency}')
            if not result['ok']:
                raise ValueError(result['error'])
            if running:
                restarted = self.board.command('START')
                if not restarted['ok']:
                    raise ValueError(restarted['error'])
                with self.lock:
                    self.run_counts.setdefault(restarted['run_id'], 0)
            return result

    def snapshot(self):
        with self.lock:
            result = dict(self.latest or dict(source=self.args.source, voltage={}, current={},
                          sequence_number=0, configured_frequency_hz=6_500_000,
                          phase_difference_deg=None))
            result.update(frequency_limits_hz=self.frequency_limits,
                          intended_frequency_hz=INTENDED_FREQUENCY_HZ, connected=self.connected,
                          stale=self.latest is None or time.monotonic() - self.received > 1,
                          recording_error=self.error, recorded_records=self.records,
                          complete_runs=sorted(self.completed_runs))
            return result

    def close(self):
        self.stop_event.set()
        if hasattr(self, 'data_socket'):
            try:
                self.data_socket.shutdown(socket.SHUT_RDWR)
            except OSError:
                pass
        self.thread.join(timeout=4)
        os.fsync(self.file.fileno())
        self.file.close()
        self.write_manifest()

def handler_for(recorder):
    web = Path(__file__).parent / 'web'
    class Handler(SimpleHTTPRequestHandler):
        def __init__(self, *args, **kwargs):
            super().__init__(*args, directory=str(web), **kwargs)

        def end_headers(self):
            # Avoid stale HTML, JS and CSS when a user updates the GUI in place.
            # Existing API responses already specify no-store separately.
            if not urlsplit(self.path).path.startswith('/api/'):
                self.send_header('Cache-Control', 'no-store, no-cache, must-revalidate')
                self.send_header('Pragma', 'no-cache')
                self.send_header('Expires', '0')
            super().end_headers()

        def log_message(self, fmt, *args):
            pass

        def send_json(self, status, data):
            raw = json.dumps(data, allow_nan=False).encode()
            self.send_response(status)
            self.send_header('Content-Type', 'application/json')
            self.send_header('Content-Length', str(len(raw)))
            self.send_header('Cache-Control', 'no-store')
            self.end_headers()
            self.wfile.write(raw)

        def do_GET(self):
            path = urlsplit(self.path).path
            if path == '/api/version':
                self.send_json(200, {'gui_build': '3s-statistics-stddev-v3',
                                     'statistics_enabled': True,
                                     'web_directory': str(web.resolve())})
            elif path == '/api/measurements':
                self.send_json(200, recorder.snapshot())
            elif path == '/api/status':
                try:
                    self.send_json(200, recorder.operation('status'))
                except Exception as exc:
                    self.send_json(503, {'error': str(exc)})
            elif path == '/api/export.csv':
                # Snapshot an integral-frame boundary. Recording can continue.
                with recorder.lock:
                    limit = recorder.safe_bytes
                self.send_response(200)
                self.send_header('Content-Type', 'text/csv; charset=utf-8')
                self.send_header('Content-Disposition', 'attachment; filename="rf_measurements.csv"')
                self.send_header('Connection', 'close')
                self.end_headers()
                self.close_connection = True
                try:
                    out = io.StringIO()
                    writer = csv.DictWriter(out, fieldnames=GUI_CSV_FIELDS)
                    writer.writeheader()
                    self.wfile.write(out.getvalue().encode())
                    for row in rows(recorder.capture, recorder.args.voltage_scale,
                                    recorder.args.current_v_per_a, limit,
                                    getattr(recorder.args, 'calibration', None)):
                        out.seek(0); out.truncate(0); writer.writerow(gui_csv_row(row))
                        self.wfile.write(out.getvalue().encode())
                except (BrokenPipeError, ConnectionResetError):
                    pass
            else:
                super().do_GET()

        def do_POST(self):
            try:
                length = int(self.headers.get('Content-Length', '0'))
                if not 0 < length <= 256:
                    raise ValueError('invalid request length')
                payload = json.loads(self.rfile.read(length), parse_float=Decimal)
                if self.path == '/api/frequency':
                    value = payload.get('frequency_hz')
                    minimum, maximum = recorder.frequency_limits
                    if recorder.args.source == 'simulation' and type(value) in (int, Decimal):
                        microhertz = frequency_microhertz(value)
                        whole, fraction = divmod(microhertz, MICROHERTZ_PER_HZ)
                        value = f'{whole}.{fraction:06d}' if fraction else whole
                    elif type(value) is not int or not minimum <= value <= maximum:
                        raise ValueError(f'frequency_hz must be an integer from {minimum} to {maximum}')
                    result = recorder.set_frequency(value)
                    self.send_json(200, dict(applied=True, source=recorder.args.source,
                                            configured_frequency_hz=result['configured_frequency_hz'],
                                            confirmation='gpio_readback'))
                elif self.path == '/api/acquisition' and payload.get('action') in ('start', 'stop'):
                    self.send_json(200, recorder.operation(payload['action']))
                else:
                    self.send_json(404, {'error': 'unknown operation'})
            except (ValueError, KeyError, json.JSONDecodeError) as exc:
                self.send_json(400, {'error': str(exc)})
            except Exception as exc:
                self.send_json(503, {'error': str(exc)})
    return Handler

def main(argv=None):
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--board', default='192.168.1.10')
    p.add_argument('--control-port', type=int, default=7000)
    p.add_argument('--data-port', type=int, default=7001)
    p.add_argument('--port', type=int, default=8765)
    p.add_argument('--capture', default='captures/' + datetime.now(timezone.utc).strftime('%Y%m%dT%H%M%S%fZ') + '.rvi')
    p.add_argument('--source', choices=['hardware', 'simulation'], default='hardware')
    p.add_argument('--voltage-scale', type=float, help='physical volts / ADC input volt; only if calibrated')
    p.add_argument('--current-v-per-a', type=float, help='ADC input volts / physical amp; only if calibrated')
    p.add_argument('--calibration-csv', help='calibration file with PCHIP V/I/phase coefficients')
    p.add_argument('--power-window-seconds', type=float, default=1.0)
    p.add_argument('--assumed-phase-error-deg', type=float, default=1.0)
    p.add_argument('--assumed-voltage-error-pct', type=float, default=2.0)
    p.add_argument('--assumed-current-error-pct', type=float, default=2.0)
    p.add_argument('--open-browser', action='store_true')
    args = p.parse_args(argv)
    for x in (args.voltage_scale, args.current_v_per_a):
        if x is not None and (not math.isfinite(x) or x <= 0):
            p.error('sensor conversion factors must be finite and positive')
    try:
        args.calibration = (FrequencyCalibration.from_csv(args.calibration_csv)
                            if args.calibration_csv else None)
    except (OSError, ValueError) as exc:
        p.error('calibration CSV: ' + str(exc))
    try:
        PowerAverager(args.power_window_seconds, args.assumed_voltage_error_pct,
                      args.assumed_current_error_pct, args.assumed_phase_error_deg)
    except ValueError as exc:
        p.error(str(exc))
    if args.calibration is not None:
        print('PCHIP calibration loaded: ' + args.calibration_csv, flush=True)
    # Claim the GUI port before opening a capture or connecting to the board.
    server = ThreadingHTTPServer(('127.0.0.1', args.port), SimpleHTTPRequestHandler)
    try:
        recorder = Recorder(args)
    except Exception:
        server.server_close()
        raise
    server.RequestHandlerClass = handler_for(recorder)
    recorder.thread = threading.Thread(target=recorder.receive, daemon=True)
    recorder.thread.start()
    server.daemon_threads = True
    print(f'GUI: http://127.0.0.1:{args.port}; capture: {recorder.capture}', flush=True)
    print(f'GUI build: 3s-statistics-stddev-v3; web files: {(Path(__file__).parent / "web").resolve()}', flush=True)
    print('Use Stop acquisition and wait for verification before exiting.', flush=True)
    try:
        if args.open_browser:
            import webbrowser
            threading.Thread(target=webbrowser.open, args=(f'http://127.0.0.1:{server.server_port}',),
                             daemon=True).start()
        server.serve_forever()
    except KeyboardInterrupt:
        try:
            recorder.operation('stop')
        except Exception as exc:
            print(f'Capture not verified complete: {exc}', flush=True)
    finally:
        server.server_close()
        recorder.close()

if __name__ == '__main__':
    main()
