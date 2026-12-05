"""The installed artifact must run without its build tree or a sibling controller."""

import hashlib
import os
import selectors
import shutil
import subprocess
import time
from pathlib import Path


def test_self_contained_embedded_cores(simulator, m4, m7, tmp_path, spawn, wall_time_factor):
    executable = tmp_path / "Application"
    shutil.copy2(simulator, executable)
    environment = {key: value for key, value in os.environ.items() if not key.startswith("PROTOMATE_")}
    environment["SDL_VIDEODRIVER"] = "dummy"
    # Exercise complete shutdown with the native workers sharing one heap arena.
    environment["MALLOC_ARENA_MAX"] = "1"
    process = spawn(
        [str(executable), "--headless"],
        cwd=tmp_path,
        env=environment,
        stdin=subprocess.PIPE,
        stdout=subprocess.PIPE,
        stderr=subprocess.STDOUT,
    )
    events = selectors.DefaultSelector()
    events.register(process.stdout, selectors.EVENT_READ)
    output = bytearray()
    try:
        process.stdin.write(b"sim status\n")
        process.stdin.flush()
        deadline = time.monotonic() + 30 * wall_time_factor
        while b"m3 shaft=" not in output:
            assert time.monotonic() < deadline, output.decode(errors="replace")
            for key, _ in events.select(0.1):
                block = os.read(key.fileobj.fileno(), 8192)
                assert block, output.decode(errors="replace")
                output.extend(block)
        children = Path(f"/proc/{process.pid}/task/{process.pid}/children").read_text().split()
        assert len(children) == 2, children
        # Both controller ELFs are sealed memfds owned by this launch.
        by_name = {os.readlink(f"/proc/{pid}/exe").split(" (deleted)")[0]: pid for pid in children}
        for role, expected in (("m4", m4), ("m7", m7)):
            executable_name = f"/memfd:Application-{role}"
            assert executable_name in by_name, by_name
            with (
                open(expected, "rb") as source,
                open(f"/proc/{by_name[executable_name]}/exe", "rb") as embedded,
            ):
                assert (
                    hashlib.file_digest(source, "sha256").digest()
                    == hashlib.file_digest(embedded, "sha256").digest()
                ), f"embedded {role} ELF bytes differ from the linked image"
        assert Path(f"/proc/{process.pid}/exe").resolve() == executable
        assert sorted(path.name for path in tmp_path.iterdir()) == ["Application"], (
            "executable extracted files"
        )
        process.stdin.close()
        status = process.wait(15 * wall_time_factor)
        output.extend(process.stdout.read())
        assert status == 0, (status, output.decode(errors="replace"))
        assert all(not Path(f"/proc/{pid}").exists() for pid in children), "orphaned controller"
    finally:
        events.close()
