import ctypes
import os
import re
import selectors
import signal
import subprocess
import termios
import time
from pathlib import Path

import pytest


@pytest.fixture
def subreaper():
    libc = ctypes.CDLL(None, use_errno=True)
    previous = ctypes.c_int()
    assert libc.prctl(37, ctypes.byref(previous), 0, 0, 0) == 0
    assert libc.prctl(36, 1, 0, 0, 0) == 0, "PR_SET_CHILD_SUBREAPER failed"
    yield
    assert libc.prctl(36, previous.value, 0, 0, 0) == 0


def live_cores(parent):
    children = {}
    for task in Path(f"/proc/{parent}/task").glob("*/children"):
        for pid in task.read_text().split():
            try:
                executable = Path(f"/proc/{pid}/cmdline").read_bytes().split(b"\0")[0]
            except FileNotFoundError:
                continue
            if executable in (b"Application/m4", b"Application/m7"):
                children[executable.split(b"/")[-1].decode()] = int(pid)
    return children


class Console:
    def __init__(self, process):
        self.process = process
        self.selector = selectors.DefaultSelector()
        self.selector.register(process.stdout, selectors.EVENT_READ)
        self.pending = bytearray()

    def prompt(self, timeout=30):
        deadline = time.monotonic() + timeout
        while (match := re.search(rb"^> ", self.pending, re.MULTILINE)) is None:
            assert time.monotonic() < deadline, self.pending.decode(errors="replace")
            for key, _ in self.selector.select(0.1):
                block = os.read(key.fileobj.fileno(), 8192)
                assert block, (self.process.poll(), self.pending.decode(errors="replace"))
                self.pending.extend(block)
        result = self.pending[: match.start()].decode(errors="replace")
        del self.pending[: match.end()]
        return result.strip()

    def command(self, value):
        self.process.stdin.write((value + "\n").encode())
        self.process.stdin.flush()
        return self.prompt()

    def ready(self):
        deadline = time.monotonic() + 15
        while True:
            state = self.command("state")
            if "Combined: Ready" in state and "ICC: Connected" in state:
                return
            assert time.monotonic() < deadline, state
            time.sleep(0.05)


def start_board(simulator, spawn, *options, pass_fds=()):
    process = spawn(
        [simulator, "--headless", *options],
        stdin=subprocess.PIPE,
        stdout=subprocess.PIPE,
        stderr=subprocess.STDOUT,
        pass_fds=pass_fds,
        env={**os.environ, "SDL_VIDEODRIVER": "dummy", "SIMPLCITY_CLI_PLAIN": "1"},
    )
    console = Console(process)
    console.prompt()
    console.ready()
    children = live_cores(process.pid)
    assert set(children) == {"m4", "m7"}, children
    return process, console, children


@pytest.mark.parametrize(
    "failure", ["m4-kill", "m4-stall", "m7-kill", "m7-stall", "simulator-stop", "simulator-kill"]
)
def test_process_failure_reaps_both_cores(simulator, spawn, subreaper, tmp_path, failure):
    active_move = failure in ("m4-kill", "m7-kill")
    trace = tmp_path / "signals.csv"
    process, console, children = start_board(
        simulator, spawn, *(["--trace", str(trace)] if active_move else [])
    )
    try:
        if failure == "simulator-stop":
            process.terminate()
        elif failure == "simulator-kill":
            process.kill()
        else:
            role, mode = failure.split("-")
            if active_move:
                assert "Drivers initialized" in console.command("motor driver init")
                assert "All drivers enabled" in console.command("motor enable")
                assert "Submitted motor job" in console.command("motor move m1 -900 --speed 5")
                deadline = time.monotonic() + 20
                while True:
                    state = console.command("sim status")
                    if float(re.search(r"m1 shaft=([-+\d.eE]+)", state)[1]) != 0:
                        break
                    assert time.monotonic() < deadline, state
                    time.sleep(0.05)
                kill_time = float(re.search(r"time=([\d.]+)", state)[1])
            os.kill(children[role], signal.SIGKILL if mode == "kill" else signal.SIGSTOP)
            if role == "m4":
                deadline = time.monotonic() + 15
                while "ICC: Failed" not in (state := console.command("state")):
                    assert time.monotonic() < deadline, state
                    time.sleep(0.05)
                assert "Combined: Fault" in state
                assert "enable=0" in console.command("sim status")
                process.stdin.close()
        result = process.wait(18)
        output = console.pending + process.stdout.read()
        if active_move:
            assert result == 128 + signal.SIGKILL, (result, output)
            # M4 death withdraws STEP immediately. On M7 death the live M4 expires
            # its motion lease and stops STEP while the supervisor keeps its clock running.
            edges = [row for row in trace.read_text().splitlines() if ",A,0," in row]
            assert edges and edges[-1].endswith(",0"), edges[-2:]
            last_edge = int(edges[-1].split(",", 1)[0]) / 1e9
            assert last_edge < kill_time + 1.5, (kill_time, edges[-2:])
        if failure in ("m4-stall", "m7-stall"):
            assert result == 1, (result, output)
        for child in children.values():
            if failure == "simulator-kill":
                deadline = time.monotonic() + 3
                while True:
                    reaped, status = os.waitpid(child, os.WNOHANG)
                    if reaped:
                        assert os.WIFSIGNALED(status) and os.WTERMSIG(status) == signal.SIGKILL, status
                        break
                    assert time.monotonic() < deadline, "core survived parent death"
                    time.sleep(0.01)
            assert not Path(f"/proc/{child}").exists(), "controller was left alive"
    finally:
        if process.poll() is None:
            process.kill()
            process.wait()
        for child in children.values():
            if Path(f"/proc/{child}").exists():
                os.kill(child, signal.SIGKILL)
                try:
                    os.waitpid(child, 0)
                except ChildProcessError:
                    pass
        console.selector.close()


