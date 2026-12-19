"""RVI1 v1: little-endian 64-byte header plus packed V/I records."""
from decimal import Decimal, InvalidOperation
import math
import struct

# Fixed V/I path delay difference removed from the measured phase.
PHASE_DELAY_S = 9.93e-9
HEADER = struct.Struct('<4sHHIIQQIIIIIIII')
RECORD_BYTES = 24
MAX_RECORDS = 4096
# Board accepts any DDS frequency below Nyquist (firmware app_config.h DDS_*_FREQ_HZ);
# the probe is designed for INTENDED_FREQUENCY_HZ and is unvalidated outside it.
HARDWARE_FREQUENCY_HZ = (1, 49_999_999)
INTENDED_FREQUENCY_HZ = (4_000_000, 8_000_000)
SIMULATION_FREQUENCY_HZ = (0.000001, 20_000_000)
MICROHERTZ_PER_HZ = 1_000_000
CSV_FIELDS = [
    'run_id', 'block_sequence', 'record_index', 'nominal_time_s',
    'configured_frequency_hz', 'flags', 'fault',
    'voltage_magnitude_raw', 'voltage_phase_raw',
    'current_magnitude_raw', 'current_phase_raw',
    'voltage_input_peak_v', 'voltage_input_rms_v',
    'current_input_peak_v', 'current_input_rms_v',
    'raw_phase_difference_deg', 'corrected_phase_difference_deg',
    'physical_voltage_peak_v', 'physical_voltage_rms_v',
    'physical_current_peak_a', 'physical_current_rms_a',
    'power_factor', 'apparent_power_va', 'real_power_w', 'reactive_power_var',
    'physical_phase_difference_deg', 'sensor_phase_offset_deg',
    'voltage_scale_applied', 'current_v_per_a_applied',
]

def recv_exact(sock, n):
    chunks = bytearray()
    while len(chunks) < n:
        part = sock.recv(n - len(chunks))
        if not part:
            raise EOFError('connection ended before the next complete frame')
        chunks.extend(part)
    return bytes(chunks)

def frequency_microhertz(value):
    """Convert a simulation frequency in Hz to exact integer microhertz."""
    try:
        hz = Decimal(str(value))
    except InvalidOperation:
        raise ValueError('invalid frequency') from None
    if not hz.is_finite() or not Decimal('0.000001') <= hz <= SIMULATION_FREQUENCY_HZ[1]:
        raise ValueError('simulation frequency must be between 1 µHz and 20 MHz')
    microhertz = int(hz * MICROHERTZ_PER_HZ)
    if hz != Decimal(microhertz) / MICROHERTZ_PER_HZ:
        raise ValueError('simulation frequency resolution is 1 µHz')
    return microhertz


def parse_header(raw, frequency_limits=SIMULATION_FREQUENCY_HZ):
    values = HEADER.unpack(raw)
    magic, version, kind, length, run, seq, first, freq, count, flags, fault, gv, gi, rate, reserved = values
    if version == 2 and frequency_limits == SIMULATION_FREQUENCY_HZ and 0 < reserved < MICROHERTZ_PER_HZ:
        freq = (freq * MICROHERTZ_PER_HZ + reserved) / MICROHERTZ_PER_HZ
    elif version != 1 or reserved:
        raise ValueError('invalid RVI1 frequency encoding')
    if (magic != b'RVI1' or kind != 1 or
            not 0 < count <= MAX_RECORDS or length != count * RECORD_BYTES or
            not frequency_limits[0] <= freq <= frequency_limits[1] or not rate or not gv or not gi):
        raise ValueError('invalid RVI1 header')
    return dict(length=length, run_id=run, sequence=seq, first=first,
                frequency=freq, count=count, flags=flags, fault=fault,
                gain_v=gv / 1e9, gain_i=gi / 1e9, rate=rate)

def pack_header(run, sequence, first, frequency, count, flags=1, fault=0,
                gain_v=1_000_000_000, gain_i=1_000_000_000, rate=100_000):
    whole, fraction = divmod(frequency_microhertz(frequency), MICROHERTZ_PER_HZ)
    version = 2 if fraction else 1
    return HEADER.pack(b'RVI1', version, 1, count * RECORD_BYTES, run, sequence,
                       first, whole, count, flags, fault, gain_v, gain_i, rate, fraction)

class Continuity:
    def __init__(self):
        self.run = None
        self.sequence = self.first = 0

    def check(self, h):
        if h['run_id'] != self.run:
            if h['sequence'] != 0 or h['first'] != 0:
                raise ValueError('capture begins after the start of a run')
            self.run = h['run_id']
            self.sequence = self.first = 0
        if h['sequence'] != self.sequence or h['first'] != self.first:
            raise ValueError('missing or duplicated measurement block')
        self.sequence += 1
        self.first += h['count']

def wrap_phase(deg):
    return (deg + 180.0) % 360.0 - 180.0

