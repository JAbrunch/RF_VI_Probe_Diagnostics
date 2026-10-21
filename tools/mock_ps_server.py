#!/usr/bin/env python3
"""Laptop-only simulated PS HTTP API; not Zynq firmware."""

import argparse
import json
import math
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

CONFIGURED_HZ = 6_500_000
SEQUENCE = 0
STARTED = time.monotonic()
DUAL = False


class Handler(BaseHTTPRequestHandler):
    def _json(self, status, payload):
        body = json.dumps(payload).encode("utf-8")
        self.send_response(status)
        self.send_header("Content-Type", "application/json")
        self.send_header("Content-Length", str(len(body)))
        self.send_header("Cache-Control", "no-store")
        self.send_header("Access-Control-Allow-Origin", "*")
        self.send_header("Access-Control-Allow-Methods", "GET, POST, OPTIONS")
        self.send_header("Access-Control-Allow-Headers", "Content-Type")
        self.end_headers()
        self.wfile.write(body)

    def do_OPTIONS(self):
        self._json(200, {})

    def do_GET(self):
        global SEQUENCE
        if self.path == "/api/health":
            self._json(200, {"network": "ready", "service": "rf_vi_mock"})
            return
        if self.path != "/api/measurements":
            self._json(404, {"error": "unknown route"})
            return

        t = time.monotonic() - STARTED
        SEQUENCE += 1
        voltage_peak = 99.843 + math.sin(t * 1.2) * 1.0
        data = {
            "sequence_number": SEQUENCE,
            "configured_frequency_hz": CONFIGURED_HZ,
            "voltage": {
                "peak_mv": round(voltage_peak, 3),
                "rms_mv": round(voltage_peak / math.sqrt(2.0), 3),
            },
            "current": {"peak_ma": None, "rms_ma": None},
            "phase_difference_deg": None,
            "source": "simulation",
        }
        if DUAL:
            peak = 25.0 + math.sin(t * 0.6) * 0.4
            data["current"] = {
                "peak_ma": round(peak, 3),
                "rms_ma": round(peak / math.sqrt(2.0), 3),
            }
            data["phase_difference_deg"] = round(15.0 + math.sin(t * 0.5), 3)
        self._json(200, data)

    def do_POST(self):
        global CONFIGURED_HZ
        if self.path != "/api/frequency":
            self._json(404, {"error": "unknown route"})
            return
        try:
            length = int(self.headers.get("Content-Length", "0"))
            if not 0 < length <= 128:
                raise ValueError("invalid length")
            payload = json.loads(self.rfile.read(length))
            value = payload["frequency_hz"]
            if type(value) is not int or not 4_000_000 <= value <= 8_000_000:
                raise ValueError("frequency outside range")
        except (ValueError, KeyError, TypeError, json.JSONDecodeError):
            self._json(400, {"error": "frequency_hz must be an integer from 4000000 to 8000000"})
            return
        CONFIGURED_HZ = value
        self._json(200, {"applied": True, "configured_frequency_hz": CONFIGURED_HZ,
                         "source": "simulation"})


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--dual", action="store_true", help="Simulate both channels")
    parser.add_argument("--port", type=int, default=8765)
    args = parser.parse_args()
    DUAL = args.dual
    server = ThreadingHTTPServer(("127.0.0.1", args.port), Handler)
    print(f"Simulated PS API: http://127.0.0.1:{args.port}; dual={DUAL}")
    print("IMPORTANT: this is fake data, not live measurements")
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        pass
    finally:
        server.server_close()
