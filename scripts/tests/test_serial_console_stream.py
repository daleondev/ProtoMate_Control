"""Exercise the hardware line protocol and its connection-scoped write queue."""

import queue
import sys
import threading
from pathlib import Path

import pytest

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from serial_console_stream import SerialConsoleStream
from serial_tui import SerialConfig, SerialWorker


@pytest.fixture
def transcript():
    lines = []
    return SerialConsoleStream(lambda channel, text: lines.append((channel, text))), lines


def test_wire_echo_is_rendered_once_with_fragmented_prompt_and_input(transcript):
    stream, lines = transcript
    stream.feed(">")
    stream.submitted("echo status")
    for char in " echo status\r\nstatus\r\n> ":
        stream.feed(char)
    assert lines == [("command", "> echo status"), ("command", "status")]


def test_reset_after_an_idle_prompt_adds_no_command_row(transcript):
    stream, lines = transcript
    stream.feed("> ")
    stream.feed("\r\n> ")
    assert lines == []
    assert stream.partial_output is None


def test_late_attach_and_queued_identical_output(transcript):
    stream, lines = transcript
    stream.submitted("first")
    stream.submitted("second")
    stream.feed("first\nsecond\n> second\nsecond\n> literal output\n\n> ")
    assert lines == [
        ("command", "> first"),
        ("command", "second"),
        ("command", "> second"),
        ("command", "second"),
        ("command", "> literal output"),
        ("command", ""),
    ]


def test_empty_submissions_and_async_logs_during_a_wire_echo(transcript):
    stream, lines = transcript
    io_log = "[IO] [00:01:02.345] Info: online"
    ui_log = "[UI] [12:34:56] Warn: event"
    stream.submitted("")
    stream.feed(f"> \n> {io_log}\n")
    stream.submitted("state")
    stream.feed(f"st{ui_log}\nate\nready\n> [hal][panic] message\n")
    assert lines == [
        ("log", io_log),
        ("log", ui_log),
        ("command", "> state"),
        ("command", "ready"),
        ("hal", "[hal][panic] message"),
    ]


def test_local_echo_keeps_legitimate_identical_output(transcript):
    stream, lines = transcript
    stream.feed("> ")
    stream.submitted("state", local_echo=True)
    stream.feed("state\r\n> ")
    assert lines == [("command", "> state"), ("command", "state")]


def test_reset_drops_partial_echo_and_pending_commands(transcript):
    stream, lines = transcript
    stream.submitted("old")
    stream.feed("> ol")
    stream.reset()
    stream.submitted("new")
    stream.feed("new\nmessage\n> ")
    assert lines == [("command", "> new"), ("command", "message")]


def test_unterminated_command_output_is_visible_before_the_next_command(transcript):
    stream, lines = transcript
    stream.submitted("echo -n one")
    stream.feed("echo -n one\none> ")
    assert stream.partial_output == ("command", "one")
    stream.submitted("echo -n two")
    stream.feed("echo -n two\ntwo> ")
    stream.submitted("help")
    stream.feed("help\nhelp output\n> ")
    assert stream.partial_output is None
    assert lines == [
        ("command", "> echo -n one"),
        ("command", "one"),
        ("command", "> echo -n two"),
        ("command", "two"),
        ("command", "> help"),
        ("command", "help output"),
    ]


def test_ambiguous_prompt_and_log_prefixes_in_command_output_survive_verbatim(transcript):
    stream, lines = transcript
    stream.submitted("cat file")
    stream.submitted("second")
    stream.feed("cat file\nvalue> second\n[IO] literal text\n> second\nresult\n> ")
    assert lines == [
        ("command", "> cat file"),
        ("command", "value> second"),
        ("command", "[IO] literal text"),
        ("command", "> second"),
        ("command", "result"),
    ]


def test_unrecognized_diagnostic_at_idle_prompt_keeps_following_echo_detectable(transcript):
    stream, lines = transcript
    stream.submitted("first")
    stream.feed("first\n> [INFO] unexpected diagnostic\n")
    stream.submitted("again")
    stream.feed("again\nagain\n> ")
    assert lines[-2:] == [("command", "> again"), ("command", "again")]


