"""Make project tooling importable when pytest is invoked from a build directory."""

import os
import subprocess
import sys
import time
from pathlib import Path

import pytest

sys.path.insert(0, str(Path(__file__).resolve().parents[3]))


@pytest.fixture(scope="module")
def application(tmp_path_factory):
    directory = tmp_path_factory.mktemp("opcua-coexistence")
    log_path = directory / "application.log"
    binary = Path(os.environ.get("PROTOMATE_APPLICATION", "build/debug-linux/Application")).resolve()
    with log_path.open("w") as log:
        process = subprocess.Popen(
            [str(binary), "--headless", "--demo-profile", "--media-dir", str(directory / "media")],
            stdin=subprocess.PIPE,
            stdout=log,
            stderr=subprocess.STDOUT,
            env={**os.environ, "SDL_VIDEODRIVER": "dummy"},
        )
        try:
            deadline = time.monotonic() + 15
            while "opcua running=1" not in log_path.read_text():
                assert process.poll() is None, log_path.read_text()
                assert time.monotonic() < deadline, log_path.read_text()
                process.stdin.write(b"opcua status\n")
                process.stdin.flush()
                time.sleep(0.25)
            yield process, log_path
        finally:
            if process.poll() is None:
                process.stdin.close()
                try:
                    process.wait(timeout=10)
                except subprocess.TimeoutExpired:
                    process.kill()
                    process.wait()
                    pytest.fail("Application shutdown hung: " + log_path.read_text())
        assert process.returncode == 0, log_path.read_text()
