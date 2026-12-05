"""Black-box production controller/native simulator checks; no mock motor API."""

import csv
import itertools
import math
import os
import re
import selectors
import subprocess
import sys
import time


def test_motion_feedback_homing_fault_and_shutdown(simulator, tmp_path, spawn):
    trace_path = str(tmp_path / "signals.csv")
    process = spawn(
        [simulator, "--headless", "--demo-profile", "--trace", trace_path],
        stdin=subprocess.PIPE,
        stdout=subprocess.PIPE,
        stderr=subprocess.STDOUT,
        env={**os.environ, "SDL_VIDEODRIVER": "dummy"},
    )
    selector = selectors.DefaultSelector()
    selector.register(process.stdout, selectors.EVENT_READ)
    buffer = b""
    transcript = bytearray()

    def prompt(timeout=30):
        nonlocal buffer
        deadline = time.monotonic() + timeout
        while b"> " not in buffer:
            if time.monotonic() > deadline:
                raise AssertionError("controller response timed out")
            for key, _ in selector.select(0.1):
                chunk = os.read(key.fileobj.fileno(), 8192)
                if not chunk:
                    raise AssertionError(f"controller exited {process.poll()}")
                transcript.extend(chunk)
                buffer += chunk
        result, buffer = buffer.split(b"> ", 1)
        return result.decode(errors="replace")

    def command(value):
        process.stdin.write((value + "\n").encode())
        process.stdin.flush()
        result = prompt()
        if "error:" in result or "[panic]" in result:
            raise AssertionError(value + "\n" + result)
        return result

    def wait_for(value, expected, timeout=20):
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            output = command(value)
            if expected in output:
                return output
            time.sleep(0.15)
        raise AssertionError(f"{value}: expected {expected}\n{output}")

    def physical():
        text = command("sim status")
        rows = re.findall(
            r"m(\d) shaft=([-+\d.eE]+) deg; joint=([-+\d.eE]+) (?:rad|mm); TCP [XYZ]=([-+\d.eE]+)", text
        )
        assert len(rows) == 3, text
        return [(float(shaft), float(joint), float(tcp)) for _, shaft, joint, tcp in rows]

    try:
        prompt()
        # Exercise the report worker and its background ICC lane throughout motion.
        assert 'trace' in command('reports level trace')
        zero = physical()
        assert all(shaft == 0 and joint == 0 for shaft, joint, _ in zero), zero
        assert abs(zero[0][2] - 563.4) < 1e-6 and zero[1][2] == 0 and zero[2][2] == 28.9, zero
        command("motor driver init")
        assert "power=1" in command("sim status")
        command("motor enable")
        for axis, distance in [(1, 9), (2, 18), (3, -18)]:
            result = command(f"motor move m{axis} {distance} --speed 10")
            job = re.search(r"job (\d+)", result).group(1)
            wait_for(f"motor jobs {job}", "completed")
        state = command("sim status")
        for axis, position in [(1, 9), (2, 18), (3, -18)]:
            assert f"m{axis} shaft={position} deg" in state, state
        feedback = wait_for("motor status", "shaft encoder: position=9.0000")
        assert "shaft encoder: position=9.0000 deg" in feedback, feedback
        # Physical slip is visible through encoder feedback and native truth, not commanded coordinates.
        command("sim fault m1 slip 9")
        feedback = wait_for("motor status m1", "shaft encoder: position=18.0000")
        assert "m1: position=9.0000" in feedback and "shaft encoder: position=18.0000" in feedback, feedback
        command("sim fault m1 clear")
        # Geometry-generated NC contacts drive the production seek/release/latch state machine.
        for axis, seek, latch in [(1, 30, 3), (2, 30, 3), (3, 180, 30)]:
            result = command(f"motor home m{axis} --seek {seek} --latch {latch} --timeout 90")
            job = re.search(r"job (\d+)", result).group(1)
            wait_for(f"motor jobs {job}", "completed", 100)
            wait_for(f"motor status m{axis}", "referenced=yes")
            homed = physical()[axis - 1]
            # Final homing position is beyond the RELEASE threshold, not at
            # the contact datum. Axis 3's modeled lever has ~0.83 mm hysteresis.
            low, high = [(-106, -104), (-103, -101), (28.9, 29.1)][axis - 1]
            joint = homed[1] * 180 / math.pi if axis < 3 else homed[1]
            assert low < joint < high, (axis, homed)
            # IO assigns its configured 135-degree coordinate; mechanics must not teleport.
            assert abs(homed[0] - 135) > 100, (axis, homed)
            distance = 45 if axis < 3 else -360
            result = command(f"motor move m{axis} {distance} --speed 30")
            job = re.search(r"job (\d+)", result).group(1)
            wait_for(f"motor jobs {job}", "completed")
            moved = physical()[axis - 1]
            expected = distance / 5 * math.pi / 180 if axis < 3 else distance / 360 * 1.25
            assert math.isclose(moved[1] - homed[1], expected, abs_tol=3e-5), (axis, homed, moved)

        # Diagnostic alarm must reach the original driver/controller fault path.
        command("sim fault m2 alarm")
        wait_for("motor driver status", "Drivers: disabled")
        command("sim fault m2 clear")
        command("motor disable")
        command("motor driver init")
        command("motor enable")
        command("motor move m1 -90 --speed 1")
        time.sleep(0.15)
        command("motor stop")
        wait_for("motor jobs", "stopped")
        # Outside homing the same real cam is a hard limit, regardless of
        # motion family. It also inhibits another independently moving motor.
        limited = []
        for axis, distance, speed in [(1, -90, 30), (2, 90, 3)]:
            reply = command(f"motor move m{axis} {distance} --speed {speed}")
            limited.append(re.search(r"job (\d+)", reply).group(1))
        wait_for("motor driver status", "Drivers: disabled")
        for job in limited:
            end = time.monotonic() + 5
            while True:
                state = command(f"motor jobs {job}")
                if "faulted" in state or "stopped" in state:
                    break
                assert "completed" not in state and time.monotonic() < end, state
                time.sleep(0.1)
        assert "references=1" in command("sim status")
        assert command("motor status all").count("referenced=no") == 3
        # Simulate manually clearing the cam with power inhibited. Clearing and
        # reinitializing alone must not authorize motion without re-referencing.
        command("sim fault m1 slip 60")
        command("sim fault m1 clear")
        command("motor driver init")
        command("motor enable")
        reply = command("motor move m1 1 --speed 10")
        wait_for(f"motor jobs {re.search(r'job (\d+)', reply).group(1)}", "faulted")
        command("motor disable")
        report_stats = command('reports status')
        assert 'level=trace' in report_stats and 'failures=0' in report_stats, report_stats
        assert int(re.search(r'written=(\d+)', report_stats).group(1)) > 0, report_stats
        process.stdin.close()
        exit_code = process.wait(15)
        transcript.extend(process.stdout.read())
        assert exit_code == 0, f"simulator exit status {exit_code}"
        with open(trace_path) as capture:
            edges = list(csv.DictReader(capture))
        assert all(int(a["time_ns"]) <= int(b["time_ns"]) for a, b in itertools.pairwise(edges)), (
            "trace time order"
        )
        contacts = {}
        for port, pin in [('E', 4), ('E', 5), ('B', 2)]:
            contact = [e for e in edges if e['port'] == port and int(e['pin']) == pin]
            assert [e['level'] for e in contact][:4] == ['1', '0', '1', '0'], contact
            assert all(int(b['time_ns']) > int(a['time_ns']) for a, b in itertools.pairwise(contact)), contact
            contacts[(port, pin)] = contact
        # A reference IRQ must let the homing worker stop the seek before time
        # advances again, not merely mark it runnable behind periodic work.
        for reference, step_pin, direction in [
            (('E', 4), 0, ('J', 8)),
            (('E', 5), 2, ('D', 13)),
            (('B', 2), 3, ('H', 13)),
        ]:
            for press in contacts[reference][:4:2]:
                pressed = int(press['time_ns'])
                reverse = next(
                    int(e['time_ns'])
                    for e in edges
                    if (e['port'], int(e['pin'])) == direction
                    and e['level'] == ('0' if step_pin == 3 else '1')
                    and int(e['time_ns']) >= pressed
                )
                overshoot = [
                    e
                    for e in edges
                    if e['port'] == 'A'
                    and int(e['pin']) == step_pin
                    and e['level'] == '1'
                    and pressed < int(e['time_ns']) < reverse
                ]
                assert not overshoot, (reference, press, overshoot[:5])
        first_home = int(contacts[('E', 4)][0]['time_ns'])
        # The operating envelope keeps M2 at 1/16 and selects 1/8 on M3.
        for pin, count in [(2, 160), (3, 80)]:
            signal = [
                edge
                for edge in edges
                if edge["port"] == "A" and int(edge["pin"]) == pin and int(edge['time_ns']) < first_home
            ]
            assert len(signal) == count * 2, (pin, len(signal))
            for rising, falling in zip(signal[::2], signal[1::2]):
                assert rising["level"] == "1" and falling["level"] == "0"
                assert int(falling["time_ns"]) - int(rising["time_ns"]) >= 2500
        assert not any("panic" in line.lower() for line in transcript.decode(errors="replace").splitlines())
    except BaseException:
        sys.stderr.write(transcript.decode(errors="replace"))
        raise
    finally:
        selector.close()
