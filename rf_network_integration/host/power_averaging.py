"""Host-only rolling complex power averaging from calibrated CORDIC phasors.

P+jQ = mean(Vrms*Irms*exp(j*(phiV-phiI))). The reported uncertainty
is a sensitivity bound under user ASSUMPTIONS; not validated accuracy.
"""
from collections import deque
import math
from protocol import decode_record


class RunningMoments:
    """Stable, one-pass mean and population variance (M2 / N)."""

    def __init__(self):
        self.count = 0
        self.mean = 0.0
        self.m2 = 0.0

    def add(self, x):
        self.count += 1
        delta = x - self.mean
        self.mean += delta / self.count
        self.m2 += delta * (x - self.mean)

    def result(self):
        if not self.count:
            return None
        variance = max(0.0, self.m2 / self.count)
        return {'mean': self.mean, 'variance': variance, 'std_dev': math.sqrt(variance)}


class ThreeSecondStatistics:
    """Nonoverlapping 3-second acquisition-time summaries of calibrated records.

    Voltage/current use per-record RMS phasor magnitudes, P uses each record's
    Vrms * Irms * cos(phase), and phase differences are wrapped to the first
    phase in each window before calculating the variance in square degrees.
    The most recent *completed* summary remains available while the next
    window collects samples. Settling records are excluded by the caller.
    """

    def __init__(self, window_seconds=3.0):
        self.window_seconds = window_seconds
        self.reset()

    def reset(self):
        self.completed = None
        self._clear_window()

    def _clear_window(self):
        self.start_t = None
        self.phase_origin = None
        self.voltage = RunningMoments()
        self.current = RunningMoments()
        self.phase = RunningMoments()
        self.real_power = RunningMoments()

    def add(self, t, voltage_rms, current_rms, phase_deg, real_w):
        if self.start_t is not None and t - self.start_t >= self.window_seconds:
            if self.voltage.count >= 2:
                phase_result = self.phase.result()
                phase_result['mean'] = ((self.phase_origin + phase_result['mean'] + 180) % 360) - 180
                self.completed = {
                    'window_seconds': self.window_seconds,
                    'sample_count': self.voltage.count,
                    'end_time_s': t,
                    'voltage_rms_v': self.voltage.result(),
                    'current_rms_a': self.current.result(),
                    'phase_deg': phase_result,
                    'real_power_w': self.real_power.result(),
                }
            self._clear_window()
        if self.start_t is None:
            self.start_t = t
            self.phase_origin = phase_deg
        wrapped_relative_phase = ((phase_deg - self.phase_origin + 180) % 360) - 180
        self.voltage.add(voltage_rms)
        self.current.add(current_rms)
        self.phase.add(wrapped_relative_phase)
        self.real_power.add(real_w)


class PowerAverager:
    def __init__(self, window_seconds=1.0, voltage_error_pct=2.0,
                 current_error_pct=2.0, phase_error_deg=1.0):
        if not math.isfinite(window_seconds) or not 0.05 <= window_seconds <= 10:
            raise ValueError('power window must be 0.05 to 10 seconds')
        for v in (voltage_error_pct, current_error_pct, phase_error_deg):
            if not math.isfinite(v) or v < 0:
                raise ValueError('uncertainty assumptions must be finite and nonnegative')
        if voltage_error_pct >= 100 or current_error_pct >= 100 or phase_error_deg > 90:
            raise ValueError('uncertainty assumptions out of range')
        self.window_seconds = window_seconds
        self.voltage_error_pct = voltage_error_pct
        self.current_error_pct = current_error_pct
        self.phase_error_deg = phase_error_deg
        self.statistics = ThreeSecondStatistics()
        self.reset()

    def reset(self):
        self.key = None
        self.samples = deque()
        self.sums = [0.0]*4  # real W, reactive var, V_rms squared, I_rms squared
        self.statistics.reset()

    def add_frame(self, payload, h, vscale, isense, phase_offset):
        key = (h['run_id'], h['frequency'], h['rate'])
        if self.key != key:
            self.reset()
            self.key = key
        if vscale is None or isense is None:
            return None
        # Bound Python work at high FPGA record rates, evenly subsampling the
        # processed phasors. The firmware's complete raw data is still recorded.
        stride = max(1, math.ceil(h['rate']/5000))
        if not (h['flags'] & 2):
            for k in range(h['count']):
                n = h['first'] + k
                if n % stride:
                    continue
                row = decode_record(payload[k*24:(k+1)*24], h, k, vscale, isense, phase_offset)
                v = row['physical_voltage_rms_v']
                i = row['physical_current_rms_a']
                phase = (row['physical_phase_difference_deg'] if phase_offset is not None
                         else row['corrected_phase_difference_deg'])
                vi = v*i
                t = n/h['rate']
                values = (vi*math.cos(math.radians(phase)),
                          vi*math.sin(math.radians(phase)), v*v, i*i)
                for idx, val in enumerate(values):
                    self.sums[idx] += val
                self.samples.append((t, values))
                self.statistics.add(t, v, i, phase, values[0])
        now = (h['first']+h['count']-1)/h['rate']
        while self.samples and now - self.samples[0][0] > self.window_seconds:
            _, old = self.samples.popleft()
            for j, value in enumerate(old):
                self.sums[j] -= value
        count = len(self.samples)
        if not count:
            return None
        p, q = self.sums[0]/count, self.sums[1]/count
        apparent = math.sqrt(max(0.0, self.sums[2]/count)*max(0.0, self.sums[3]/count))
        pf = max(-1, min(1, p/apparent)) if apparent > 0 else None
        # The phase-only worst-case error of rotating a complex power phasor
        # by a fixed unknown bias +/-delta is bounded by this expression.
        delta = math.radians(self.phase_error_deg)
        phase_bound = abs(p)*(1-math.cos(delta)) + abs(q)*math.sin(delta)
        gain_hi = (1+self.voltage_error_pct/100)*(1+self.current_error_pct/100)
        gain_lo = (1-self.voltage_error_pct/100)*(1-self.current_error_pct/100)
        magnitude_bound = abs(p)*max(gain_hi-1, 1-gain_lo)
        bound = magnitude_bound + gain_hi*phase_bound
        phase_ok = phase_offset is not None
        pct = 100*bound/abs(p) if phase_ok and abs(p)>1e-12 else None
        return dict(calibrated=True, averaged=True, averaged_records=count,
                    window_seconds=self.window_seconds, real=p, reactive=q,
                    apparent=apparent, power_factor=pf,
                    averaged_phase_deg=math.degrees(math.atan2(q,p)) if abs(p)+abs(q)>1e-12 else None,
                    real_unit='W', reactive_unit='var', apparent_unit='VA',
                    phase_calibrated=phase_ok, low_power_factor=pf is not None and abs(pf)<.2,
                    real_error_bound_w=bound if phase_ok else None,
                    real_error_bound_pct=pct,
                    assumed_phase_error_deg=self.phase_error_deg,
                    assumed_voltage_error_pct=self.voltage_error_pct,
                    assumed_current_error_pct=self.current_error_pct,
                    assumption_not_validated=True)
