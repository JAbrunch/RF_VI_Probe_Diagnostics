"""Laptop-only board simulator: TCP commands and binary data. No third-party packages."""
import argparse
import json
import socket
import threading
import time
from protocol import MICROHERTZ_PER_HZ, PHASE_DELAY_S, frequency_microhertz, pack_header

def sample_record(phase_deg=None, frequency=0, voltage_v=0.1, current_v=0.025):
    """One RVI1 record. phase_deg is the displayed (corrected) V - I phase at
    `frequency`; None keeps the original fixed raw phase of +15 degrees."""
    scale = 2375291424.0 * 0.9999523162841797 * 0.4999713897705078 * 8192
    vm, im = round(voltage_v * scale), round(current_v * scale)
    # protocol.decode_record subtracts the 9.93 ns path delay; add it back here.
    raw_deg = 15 if phase_deg is None else phase_deg + 360.0 * frequency * PHASE_DELAY_S
    raw_deg = (raw_deg + 180.0) % 360.0 - 180.0
    vp, ip = 0, round(-raw_deg / 180 * 35184372088832)
    return (im.to_bytes(6, 'little') + ip.to_bytes(6, 'little', signed=True) +
            vm.to_bytes(6, 'little') + vp.to_bytes(6, 'little', signed=True))

BLOCK_RECORDS = 4096

def decimated_frame(sequence, factor):
    """Mirror firmware main.c decimate_block(): keep every factor-th record of the
    stream, so frame sizes alternate (205/204 for factor 20) and first stays continuous."""
    first_record = sequence * BLOCK_RECORDS
    offset = (factor - first_record % factor) % factor
    count = len(range(offset, BLOCK_RECORDS, factor))
    return (first_record + offset) // factor, count

class Simulator:
    def __init__(self, args):
        self.args, self.lock = args, threading.Lock()
        self.running = self.connected = self.inflight = False
        self.frequency, self.run, self.sequence = 6_500_000, 0, 0

    def command(self, raw):
        parts = raw.decode('ascii').strip().split()
        with self.lock:
            request_id, error = int(parts[0]), ''
            if parts[1:] == ['START']:
                if not self.connected or self.running or self.inflight:
                    error = 'not_ready'
                else:
                    self.run += 1; self.sequence = 0; self.running = True
            elif parts[1:] == ['STOP']:
                self.running = False
            elif len(parts) == 3 and parts[1] == 'SET_FREQUENCY':
                try:
                    microhertz = frequency_microhertz(parts[2])
                except ValueError:
                    microhertz = 0
                if self.running or self.inflight or not microhertz:
                    error = 'stop_and_drain_or_invalid_frequency'
                else:
                    whole, fraction = divmod(microhertz, MICROHERTZ_PER_HZ)
                    self.frequency = microhertz / MICROHERTZ_PER_HZ if fraction else whole
            elif parts[1:] != ['STATUS']:
                error = 'unknown_command'
            return dict(id=request_id, ok=not bool(error), error=error,
                        running=self.running, queued_blocks=int(self.inflight),
                        completed_blocks=self.sequence, run_id=self.run,
                        configured_frequency_hz=self.frequency, fault=0,
                        incomplete=False, data_connected=self.connected, calibration_valid=True)

    def control(self, server):
        while True:
            conn, _ = server.accept()
            with conn:
                try:
                    with conn.makefile('rb') as reader:
                        while line := reader.readline(129):
                            conn.sendall(json.dumps(self.command(line)).encode() + b'\n')
                except (OSError, ValueError, IndexError):
                    pass

    def data(self, server):
        factor = self.args.decimation
        while True:
            conn, _ = server.accept()
            with conn:
                with self.lock:
                    self.connected = True
                try:
                    while True:
                        with self.lock:
                            active = self.running
                            if active:
                                first, count = decimated_frame(self.sequence, factor)
                                header = pack_header(self.run, self.sequence, first,
                                                     self.frequency, count,
                                                     flags=1 | (2 if self.sequence < 4 else 0),
                                                     rate=100_000 // factor)
                                payload = sample_record(self.args.phase_deg, self.frequency,
                                                        self.args.voltage_mv / 1000,
                                                        self.args.current_mv / 1000) * count
                                self.inflight = True
                        if not active:
                            time.sleep(0.005)
                            continue
                        frame = header + payload
                        if self.args.fragment:
                            conn.sendall(frame[:7]); conn.sendall(frame[7:53]); conn.sendall(frame[53:])
                        else:
                            conn.sendall(frame)
                        with self.lock:
                            self.sequence += 1; self.inflight = False
                        time.sleep(0.04096)
                except OSError:
                    pass
                finally:
                    with self.lock:
                        self.running = self.connected = self.inflight = False

def listen(port):
    sock = socket.socket()
    sock.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    sock.bind(('127.0.0.1', port)); sock.listen(1)
    return sock

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--control-port', type=int, default=7000)
    parser.add_argument('--data-port', type=int, default=7001)
    parser.add_argument('--fragment', action='store_true')
    parser.add_argument('--decimation', type=int, default=1,
                        help='frame blocks like the firmware PS_DECIMATION_FACTOR (20 on the board)')
    parser.add_argument('--phase-deg', type=float, default=None,
                        help='phase difference shown in the GUI (voltage - current), e.g. 30')
    parser.add_argument('--voltage-mv', type=float, default=100.0, help='simulated voltage peak (ADC mV)')
    parser.add_argument('--current-mv', type=float, default=25.0, help='simulated current peak (ADC mV)')
    args = parser.parse_args()
    sim = Simulator(args)
    control, data = listen(args.control_port), listen(args.data_port)
    threading.Thread(target=sim.control, args=(control,), daemon=True).start()
    print('SIMULATION: listening on localhost; waiting for START', flush=True)
    try:
        sim.data(data)
    except KeyboardInterrupt:
        pass

if __name__ == '__main__':
    main()
