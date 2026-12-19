"""Calibrated sensor coefficients with dependency-free shape-preserving PCHIP.

CSV columns: frequency_hz,voltage_scale,current_v_per_a,phase_offset_deg
Phase offset is the FPGA's *skew-corrected* (V-I) minus physical (V-I).
Magnitude columns are interpolated in their own independently populated ranges.
The model never extrapolates outside a field's measured range.
"""
import bisect
import csv
import math
from pathlib import Path

FIELDS = ('voltage_scale', 'current_v_per_a', 'phase_offset_deg')


def _same_sign(a, b):
    return (a > 0 and b > 0) or (a < 0 and b < 0)


def _end_slope(h0, h1, d0, d1):
    value = ((2*h0 + h1)*d0 - h0*d1)/(h0 + h1)
    if not _same_sign(value, d0):
        return 0.0
    if not _same_sign(d0, d1) and abs(value) > 3*abs(d0):
        return 3*d0
    return value


def _derivatives(points):
    n = len(points)
    if n < 2:
        return [0.0]*n
    h = [points[j+1][0] - points[j][0] for j in range(n-1)]
    d = [(points[j+1][1] - points[j][1])/h[j] for j in range(n-1)]
    if n == 2:
        return [d[0], d[0]]
    slope = [0.0]*n
    slope[0] = _end_slope(h[0], h[1], d[0], d[1])
    slope[-1] = _end_slope(h[-1], h[-2], d[-1], d[-2])
    for j in range(1, n-1):
        if _same_sign(d[j-1], d[j]):
            w1, w2 = 2*h[j] + h[j-1], h[j] + 2*h[j-1]
            slope[j] = (w1+w2)/(w1/d[j-1] + w2/d[j])
    return slope


def _lookup(points, derivs, frequency):
    xs = [p[0] for p in points]
    i = bisect.bisect_left(xs, frequency)
    if i < len(points) and xs[i] == frequency:
        return points[i][1]
    if i == 0 or i == len(points):
        return None
    x0, y0 = points[i-1]
    x1, y1 = points[i]
    h = x1-x0
    t = (frequency-x0)/h
    t2, t3 = t*t, t*t*t
    return ((2*t3-3*t2+1)*y0 + (t3-2*t2+t)*h*derivs[i-1]
            + (-2*t3+3*t2)*y1 + (t3-t2)*h*derivs[i])


class FrequencyCalibration:
    interpolation = 'pchip'

    def __init__(self, points, source=None):
        self.source = str(source) if source is not None else None
        self.points = {field: [] for field in FIELDS}
        used = set()
        for frequency, values in sorted(points, key=lambda item: item[0]):
            if frequency in used:
                raise ValueError(f'duplicate frequency {frequency}')
            used.add(frequency)
            for field in FIELDS:
                if values.get(field) is not None:
                    self.points[field].append((frequency, values[field]))
        phase = self.points['phase_offset_deg']
        for j in range(1, len(phase)):
            prev = phase[j-1][1]
            f, y = phase[j]
            y += 360*math.floor((prev-y+180)/360)
            phase[j] = (f,y)
        self.slopes = {field: _derivatives(points) for field, points in self.points.items()}

    @classmethod
    def from_csv(cls, path):
        path = Path(path)
        with path.open(newline='', encoding='utf-8-sig') as fh:
            reader = csv.DictReader(fh)
            if not reader.fieldnames or 'frequency_hz' not in reader.fieldnames:
                raise ValueError('calibration CSV missing frequency_hz')
            unknown = set(reader.fieldnames)-set(('frequency_hz',)+FIELDS)
            if unknown:
                raise ValueError('unknown calibration field(s): ' + ', '.join(sorted(unknown)))
            points = []
            for line, row in enumerate(reader,2):
                freq = (row.get('frequency_hz') or '').strip()
                if not freq:
                    continue
                try:
                    fhz = float(freq)
                    if not math.isfinite(fhz) or not fhz.is_integer() or fhz <= 0:
                        raise ValueError()
                    freq = int(fhz)
                except ValueError:
                    raise ValueError(f'line {line}: invalid integer frequency_hz') from None
                values = {}
                for field in FIELDS:
                    value = (row.get(field) or '').strip()
                    if value:
                        try:
                            val = float(value)
                        except ValueError:
                            raise ValueError(f'line {line}: invalid {field}') from None
                        if not math.isfinite(val) or (field != 'phase_offset_deg' and val <= 0):
                            raise ValueError(f'line {line}: invalid {field}')
                        values[field] = val
                if values:
                    points.append((freq, values))
        if not points:
            raise ValueError('calibration CSV contains no measured values')
        return cls(points, path)

    def values_at(self, frequency):
        result = {}
        for field, points in self.points.items():
            value = None
            if points and points[0][0] <= frequency <= points[-1][0]:
                value = _lookup(points, self.slopes[field], frequency)
                if field == 'phase_offset_deg' and value is not None:
                    value = (value+180)%360-180
            result[field] = value
        return result

    def snapshot(self):
        return {field: [{'frequency_hz':f,'value':v} for f,v in values]
                for field, values in self.points.items()}


def resolve_calibration(frequency_hz, calibration=None, voltage_scale=None, current_v_per_a=None):
    vals = calibration.values_at(frequency_hz) if calibration else {}
    v = vals.get('voltage_scale')
    i = vals.get('current_v_per_a')
    return (v if v is not None else voltage_scale,
            i if i is not None else current_v_per_a,
            vals.get('phase_offset_deg'))
