"""Drive the plain application console through its command prompt."""

import os
import re
import select
import subprocess
import time
from contextlib import contextmanager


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
