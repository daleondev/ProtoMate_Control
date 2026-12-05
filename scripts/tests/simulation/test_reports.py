"""Exercise the operating console, persistent FileX media, and both controller log routes."""

import json
import os
import re
import select
import subprocess
import time
from contextlib import contextmanager
from datetime import UTC, datetime


@contextmanager
def console(simulator, media, wall_time_factor=1):
    with subprocess.Popen(
        [simulator, "--headless", "--media-dir", str(media)],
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


def test_reports_survive_restart_and_identify_the_source(simulator, tmp_path, wall_time_factor):
    with console(simulator, tmp_path, wall_time_factor) as command:
        assert command("reports level") == "error"
        assert "error:" in command("reports level invalid")
        assert "error:" in command("clock set 2027-02-29T10:00:00Z")
        assert "2028-02-29T10:00:" in command("clock set 2028-02-29T10:00:00Z")
        assert "2028-02-29T10:00:" in command("clock status")
        assert command("reports level info") == "info"

    with console(simulator, tmp_path, wall_time_factor) as command:
        assert command("reports level") == "info"
        assert str(datetime.now(UTC).year) in command("clock status")
        records = {}
        deadline = time.monotonic() + 18 * wall_time_factor
        while len(records) != 2:
            for entry in command("reports list").splitlines():
                match = re.match(r"^(\d+) (.+\.json) \d+ bytes$", entry)
                assert match, entry
                report = json.loads(command(f"reports show {match[1]}"))
                if report["message"] in ("UI-Controller started", "IO-Controller started"):
                    assert report["level"] == "info"
                    assert report["kind"] == "log"
                    assert report["build_id"]
                    assert report["line"] > 0 and report["function"]
                    assert report["file"].endswith("Application.cpp")
                    assert report["utc_ms"] > 0
                    records[report["core"]] = int(match[1])
            assert time.monotonic() < deadline, (records, command("reports status"))
            if len(records) != 2:
                time.sleep(0.1)
        assert set(records) == {"M4", "M7"}
        assert command("reports level off") == "off"

    with console(simulator, tmp_path, wall_time_factor) as command:
        assert command("reports level") == "off"
        for core, report_id in records.items():
            assert json.loads(command(f"reports show {report_id}"))["core"] == core
        assert "error:" in command("reports show 0")
