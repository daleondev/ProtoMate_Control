#!/usr/bin/env python3
"""Capture one application-level coordinated move, using the electrical fixture.

Motor power must be disconnected. D0/1/2 are STEP; D3 is inactive-high ENABLE.
The fixture's 5:1, 5:1, 1.25 mm configuration makes the requested displacement
exactly 400 pulses on all axes. Equal progress must produce coincident edges.
"""

import argparse
import glob
import gzip
import hashlib
import json
import math
import re
import signal
import subprocess
import threading
import time
from pathlib import Path

import numpy as np
import serial
from console import Console, require_successful_motion

RATE = 24_000_000


class Waveform:
    def __init__(self):
        self.samples = 0
        self.previous = None
        self.initial = None
        self.rises = [[], [], []]
        self.falls = [[], [], []]
        self.enable_low = 0

    def consume(self, data):
        values = np.frombuffer(data, dtype=np.uint8)
        if not len(values):
            return
        if self.previous is None:
            self.previous = self.initial = int(values[0])
        change = np.empty_like(values)
        change[0] = values[0] ^ self.previous
        np.bitwise_xor(values[1:], values[:-1], out=change[1:])
        for axis in range(3):
            edges = np.flatnonzero(change & (1 << axis))
            high = (values[edges] & (1 << axis)) != 0
            self.rises[axis].extend((edges[high] + self.samples).tolist())
            self.falls[axis].extend((edges[~high] + self.samples).tolist())
        self.enable_low += int(np.count_nonzero((values & 8) == 0))
        self.previous = int(values[-1])
        self.samples += len(values)

    def result(self, pulses=400, synchronized=True):
        counts = [pulses] * 3 if isinstance(pulses, int) else list(pulses)
        if len(counts) != 3:
            raise ValueError("Expected one pulse count per axis")
        failures = []
        axes = []
        if self.initial is None or self.initial & 7 or self.previous & 7:
            failures.append("STEP did not start/end LOW")
        if self.enable_low:
            failures.append(f"ENABLE active in {self.enable_low} samples")
        for axis in range(3):
            rises, falls = np.array(self.rises[axis]), np.array(self.falls[axis])
            row = {"axis": axis + 1, "rises": len(rises), "falls": len(falls)}
            if len(rises) != counts[axis] or len(falls) != counts[axis]:
                failures.append(f"M{axis + 1}: expected {counts[axis]} complete pulses")
            if len(rises) == len(falls) and len(rises):
                widths = falls - rises
                row.update(high_min_samples=int(widths.min()), high_max_samples=int(widths.max()))
                if np.any(widths < 119) or np.any(widths > 122):
                    failures.append(f"M{axis + 1}: requested 5 us pulse width mismatch")
                if len(rises) > 1:
                    row['low_min_samples'] = int((rises[1:] - falls[:-1]).min())
                    if row['low_min_samples'] < 60:
                        failures.append(f"M{axis + 1}: driver low time below 2.5 us")
            axes.append(row)
        if synchronized and len(set(counts)) == 1 and all(len(r) == counts[0] for r in self.rises):
            spread = int(np.ptp(np.array(self.rises), axis=0).max()) if counts[0] else 0
            if spread > 2:
                failures.append("equal-progress axes are not synchronized")
        else:
            spread = None
        return {
            "passed": not failures,
            "failures": failures,
            "sample_rate": RATE,
            "samples": self.samples,
            "axes": axes,
            "enable_low_samples": self.enable_low,
            "maximum_rising_edge_spread_samples": spread,
        }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output', required=True, type=Path)
    parser.add_argument(
        '--stop-after', type=float, help='Request robot stop this many seconds after observing Running'
    )
    parser.add_argument(
        '--cartesian',
        choices=('x+', 'x-', 'y+', 'y-', 'z+', 'z-'),
        help='One continuous Cartesian jog, timed for 2 s unless --stop-after is set',
    )
    parser.add_argument('--raw', action='store_true', help='Capture three independent raw motor commands')
    parser.add_argument(
        '--raw-degrees',
        type=int,
        choices=(2, 90),
        default=2,
        help='Raw shaft displacement; 90 degrees exercises full initial DMA buffers',
    )
    parser.add_argument(
        '--raw-axis',
        choices=('all', 'm1', 'm2', 'm3'),
        default='all',
        help='Select an isolated raw startup or concurrent raw axes',
    )
    parser.add_argument(
        '--overlap',
        action='store_true',
        help='Capture continuous shoulder jog alongside an independent elbow move',
    )
    args = parser.parse_args()
    if args.cartesian and (args.raw or args.overlap):
        parser.error('--cartesian is a separate test')
    if args.overlap and (args.raw or args.stop_after is not None):
        parser.error('--overlap is a separate test')
    if args.raw and args.stop_after is not None:
        parser.error('--raw and --stop-after are separate tests')
    if args.raw_degrees != 2 and not args.raw:
        parser.error('--raw-degrees requires --raw')
    if args.raw_axis != 'all' and not args.raw:
        parser.error('--raw-axis requires --raw')
    if args.stop_after is not None and (not math.isfinite(args.stop_after) or args.stop_after < 0):
        parser.error('--stop-after must be finite and nonnegative')
    args.output.mkdir(parents=True, exist_ok=False)
    devices = glob.glob('/dev/serial/by-id/usb-STMicroelectronics_STM32_Virtual_ComPort_*')
    if len(devices) != 1:
        raise RuntimeError("Expected one GIGA serial device")
    waveform = Waveform()
    digest = hashlib.sha256()
    started = threading.Event()
    errors = []
    expected_pulses = ([18, 18, 9] if args.raw_degrees == 2 else [800, 800, 400]) if args.raw else 400
    raw_axes = (1, 2, 3) if args.raw_axis == 'all' else (int(args.raw_axis[1]),)
    if args.raw:
        expected_pulses = [count if i in raw_axes else 0 for i, count in enumerate(expected_pulses, 1)]
    with (
        serial.Serial(devices[0], 115200, timeout=0.05, exclusive=True) as port,
        (args.output / 'console.log').open('w') as log,
        (args.output / 'sigrok.log').open('w') as capture_log,
    ):
        port.reset_input_buffer()
        cli = Console(port, log)
        cli.synchronize()
        try:
            cli.command('motion disable')
            cli.command('motion init')
            cli.command('motion enable')
            if not args.raw:
                require_successful_motion(cli.wait(cli.submit('robot home'), timeout=35))
                if args.cartesian:
                    require_successful_motion(cli.wait(cli.submit('robot move joints -10 -10 -1 --speed .5')))
        except Exception as error:
            try:
                cli.command('motion disable')
            finally:
                (args.output / 'result.json').write_text(
                    json.dumps(
                        {
                            "passed": False,
                            "failures": [f'Setup: {type(error).__name__}: {error}'],
                            "captured": False,
                        },
                        indent=2,
                    )
                    + '\n'
                )
            raise
        process = subprocess.Popen(
            [
                'sigrok-cli',
                '--driver',
                'fx2lafw',
                '--config',
                f'samplerate={RATE}',
                '--channels',
                'D0,D1,D2,D3,D4,D5,D6,D7',
                '--continuous',
                '--output-format',
                'binary',
            ],
            stdin=subprocess.PIPE,
            stdout=subprocess.PIPE,
            stderr=capture_log,
        )

        def drain():
            try:
                with gzip.open(args.output / 'logic.bin.gz', 'wb', compresslevel=1) as archive:
                    while data := process.stdout.read(1 << 20):
                        archive.write(data)
                        digest.update(data)
                        waveform.consume(data)
                        started.set()
            except Exception as error:  # noqa: BLE001 - forward all worker failures to the capture owner
                errors.append(str(error))
                process.terminate()
                started.set()

        worker = threading.Thread(target=drain)
        worker.start()
        try:
            if not started.wait(10) or errors:
                raise RuntimeError(f"Capture failed to start: {errors}")
            before = cli.command('motor status all')
            submitted = time.monotonic()
            if args.cartesian:
                mode = '--continuous' if args.stop_after is not None else '--duration 2'
                job = cli.submit(f'robot jog {args.cartesian} --speed .25 {mode}')
            elif args.overlap:
                job = cli.submit('axis jog shoulder -.2 --continuous')
                cli.wait(job, 'running')
                other = cli.submit('axis move elbow -1')
                require_successful_motion(cli.wait(other))
                cli.command('axis stop shoulder')
            elif args.raw:
                jobs = [cli.submit(f'motor move m{i} -{args.raw_degrees} --speed 10') for i in raw_axes]
                job = jobs[0]
            else:
                job = cli.submit('robot move joints -9 -9 -.3125 --speed 1')
            acknowledged = time.monotonic() - submitted
            if args.stop_after is not None:
                cli.wait(job, 'running')
                time.sleep(args.stop_after)
                stop_submitted = time.monotonic()
                cli.command('robot stop')
            result = cli.wait(
                job,
                'stopped' if args.cartesian or args.overlap or args.stop_after is not None else 'completed',
            )
            if args.raw:
                for other in jobs[1:]:
                    require_successful_motion(cli.wait(other))
            terminal_received = time.monotonic()
            after = cli.command('motor status all')
            time.sleep(0.3)
            if args.overlap:
                state = cli.command('state')
                if 'ICC: Connected (None)' not in state or 'Combined: Ready' not in state:
                    raise RuntimeError('Overlap lost controller health: ' + state)
                cli.command('motion status')
                log.flush()
                counts = re.search(
                    rf'Execution job {job} ended:.*?pulses=(\d+),(\d+),(\d+)',
                    (args.output / 'console.log').read_text(),
                )
                if not counts or int(counts[1]) == 0 or int(counts[2]) or int(counts[3]):
                    raise RuntimeError('Missing shoulder-only terminal pulse accounting')
                # -1 elbow degree, 5:1 transmission, 1.8-degree/16 motor step.
                expected_pulses = [int(counts[1]), 44, 0]
            if args.cartesian:
                cli.command('motion status')
                log.flush()
                counts = re.search(
                    rf'Execution job {job} ended:.*?pulses=(\d+),(\d+),(\d+)',
                    (args.output / 'console.log').read_text(),
                )
                if not counts:
                    raise RuntimeError('Missing terminal pulse accounting')
                expected_pulses = list(map(int, counts.groups()))
                if not any(expected_pulses):
                    raise RuntimeError('Cartesian jog emitted no pulses')
                before_angles = list(map(float, re.findall(r'm\d: position=([-+\d.eE]+)', before)))
                after_angles = list(map(float, re.findall(r'm\d: position=([-+\d.eE]+)', after)))
                if len(before_angles) != 3 or len(after_angles) != 3:
                    raise RuntimeError('Missing position accounting')
                observed = [
                    round(abs(b - a) / step)
                    for a, b, step in zip(before_angles, after_angles, (0.1125, 0.1125, 0.225), strict=True)
                ]
                if observed != expected_pulses:
                    raise RuntimeError('Position disagrees with pulse counts')
            elif args.stop_after is not None:
                cli.command('motion status')  # Drain queued terminal diagnostics.
                log.flush()
                counts = re.search(
                    rf'Execution job {job} ended:.*?pulses=(\d+),(\d+),(\d+)',
                    (args.output / 'console.log').read_text(),
                )
                if not counts or len(set(counts.groups())) != 1:
                    raise RuntimeError('Missing or unequal independent firmware pulse counts')
                expected_pulses = int(counts[1])
                if expected_pulses > 400:
                    raise RuntimeError('Stopping branch exceeded the admitted path')
            (args.output / 'application.json').write_text(
                json.dumps(
                    {
                        "job": job,
                        "submission_ack_seconds": acknowledged,
                        "result": result,
                        "before": before,
                        "after": after,
                        "stop_after_seconds": args.stop_after,
                        "stop_to_terminal_seconds": terminal_received - stop_submitted
                        if args.stop_after is not None
                        else None,
                        "expected_pulses": expected_pulses,
                    },
                    indent=2,
                )
            )
            require_successful_motion(result)
        except Exception as error:  # noqa: BLE001 - preserve partial capture evidence and always disable
            errors.append(f"Application: {type(error).__name__}: {error}")
        finally:
            # Also stop the application if motion or capture verification fails.
            try:
                cli.command('motion disable')
            except (RuntimeError, TimeoutError, serial.SerialException) as error:
                errors.append(f"Disable was not confirmed: {error}")
            if process.poll() is None:
                process.send_signal(signal.SIGINT)
            process.wait(timeout=15)
            worker.join(timeout=10)
        if worker.is_alive():
            errors.append("Capture drain did not finish")
        if process.returncode not in (0, -signal.SIGINT):
            errors.append(f"Analyzer exit={process.returncode}")
        result = waveform.result(
            expected_pulses, synchronized=not (args.raw or args.overlap or args.cartesian)
        )
        result['expected_pulses'] = expected_pulses
        result['failures'].extend(errors)
        result['passed'] = not result['failures']
        result['sha256_raw'] = digest.hexdigest()
        (args.output / 'result.json').write_text(json.dumps(result, indent=2) + '\n')
        print(json.dumps(result, indent=2))
        if not result['passed']:
            raise SystemExit(1)


if __name__ == '__main__':
    main()