def test_explicit_reset_restarts_both_cores_and_preserves_media_and_rtc(simulator, spawn, tmp_path):
    trace = tmp_path / "reset-trace.csv"
    sentinel = tmp_path / "parent-only"
    with sentinel.open("wb") as parent_only:
        process, console, first = start_board(
            simulator, spawn, "--trace", str(trace), pass_fds=(parent_only.fileno(),)
        )

    def mapping_for(cores):
        mappings = set()
        for pid in cores.values():
            directory = Path(f"/proc/{pid}/fd")
            descriptors = {entry: os.readlink(entry) for entry in directory.iterdir()}
            assert str(trace) not in descriptors.values() and str(sentinel) not in descriptors.values()
            assert list(descriptors.values()).count("anon_inode:[eventfd]") == 5
            shared = [
                entry for entry, name in descriptors.items() if name.startswith("/memfd:protomate-simulation")
            ]
            assert len(shared) == 1
            mappings.add(shared[0].stat().st_ino)
        assert len(mappings) == 1
        return mappings.pop()

    try:
        original_mapping = mapping_for(first)
        assert "not supported" in console.command("reset io")
        assert "2028-02-29" in console.command("clock set 2028-02-29T10:00:00Z")
        assert console.command("reports level off") == "off"
        assert "Simulator change acknowledged" in console.command("sim fault m1 slip 12.5")
        assert "m1 shaft=12.5 deg" in console.command("sim status")
        assert "Resetting both controllers" in console.command("reset all")
        console.ready()
        second = live_cores(process.pid)
        assert set(second) == set(first) and set(second.values()).isdisjoint(first.values())
        assert mapping_for(second) != original_mapping
        assert all(not Path(f"/proc/{pid}").exists() for pid in first.values())
        assert console.command("reports level") == "off"
        assert "m1 shaft=12.5 deg" in console.command("sim status")
        assert "2028-02-29" in console.command("clock status")
        assert "enable=0" in console.command("sim status")
        process.stdin.close()
        assert process.wait(10) == 0
    finally:
        console.selector.close()


def test_killed_m7_restores_terminal(simulator, spawn):
    master, slave = os.openpty()
    try:
        termios.tcsetwinsize(slave, (24, 80))
        baseline = termios.tcgetattr(slave)
        env = {**os.environ, "TERM": "xterm-256color", "SDL_VIDEODRIVER": "dummy"}
        env.pop("SIMPLCITY_CLI_PLAIN", None)
        process = spawn([simulator, "--headless"], stdin=slave, stdout=slave, stderr=slave, env=env)
        deadline = time.monotonic() + 30
        while termios.tcgetattr(slave)[3] & termios.ICANON:
            assert process.poll() is None and time.monotonic() < deadline, "M7 did not enter curses"
            time.sleep(0.03)
        children = live_cores(process.pid)
        os.kill(children["m7"], signal.SIGKILL)
        assert process.wait(18) == 128 + signal.SIGKILL
        assert termios.tcgetattr(slave) == baseline
    finally:
        os.close(slave)
        os.close(master)
