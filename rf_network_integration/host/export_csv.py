"""Stream all complete recorded records to CSV, without loading the capture into RAM."""
import argparse
import csv
import math
import sys
from protocol import HEADER, CSV_FIELDS, Continuity, parse_header, decode_record

GUI_CSV_FIELDS = [
    "run_id",
    "time_s",
    "record_index",
    "configured_frequency_hz",
    "settling",
    "voltage_kind",
    "voltage_peak_mv",
    "voltage_rms_mv",
    "current_input_peak_mv",
    "current_input_rms_mv",
    "current_peak_ma",
    "current_rms_ma",
    "phase_difference_deg",
    "skew_corrected_phase_deg",
    "sensor_phase_offset_deg",
    "phase_calibrated",
    "voltage_scale_applied",
    "current_v_per_a_applied",
    "power_factor",
    "apparent_power_va",
    "real_power_w",
    "reactive_power_var",
]

def gui_csv_row(row):
    if row["physical_voltage_peak_v"] is None:
        voltage_kind = "ADC input"
        voltage_peak = row["voltage_input_peak_v"]
        voltage_rms = row["voltage_input_rms_v"]
    else:
        voltage_kind = "Physical voltage"
        voltage_peak = row["physical_voltage_peak_v"]
        voltage_rms = row["physical_voltage_rms_v"]

    current_peak = row["physical_current_peak_a"]
    current_rms = row["physical_current_rms_a"]

    return {
        "run_id": row["run_id"],
        # Nominal time from the start of this run (record_index / sample rate).
        "time_s": row["nominal_time_s"],
        "record_index": row["record_index"],
        "configured_frequency_hz": row["configured_frequency_hz"],
        # 1 for the first blocks after Start, while the signal chain settles.
        "settling": 1 if row["flags"] & 2 else 0,
        "voltage_kind": voltage_kind,
        "voltage_peak_mv": voltage_peak * 1000,
        "voltage_rms_mv": voltage_rms * 1000,
        "current_input_peak_mv": row["current_input_peak_v"] * 1000,
        "current_input_rms_mv": row["current_input_rms_v"] * 1000,
        "current_peak_ma": None if current_peak is None else current_peak * 1000,
        "current_rms_ma": None if current_rms is None else current_rms * 1000,
        "phase_difference_deg": (row["physical_phase_difference_deg"]
                                 if row["physical_phase_difference_deg"] is not None
                                 else row["corrected_phase_difference_deg"]),
        "skew_corrected_phase_deg": row["corrected_phase_difference_deg"],
        "sensor_phase_offset_deg": row["sensor_phase_offset_deg"],
        "phase_calibrated": int(row["sensor_phase_offset_deg"] is not None),
        "voltage_scale_applied": row["voltage_scale_applied"],
        "current_v_per_a_applied": row["current_v_per_a_applied"],
        # cos(phase); apparent (V x I) and real (V x I x cos phase) power are
        # filled only when both probe calibrations are given.
        "power_factor": row["power_factor"],
        "apparent_power_va": row["apparent_power_va"],
        "real_power_w": row["real_power_w"],
        "reactive_power_var": row["reactive_power_var"],
    }

def rows(path, voltage_scale=None, current_v_per_a=None, limit=None, calibration=None):
    continuity = Continuity()
    with open(path, 'rb') as f:
        while limit is None or f.tell() < limit:
            raw = f.read(HEADER.size)
            if not raw:
                return
            if len(raw) != HEADER.size:
                raise ValueError('truncated final header: recording is incomplete')
            h = parse_header(raw)
            payload = f.read(h['length'])
            if len(payload) != h['length']:
                raise ValueError('truncated final payload: recording is incomplete')
            continuity.check(h)
            from calibration import resolve_calibration
            v_scale, i_scale, phase_offset = resolve_calibration(
                h['frequency'], calibration, voltage_scale, current_v_per_a)
            for i in range(h['count']):
                yield decode_record(payload[i * 24:(i + 1) * 24], h, i,
                                    v_scale, i_scale, phase_offset)

def export(path, output, voltage_scale=None, current_v_per_a=None, limit=None, calibration=None):
    writer = csv.DictWriter(output, fieldnames=GUI_CSV_FIELDS)
    writer.writeheader()
    count = 0
    for row in rows(path, voltage_scale, current_v_per_a, limit, calibration):
        writer.writerow(gui_csv_row(row))
        count += 1
    return count

def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('capture')
    p.add_argument('output')
    p.add_argument('--voltage-scale', type=float)
    p.add_argument('--current-v-per-a', type=float)
    p.add_argument('--calibration-csv')
    a = p.parse_args()
    for value in (a.voltage_scale, a.current_v_per_a):
        if value is not None and (not math.isfinite(value) or value <= 0):
            p.error('sensor conversion factors must be finite positive numbers')
    from calibration import FrequencyCalibration
    try:
        calibration = FrequencyCalibration.from_csv(a.calibration_csv) if a.calibration_csv else None
    except (OSError, ValueError) as exc:
        p.error('calibration CSV: ' + str(exc))
    # Exclusive creation protects existing exports from accidental overwrite.
    with open(a.output, 'x', newline='') as out:
        count = export(a.capture, out, a.voltage_scale, a.current_v_per_a,
                       calibration=calibration)
    print(f'Exported {count} records; inspect the capture manifest for run completeness.')

if __name__ == '__main__':
    main()
