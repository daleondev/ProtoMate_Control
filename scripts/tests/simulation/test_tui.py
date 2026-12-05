"""Compare the two interactive entry points on real terminals with an echoing serial peer."""

import os
import re
import select
import shutil
import subprocess
import sys
import tempfile
import time
import tty
from functools import partial
from pathlib import Path

import pytest

SERIAL_TUI = Path(__file__).resolve().parents[2] / "serial_tui.py"


def wait_for(read, accept, timeout=8):
    deadline = time.monotonic() + timeout
    while True:
        value = read()
        if accept(value):
            return value
        assert time.monotonic() < deadline, value
        time.sleep(0.04)


class Terminals:
    def __init__(self, socket):
        self.tmux = ["tmux", "-u", "-f", "/dev/null", "-S", str(socket)]
        self.env = {**os.environ, "LC_ALL": "C.UTF-8", "SDL_VIDEODRIVER": "dummy"}
        self.env.pop("SIMPLCITY_CLI_PLAIN", None)
        self.env.pop("TMUX", None)

    def run(self, *args):
        return subprocess.check_output([*self.tmux, *args], env=self.env, text=True, timeout=5)

    def start(self, name, *command):
        self.run("new-session", "-d", "-x", "72", "-y", "12", "-s", name, *command)
        self.run("set-option", "-w", "-t", name, "remain-on-exit", "on")

    def send(self, *keys, panes=("sim", "serial")):
        for pane in panes:
            self.run("send-keys", "-t", pane, *keys)

    def wheel(self, pane, button):
        # A terminal only delivers wheel reports when the application enables mouse tracking.
        modes = self.run("display-message", "-t", pane, "-p", "#{mouse_any_flag} #{mouse_sgr_flag}").split()
        assert modes[0] == "1", f"{pane} did not enable mouse tracking"
        if modes[1] == "1":
            report = f"\x1b[<{button};6;4M".encode()
        else:
            report = b"\x1b[M" + bytes((32 + button, 32 + 6, 32 + 4))
        self.send("-H", *(f"{byte:02x}" for byte in report), panes=(pane,))

    def screen(self, pane, *, colors=False):
        return self.run("capture-pane", "-ep" if colors else "-p", "-t", pane).splitlines()

    def cursor(self, pane):
        return self.run("display-message", "-p", "-t", pane, "#{cursor_x} #{cursor_y}").strip()

    def compare(self):
        def capture():
            return tuple((self.screen(p, colors=True), self.cursor(p)) for p in ("sim", "serial"))

        wait_for(capture, lambda pair: pair[0] == pair[1])

    def wait_exit(self, pane):
        status = wait_for(
            lambda: self.run("display-message", "-t", pane, "-p", "#{pane_dead}:#{pane_dead_status}").strip(),
            lambda value: re.fullmatch(r"1:\d+", value),
            20,
        )
        assert status == "1:0"

    def close(self):
        subprocess.run([*self.tmux, "kill-server"], capture_output=True, timeout=5, check=False)


def receive(fd, line):
    """The default transport sends exactly one CRLF-terminated, edit-complete line."""
    data = b""
    expected = line.encode() + b"\r\n"
    while len(data) < len(expected):
        assert select.select([fd], [], [], 5)[0], (expected, data)
        data += os.read(fd, 4096)
    assert data == expected


def answer(fd, command, response):
    """Fragment the command echo as USB packets can."""
    receive(fd, command)
    expected = command.encode()
    os.write(fd, expected[:3])
    time.sleep(0.06)
    os.write(fd, expected[3:] + b"\r")
    time.sleep(0.06)
    os.write(fd, b"\n" + response.encode() + b"\r\n> ")


