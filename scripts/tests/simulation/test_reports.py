"""Exercise the operating console, persistent FileX media, and both controller log routes."""

import json
import os
import re
import select
import subprocess
import time
from contextlib import contextmanager
from datetime import UTC, datetime
from pathlib import Path


@contextmanager
def console(simulator, media, wall_time_factor=1, *, demo=False):
    with subprocess.Popen(
        [simulator, "--headless", "--media-dir", str(media), *(["--demo-profile"] if demo else [])],
        stdin=subprocess.PIPE,
        stdout=subprocess.PIPE,
        env={**os.environ, "SDL_VIDEODRIVER": "dummy", "SIMPLCITY_CLI_PLAIN": "1"},
    ) as app:
        buffered = bytearray()

        def read_prompt():
            deadline = time.monotonic() + 20 * wall_time_factor
            # Source function signatures in JSON can contain a template's closing "> ".
            while (prompt := re.search(rb"^> ", buffered, re.MULTILINE)) is None:
                timeout = max(0, deadline - time.monotonic())
                assert select.select([app.stdout], [], [], timeout)[0], bytes(buffered)
                chunk = os.read(app.stdout.fileno(), 8192)
                assert chunk, (app.poll(), buffered)
                buffered.extend(chunk)
            line = buffered[: prompt.start()].decode()
            del buffered[: prompt.end()]
            return line

        def command(line):
            app.stdin.write((line + "\n").encode())
            app.stdin.flush()
            return read_prompt().strip()

        try:
            read_prompt()
            yield command
        finally:
            app.stdin.close()
            try:
                assert app.wait(timeout=10 * wall_time_factor) == 0
            except subprocess.TimeoutExpired:
                app.kill()
                raise


def archived_reports(command, wall_time_factor, inspected):
    deadline = time.monotonic() + 18 * wall_time_factor
    while time.monotonic() < deadline:
        for entry in command("reports list").splitlines():
            match = re.fullmatch(r"(\d+) .+\.json \d+ bytes", entry)
            assert match, entry
            report_id = int(match[1])
            if report_id not in inspected:
                inspected.add(report_id)
                yield report_id, json.loads(command(f"reports show {report_id}"))
        time.sleep(0.1)
    raise AssertionError((inspected, command("reports status")))


def test_reports_survive_restart_and_identify_the_source(simulator, tmp_path, wall_time_factor):
    with console(simulator, tmp_path, wall_time_factor) as command:
        assert command("reports level") == "error"
        assert "error:" in command("reports level invalid")
        assert "error:" in command("clock set 2027-02-29T10:00:00Z")
        assert "2028-02-29T10:00:" in command("clock set 2028-02-29T10:00:00Z")
        assert "2028-02-29T10:00:" in command("clock status")
        assert command("reports level info") == "info"

    with console(simulator, tmp_path, wall_time_factor, demo=True) as command:
        assert command("reports level") == "info"
        assert str(datetime.now(UTC).year) in command("clock status")
        expected = {
            "IO-Controller started": ("M4", "src/io/app/Application.cpp"),
            "UI-Controller started": ("M7", "src/ui/app/Application.cpp"),
        }
        records = {}
        inspected = set()
        for report_id, report in archived_reports(command, wall_time_factor, inspected):
            if report["message"] not in expected:
                continue
            core, source = expected[report["message"]]
            assert report["core"] == core
            assert report["file"].endswith(source)
            assert report["level"] == "info"
            assert report["kind"] == "log" and report["build_id"]
            assert report["line"] > 0 and report["function"]
            assert report["utc_ms"] > 0
            records[core] = report_id
            if len(records) == len(expected):
                break

        io_stack = command("stack io")
        ui_stack = command("stack ui")
        assert "Io.diagnosticThread" in io_stack and "Ui.cliThread" not in io_stack
        assert "Ui.cliThread" in ui_stack and "Io.diagnosticThread" not in ui_stack
        profile = command("profile status all")
        assert "IO profile" in profile and "UI profile" in profile

        # Start a new boot with its own four-write flash burst. Startup and driver
        # initialization must finish at Error before collecting the homing trace.
        assert command("reports level error") == "error"

    with console(simulator, tmp_path, wall_time_factor) as command:
        assert "2028-02-29T" in command("clock set 2028-02-29T10:00:00Z")
        assert "Drivers initialized" in command("motor driver init")
        assert "All drivers enabled" in command("motor enable")
        assert command("reports level debug") == "debug"

        # M7 persists the cutoff locally. M4 receives it on its diagnostic worker
        # through ICC, with a one-second device-time refresh if a receipt was lost.
        def device_seconds():
            return float(re.search(r"time=([\d.]+) s", command("sim status"))[1])

        cutoff_deadline = device_seconds() + 2
        wall_deadline = time.monotonic() + 15 * wall_time_factor
        while device_seconds() < cutoff_deadline:
            assert time.monotonic() < wall_deadline, "device clock stalled during cutoff propagation"
            time.sleep(0.1)
        assert "Submitted motor job" in command("motor home m1 --seek 5 --latch 1 --timeout 30")
        for _, report in archived_reports(command, wall_time_factor, inspected):
            if report["message"].startswith("Motor 1 reference: seeking first contact "):
                assert (report["core"], report["level"]) == ("M4", "debug")
                assert report["file"].endswith("src/io/motion/StepperMotorCommands.cpp")
                assert "StepperMotor::performReference(" in report["function"]
                assert report["context"] == "Homing Thread"
                assert datetime.fromtimestamp(report["utc_ms"] / 1000, UTC).year == 2028
                break
        assert "Motion stopped" in command("motor stop m1")
        assert "drivers disabled" in command("motor disable")
        assert command("reports level off") == "off"

    with console(simulator, tmp_path, wall_time_factor) as command:
        assert command("reports level") == "off"
        for core, report_id in records.items():
            assert json.loads(command(f"reports show {report_id}"))["core"] == core
        assert "error:" in command("reports show 0")


def test_commissioning_and_operator_profile_survive_restart(
    simulator, launcher, storage_probe, tmp_path, wall_time_factor
):
    profiles = Path(__file__).resolve().parents[3] / "docs" / "robot" / "profiles"

    def profile(action="profile-read"):
        result = subprocess.run(
            [launcher, storage_probe, str(tmp_path), action],
            capture_output=True,
            text=True,
            check=True,
            timeout=30 * wall_time_factor,
        )
        return result.stdout.strip()

    def boot(*, demo=False):
        with console(simulator, tmp_path, wall_time_factor, demo=demo) as command:
            assert command("reports level") == "error"

    boot()
    assert profile() == (profiles / "commissioning-template.toml").read_text().strip()
    boot(demo=True)
    assert profile() == (profiles / "simulator.toml").read_text().strip()
    boot()
    assert profile() == (profiles / "simulator.toml").read_text().strip()
    profile("profile-edit")
    boot(demo=True)
    assert profile() == "installer-draft"
