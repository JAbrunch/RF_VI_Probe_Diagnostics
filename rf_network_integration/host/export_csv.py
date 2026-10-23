"""Stream all complete recorded records to CSV, without loading the capture into RAM."""
import argparse
import csv
import math
import sys
from protocol import HEADER, CSV_FIELDS, Continuity, parse_header, decode_record

def rows(path, voltage_scale=None, current_v_per_a=None, limit=None):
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
            for i in range(h['count']):
                yield decode_record(payload[i * 24:(i + 1) * 24], h, i,
                                    voltage_scale, current_v_per_a)

def export(path, output, voltage_scale=None, current_v_per_a=None, limit=None):
    writer = csv.DictWriter(output, fieldnames=CSV_FIELDS)
    writer.writeheader()
    count = 0
    for row in rows(path, voltage_scale, current_v_per_a, limit):
        writer.writerow(row)
        count += 1
    return count

def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('capture')
    p.add_argument('output')
    p.add_argument('--voltage-scale', type=float)
    p.add_argument('--current-v-per-a', type=float)
    a = p.parse_args()
    for value in (a.voltage_scale, a.current_v_per_a):
        if value is not None and (not math.isfinite(value) or value <= 0):
            p.error('sensor conversion factors must be finite positive numbers')
    # Exclusive creation protects existing exports from accidental overwrite.
    with open(a.output, 'x', newline='') as out:
        count = export(a.capture, out, a.voltage_scale, a.current_v_per_a)
    print(f'Exported {count} records; inspect the capture manifest for run completeness.')

if __name__ == '__main__':
    main()