def verify_private_network_setup(terminals, fd):
    """The firmware reads setup responses privately. Exercise the real editor through both prompts."""
    send = partial(terminals.send, panes=("serial",))
    screen = partial(terminals.screen, "serial")
    send("-l", "network setup")
    send("Enter")
    receive(fd, "network setup")
    os.write(fd, b"network setup\r\nSSID: ")
    wait_for(screen, lambda rows: "SSID:" in rows)
    send("-l", "test-network")
    send("Enter")
    receive(fd, "test-network")
    os.write(fd, b"\r\nWPA2 password (hidden): ")
    wait_for(screen, lambda rows: "WPA2 password (hidden):" in rows)
    send("-l", "test-passphrase")
    os.write(fd, b"[IO] [12:34:56.123] Info: still connected\r\n")
    rows = wait_for(screen, lambda rows: any("still connected" in row for row in rows))
    assert all("test-passphrase" not in row for row in rows)
    assert terminals.cursor("serial") == "2 11"
    send("Enter")
    receive(fd, "test-passphrase")
    os.write(fd, b"\r\nConnection requested; successful credentials will be saved locally.\r\n> ")
    rows = wait_for(screen, lambda rows: any("Connection requested" in row for row in rows))
    assert all("test-passphrase" not in row and "test-network" not in row for row in rows)
    send("Up")
    wait_for(screen, lambda rows: rows[-1] == "> network setup")
    send("C-u")