def test_private_replies_are_never_transcribed_or_mistaken_for_commands(transcript):
    stream, lines = transcript
    stream.submitted("network setup")
    stream.feed("> network setup\r\nSS")
    stream.feed("ID: ")
    assert stream.private_input and not stream.hidden_input
    assert stream.partial_output == ("command", "SSID: ")
    stream.submitted("example-wifi", local_echo=True)
    assert stream.hidden_input
    stream.feed("\r\nWPA2 password (hidden): ")
    stream.feed("[IO] [00:00:00] Warn: busy\r\n")
    assert stream.private_input and stream.hidden_input
    assert stream.partial_output == ("command", "WPA2 password (hidden): ")
    stream.submitted("fake-password")
    stream.feed("\r\nConnection requested.\r\n> ")
    assert not stream.private_input and not stream.hidden_input
    stream.submitted("pwd")
    stream.feed("pwd\r\n/flash\r\n> ")
    assert lines == [
        ("command", "> network setup"),
        ("command", "SSID: "),
        ("log", "[IO] [00:00:00] Warn: busy"),
        ("command", "WPA2 password (hidden): "),
        ("command", "Connection requested."),
        ("command", "> pwd"),
        ("command", "/flash"),
    ]


def test_private_prompt_timeout_and_disconnect(transcript):
    stream, _ = transcript
    stream.feed("WPA2 password (hidden): ")
    stream.feed("\r\nerror: invalid credentials\r\n> ")
    assert not stream.hidden_input
    stream.submitted("network setup")
    stream.feed("network setup\r\n")
    stream.feed("WPA2 password (hidden): ")
    assert stream.hidden_input
    stream.reset()
    assert not stream.private_input


@pytest.mark.parametrize("local_echo", [False, True])
def test_pasted_credentials_are_private_before_any_firmware_reply(transcript, local_echo):
    stream, lines = transcript
    stream.submitted("network setup", local_echo)
    assert stream.private_input
    stream.submitted("example-wifi", local_echo)
    assert stream.hidden_input
    stream.submitted("sample-password", local_echo)
    if not local_echo:
        stream.feed("> network setup\r\n")
    stream.feed("SSID: ")
    assert stream.hidden_input
    stream.feed("\r\nWPA2 password (hidden): \r\nerror: invalid credentials\r\n> ")
    assert not stream.private_input
    assert lines == [
        ("command", "> network setup"),
        ("command", "SSID: "),
        ("command", "WPA2 password (hidden): "),
        ("command", "error: invalid credentials"),
    ]


def test_redirected_and_piped_setup_protects_replies_even_without_visible_prompts(transcript):
    stream, lines = transcript
    command = 'echo ignored | network "setup">/flash/output'
    stream.submitted(command)
    stream.submitted("example-wifi")
    stream.submitted("sample-password")
    stream.feed(f"> {command}\n> ")
    assert lines == [("command", "> " + command)]
    assert not stream.private_input


class PartialPort:
    def __init__(self):
        self.payload = bytearray()

    def write(self, data):
        self.payload.extend(data[:2])
        return min(len(data), 2)

    def flush(self):
        pass

    def close(self):
        pass


def test_worker_rejects_disconnected_tx_and_drops_old_queue_on_disconnect():
    worker = SerialWorker(SerialConfig("fixture"))
    assert not worker.send(b"offline\r")
    worker.connected = True
    assert worker.send(b"queued\r")
    worker.request_reconnect()
    assert not worker.send(b"reconnecting\r")
    worker._close()
    with pytest.raises(queue.Empty):
        worker.tx.get_nowait()


def test_partial_writes_complete_before_sent_event():
    worker = SerialWorker(SerialConfig("fixture"))
    port = PartialPort()
    worker._serial = port
    worker._write(b"status\r")
    assert port.payload == b"status\r"
    assert worker.tx_bytes == len(port.payload)
    event = worker.events.get_nowait()
    assert (event.kind, event.payload) == ("sent", b"status\r")


def test_unplug_during_partial_write_discards_unwritten_and_following_payloads(monkeypatch):
    ready = threading.Event()
    release = threading.Event()

    class UnpluggedPort(PartialPort):
        in_waiting = 0

        def read(self, _size):
            ready.set()
            assert release.wait(timeout=2)
            return b""

        def write(self, data):
            if self.payload:
                raise OSError("USB disconnected")
            return super().write(data)

    worker = SerialWorker(SerialConfig("fixture", reconnect=False))
    port = UnpluggedPort()
    monkeypatch.setattr(worker, "_open", lambda: port)
    worker.start()
    try:
        assert ready.wait(timeout=2)
        assert worker.send(b"status\r")
        assert worker.send(b"later\r")
    finally:
        release.set()
        worker.join(timeout=2)
    assert not worker.is_alive() and not worker.connected
    assert port.payload == b"st"
    assert not worker.send(b"after failure\r")
    assert worker.tx.empty()
    assert [worker.events.get_nowait().kind for _ in range(5)] == [
        "connecting",
        "connected",
        "error",
        "disconnected",
        "stopped",
    ]
