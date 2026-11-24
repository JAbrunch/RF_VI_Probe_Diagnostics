"""Start the simulated board and browser GUI in one process."""
import argparse
import errno
import os
import threading
from pathlib import Path

import bridge
from simulator import Simulator, listen


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--port', default=8765, type=int, help='local GUI port')
    parser.add_argument('--voltage-scale', type=float, default=None)
    parser.add_argument('--current-v-per-a', type=float, default=None)
    parser.add_argument('--no-browser', action='store_true', help='only print the GUI URL')
    args = parser.parse_args()

    # Keep capture files in the integration directory regardless of the launch directory.
    os.chdir(Path(__file__).resolve().parents[1])
    # The OS assigns private loopback ports for this simulator/bridge pair.
    with listen(0) as control, listen(0) as data:
        sim = Simulator(argparse.Namespace(fragment=True))
        threading.Thread(target=sim.control, args=(control,), daemon=True).start()
        threading.Thread(target=sim.data, args=(data,), daemon=True).start()
        options = ['--board', '127.0.0.1', '--source', 'simulation',
                   '--control-port', str(control.getsockname()[1]),
                   '--data-port', str(data.getsockname()[1]), '--port', str(args.port)]
        if args.voltage_scale is not None:
            options.extend(['--voltage-scale', str(args.voltage_scale)])
        if args.current_v_per_a is not None:
            options.extend(['--current-v-per-a', str(args.current_v_per_a)])
        if not args.no_browser:
            options.append('--open-browser')
        try:
            bridge.main(options)
        except OSError as exc:
            if exc.errno != errno.EADDRINUSE:
                raise
            parser.exit(1, f'GUI port {args.port} is in use. Stop the earlier bridge '
                           'or run this launcher with another --port.\n')


if __name__ == '__main__':
    main()