@pytest.mark.skipif(shutil.which("tmux") is None, reason="interactive screen capture requires tmux")
def test_serial_and_simulator_tui(simulator, tmp_path, wall_time_factor):
    pytest.importorskip("serial")
    # Keep the Unix socket path below the platform length limit even when CTest runs deep in a build tree.
    with tempfile.TemporaryDirectory(prefix="pm-tui-") as directory:
        terminals = Terminals(Path(directory) / "tmux.sock")
        master, slave = os.openpty()
        try:
            tty.setraw(slave)
            terminals.start("sim", simulator, "--headless", "--media-dir", str(tmp_path))
            terminals.start("serial", sys.executable, str(SERIAL_TUI), os.ttyname(slave))
            for pane in ("sim", "serial"):
                wait_for(
                    partial(terminals.screen, pane), lambda rows: "PgUp" in rows[-2], 40 * wall_time_factor
                )

            for command, expected in (("pwd", "/flash"), ("ls -1", "robot.toml")):
                terminals.send("-l", command, panes=("sim",))
                terminals.send("Enter", panes=("sim",))
                wait_for(partial(terminals.screen, "sim"), lambda rows, expected=expected: expected in rows)

            # Fill the screen with a common transcript so target-specific boot logs cannot affect comparison.
            for number in range(12):
                result = f"parity-{number}"
                command = f"echo {result}"
                terminals.send("-l", command)
                if number == 0:
                    terminals.send("-H", "0d", "0a")
                else:
                    terminals.send("Enter")
                answer(master, command, result)
                for pane in ("sim", "serial"):
                    wait_for(partial(terminals.screen, pane), lambda rows, result=result: result in rows)
            terminals.compare()

            terminals.send("-l", "echo worlX")
            terminals.send("Left", "Delete")
            terminals.send("-l", "d")
            terminals.send("C-a")
            for pane in ("sim", "serial"):
                wait_for(partial(terminals.cursor, pane), lambda pos: pos == "2 11")
            terminals.send("C-e", "Enter")
            answer(master, "echo world", "world")
            for pane in ("sim", "serial"):
                rows = wait_for(partial(terminals.screen, pane), lambda lines: "world" in lines)
                assert rows.count("> echo world") == rows.count("world") == 1
            terminals.send("-l", "draft 界")
            terminals.send("Left")
            for pane in ("serial", "sim"):
                screen = partial(terminals.screen, pane)
                live = wait_for(screen, lambda rows: rows[-1] == "> draft 界")
                cursor = wait_for(partial(terminals.cursor, pane), lambda pos: pos == "8 11")
                terminals.wheel(pane, 64)  # Up, three transcript rows.
                scrolled = wait_for(screen, lambda rows: "viewing history" in rows[-2])
                assert scrolled[3:-2] == live[:-5]
                assert scrolled[-1] == live[-1] and terminals.cursor(pane) == cursor
                terminals.wheel(pane, 65)  # Down to the original viewport.
                wait_for(screen, lambda rows, live=live: rows == live)
                assert terminals.cursor(pane) == cursor
            terminals.send("Up")
            for pane in ("sim", "serial"):
                wait_for(partial(terminals.screen, pane), lambda rows: rows[-1] == "> echo world")
            terminals.send("Down")
            for pane in ("sim", "serial"):
                wait_for(partial(terminals.screen, pane), lambda rows: rows[-1] == "> draft 界")
            terminals.compare()

            terminals.send("PageUp")
            for pane in ("sim", "serial"):
                wait_for(partial(terminals.screen, pane), lambda rows: "viewing history" in rows[-2])
            terminals.compare()
            terminals.send("PageDown")
            for pane in ("sim", "serial"):
                wait_for(partial(terminals.screen, pane), lambda lines: "PgUp/PgDn scroll" in lines[-2])
            for pane in ("sim", "serial"):
                terminals.run("resize-window", "-t", pane, "-x", "20", "-y", "2")
                wait_for(partial(terminals.screen, pane), lambda lines: lines[0] == "terminal too small")
            terminals.compare()
            for columns, rows in ((35, 7), (72, 12)):
                for pane in ("sim", "serial"):
                    terminals.run("resize-window", "-t", pane, "-x", str(columns), "-y", str(rows))
                    wait_for(
                        partial(terminals.screen, pane),
                        lambda lines, rows=rows: len(lines) == rows and lines[-1] == "> draft 界",
                    )
                terminals.compare()

            # The board's input limit counts UTF-8 bytes. Reject an oversized command before transmission.
            terminals.send("C-u")
            terminals.send("-l", "echo " + "界" * 1363 + "end")
            for pane in ("sim", "serial"):
                wait_for(partial(terminals.screen, pane), lambda rows: rows[-1].endswith("end"))
            terminals.compare()
            terminals.send("Enter")
            for pane in ("sim", "serial"):
                wait_for(
                    partial(terminals.screen, pane),
                    lambda rows: "error: command line exceeds 4096 bytes" in rows,
                )
            terminals.compare()
            assert not select.select([master], [], [], 0.1)[0], "oversized command reached the board"

            # A device log arriving mid-edit must preserve the input and cursor.
            terminals.send("-l", "draft 界", panes=("serial",))
            wait_for(lambda: terminals.screen("serial"), lambda rows: rows[-1] == "> draft 界")
            cursor = terminals.cursor("serial")
            os.write(master, b"[UI] [12:34:56.123] Info: asynchronous message\r\n")
            lines = wait_for(
                lambda: terminals.screen("serial"),
                lambda rows: any("asynchronous message" in row for row in rows),
            )
            assert lines[-1] == "> draft 界" and terminals.cursor("serial") == cursor
            terminals.send("C-u", panes=("serial",))
            terminals.send("-l", "repeat-me", panes=("serial",))
            terminals.send("Enter", panes=("serial",))
            answer(master, "repeat-me", "repeat-me")
            lines = wait_for(lambda: terminals.screen("serial"), lambda rows: "repeat-me" in rows)
            assert lines.count("> repeat-me") == lines.count("repeat-me") == 1
            assert not select.select([master], [], [], 0.1)[0], "unexpected second serial transmission"
            verify_private_network_setup(terminals, master)

            terminals.send("C-d")
            for pane in ("sim", "serial"):
                terminals.wait_exit(pane)
            terminals.start("reopened", sys.executable, str(SERIAL_TUI), os.ttyname(slave))
            wait_for(lambda: terminals.screen("reopened"), lambda lines: "PgUp" in lines[-2])
            terminals.send("-l", "unfinished", panes=("reopened",))
            terminals.send("C-c", panes=("reopened",))
            terminals.wait_exit("reopened")
            assert not select.select([master], [], [], 0.1)[0], "closing a TUI sent a command to the board"
        finally:
            terminals.close()
            os.close(slave)
            os.close(master)
