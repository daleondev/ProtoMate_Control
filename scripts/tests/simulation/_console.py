"""Drive the plain application console through its command prompt."""

import os
import re
import select
import subprocess
import time
from contextlib import contextmanager


def read_prompt(app, buffered, timeout, record=None):
    deadline = time.monotonic() + timeout
    # A template signature or an echoed redirection can contain "> " within a line.
    while (prompt := re.search(rb"^> ", buffered, re.MULTILINE)) is None:
        remaining = deadline - time.monotonic()
        assert remaining > 0 and select.select([app.stdout], [], [], remaining)[0], bytes(buffered)
        chunk = os.read(app.stdout.fileno(), 16384)
        assert chunk, (app.poll(), bytes(buffered))
        buffered.extend(chunk)
        if record is not None:
            record(chunk)
    line = buffered[: prompt.start()].decode(errors="replace")
    del buffered[: prompt.end()]
    return line


@contextmanager
def console(simulator, media=None, wall_time_factor=1, *, demo=False, cwd=None):
    arguments = [simulator, "--headless"]
    if media is not None:
        arguments.extend(("--media-dir", str(media)))
    if demo:
        arguments.append("--demo-profile")
    with subprocess.Popen(
        arguments,
        cwd=cwd,
        stdin=subprocess.PIPE,
        stdout=subprocess.PIPE,
        env={**os.environ, "SDL_VIDEODRIVER": "dummy", "SIMPLCITY_CLI_PLAIN": "1"},
    ) as app:
        buffered = bytearray()

        def command(line):
            app.stdin.write((line + "\n").encode())
            app.stdin.flush()
            return read_prompt(app, buffered, 20 * wall_time_factor).strip()

        try:
            read_prompt(app, buffered, 20 * wall_time_factor)
            yield command
        finally:
            app.stdin.close()
            try:
                assert app.wait(timeout=10 * wall_time_factor) == 0
            except subprocess.TimeoutExpired:
                app.kill()
                raise