def decode_record(record, h, offset, voltage_scale=None, current_v_per_a=None,
                  phase_offset_deg=None):
    if len(record) != RECORD_BYTES:
        raise ValueError('record must contain 24 bytes')
    im = int.from_bytes(record[0:6], 'little')
    ip = int.from_bytes(record[6:12], 'little', signed=True)
    vm = int.from_bytes(record[12:18], 'little')
    vp = int.from_bytes(record[18:24], 'little', signed=True)
    gain = 2375291424.0 * 0.9999523162841797 * 0.4999713897705078 * 8192.0
    vpeak, i_input_peak = vm / gain * h['gain_v'], im / gain * h['gain_i']
    raw_phase = wrap_phase((vp - ip) / 35184372088832.0 * 180.0)
    corrected = wrap_phase(raw_phase - 360.0 * h['frequency'] * PHASE_DELAY_S)
    physical_phase = (wrap_phase(corrected - phase_offset_deg)
                      if phase_offset_deg is not None else None)
    index = h['first'] + offset
    row = dict(zip(CSV_FIELDS, [None] * len(CSV_FIELDS)))
    row.update(run_id=h['run_id'], block_sequence=h['sequence'], record_index=index,
               nominal_time_s=index / h['rate'], configured_frequency_hz=h['frequency'],
               flags=h['flags'], fault=h['fault'], voltage_magnitude_raw=vm,
               voltage_phase_raw=vp, current_magnitude_raw=im, current_phase_raw=ip,
               voltage_input_peak_v=vpeak, voltage_input_rms_v=vpeak / math.sqrt(2),
               current_input_peak_v=i_input_peak, current_input_rms_v=i_input_peak / math.sqrt(2),
               raw_phase_difference_deg=raw_phase, corrected_phase_difference_deg=corrected,
               physical_phase_difference_deg=physical_phase,
               sensor_phase_offset_deg=phase_offset_deg,
               voltage_scale_applied=voltage_scale,
               current_v_per_a_applied=current_v_per_a)
    if voltage_scale is not None:
        row['physical_voltage_peak_v'] = vpeak * voltage_scale
        row['physical_voltage_rms_v'] = vpeak * voltage_scale / math.sqrt(2)
    if current_v_per_a is not None:
        row['physical_current_peak_a'] = i_input_peak / current_v_per_a
        row['physical_current_rms_a'] = i_input_peak / current_v_per_a / math.sqrt(2)
    power_phase = corrected if physical_phase is None else physical_phase
    row['power_factor'] = math.cos(math.radians(power_phase))
    if voltage_scale is not None and current_v_per_a is not None:
        row['apparent_power_va'] = row['physical_voltage_rms_v'] * row['physical_current_rms_a']
        row['real_power_w'] = row['apparent_power_va'] * row['power_factor']
        row['reactive_power_var'] = row['apparent_power_va'] * math.sin(math.radians(power_phase))
    return row

def power_summary(row):
    if row['apparent_power_va'] is not None:
        return dict(calibrated=True, power_factor=row['power_factor'],
                    apparent=row['apparent_power_va'], real=row['real_power_w'],
                    apparent_unit='VA', real_unit='W', reactive=row['reactive_power_var'],
                    reactive_unit='var')
    v_rms = (row['voltage_input_rms_v'] if row['physical_voltage_rms_v'] is None
             else row['physical_voltage_rms_v']) * 1000
    i_rms = row['current_input_rms_v'] * 1000
    return dict(calibrated=False, power_factor=row['power_factor'],
                apparent=v_rms * i_rms, real=v_rms * i_rms * row['power_factor'],
                apparent_unit='mV²', real_unit='mV²')

def latest_measurement(payload, h, voltage_scale=None, current_v_per_a=None,
                       source='hardware', calibration=None):
    from calibration import resolve_calibration
    voltage_scale, current_v_per_a, phase_offset = resolve_calibration(
        h['frequency'], calibration, voltage_scale, current_v_per_a)
    row = decode_record(payload[-24:], h, h['count'] - 1,
                        voltage_scale, current_v_per_a, phase_offset)
    physical_v = row['physical_voltage_peak_v']
    # Existing GUI voltage card is explicitly labeled ADC input unless a probe scale is configured.
    peak_v = row['voltage_input_peak_v'] if physical_v is None else physical_v
    peak_i = row['physical_current_peak_a']
    return dict(sequence_number=row['record_index'], run_id=h['run_id'],
                configured_frequency_hz=h['frequency'], source=source,
                voltage={'peak_mv': peak_v * 1000, 'rms_mv': peak_v * 1000 / math.sqrt(2)},
                voltage_kind='ADC input' if physical_v is None else 'Physical voltage',
                current={'peak_ma': None if peak_i is None else peak_i * 1000,
                         'rms_ma': None if peak_i is None else peak_i * 1000 / math.sqrt(2),
                         # Current-channel ADC input, shown until a probe scale is configured.
                         'input_peak_mv': row['current_input_peak_v'] * 1000,
                         'input_rms_mv': row['current_input_rms_v'] * 1000},
                current_kind='ADC input' if peak_i is None else 'Physical current',
                current_input_rms_mv=row['current_input_rms_v'] * 1000,
                phase_difference_deg=(row['physical_phase_difference_deg']
                                      if row['physical_phase_difference_deg'] is not None
                                      else row['corrected_phase_difference_deg']),
                skew_corrected_phase_deg=row['corrected_phase_difference_deg'],
                sensor_phase_offset_deg=phase_offset,
                phase_calibrated=phase_offset is not None,
                voltage_calibrated=voltage_scale is not None,
                current_calibrated=current_v_per_a is not None,
                raw_phase_difference_deg=row['raw_phase_difference_deg'],
                # V x I and V x I x cos(phase). Calibrated: VA and W. Otherwise the
                # product of the two ADC RMS levels in mV x mV (relative only).
                power=power_summary(row),
                real_power_w=row['real_power_w'], flags=h['flags'],
                calibration_valid=bool(h['flags'] & 1), settling=bool(h['flags'] & 2))
