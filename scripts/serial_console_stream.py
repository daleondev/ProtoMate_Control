"""Adapt the STM32 stream console to the line records used by the interactive CLI."""

import json
import re
import shlex
from collections import deque
from collections.abc import Callable
from pathlib import Path

LAYOUT = json.loads(Path(__file__).with_name("console_layout.json").read_text(encoding="utf-8"))
_PROMPT = LAYOUT["prompt"]
_SSID_PROMPT = "SSID: "
_PASSWORD_PROMPT = "WPA2 password (hidden): "
_PRIVATE_PROMPTS = (_SSID_PROMPT, _PASSWORD_PROMPT)
_LOG_RECORD = re.compile(
    r"\[(?:UI|IO)\] \[\d{2}:\d{2}:\d{2}(?:\.\d+)?\] (?:Trace|Debug|Info|Warn|Error|Critical): "
)


def _channel(line: str) -> str:
    if _LOG_RECORD.match(line):
        return "log"
    if line.startswith("[hal][panic] ") or line == "[storage] unavailable; file access disabled":
        return "hal"
    return "command"


def _starts_private_setup(line: str) -> bool:
    words = shlex.shlex(line, posix=True, punctuation_chars="|<>")
    words.commenters = ""
    words.whitespace_split = True
    try:
        tokens = list(words)
    except ValueError:
        return False
    return any(
        tokens[start : start + 2] == ["network", "setup"]
        for start in range(len(tokens))
        if start == 0 or tokens[start - 1] == "|"
    )


class SerialConsoleStream:
    def __init__(self, emit: Callable[[str, str], None]) -> None:
        self.emit = emit
        self._expected: deque[str] = deque()
        self.reset()

    def reset(self) -> None:
        self._expected.clear()
        self._partial = ""
        self._private_prompt = ""
        self._setup_echo_pending = False
        self._echo_offset = 0
        # Attaching to an already-running console can miss the original prompt.
        self._bare_echo = True

    def submitted(self, line: str, local_echo: bool = False) -> None:
        if self.private_input:
            # The firmware's interactive reader consumes both lines privately.
            # Protect the second reply even before its prompt reaches this host.
            self._private_prompt = _PASSWORD_PROMPT
            return
        if not self._expected and self._partial.endswith(_PROMPT):
            # A command such as "echo -n" can leave output before the next prompt.
            if previous := self.partial_output:
                self.emit(*previous)
            self._partial = ""
            self._bare_echo = True
        if local_echo:
            if line:
                self.emit("command", _PROMPT + line)
        else:
            self._expected.append(line)
        if _starts_private_setup(line):
            # A paste may contain subsequent answers before the first prompt
            # or even the command echo has arrived over USB.
            self._private_prompt = _SSID_PROMPT
            self._setup_echo_pending = not local_echo

    def feed(self, text: str) -> None:
        parts = text.replace("\r", "").split("\n")
        self._partial += parts[0]
        for part in parts[1:]:
            line, self._partial = self._partial, ""
            self._receive(line)
            self._partial += part
        if self._partial.endswith(_PROMPT) and not self._setup_echo_pending:
            self._private_prompt = ""
        elif self._private_prompt != _PASSWORD_PROMPT:
            for prompt in _PRIVATE_PROMPTS:
                if self._partial.startswith(prompt):
                    self._private_prompt = prompt
                    break

    @property
    def private_input(self) -> bool:
        return bool(self._private_prompt)

    @property
    def hidden_input(self) -> bool:
        return self._private_prompt == _PASSWORD_PROMPT

    @property
    def partial_output(self) -> tuple[str, str] | None:
        # A USB packet boundary is not a record boundary. Display the tentative
        # final line without committing it if a later read may extend the text.
        if self._expected or _PROMPT.startswith(self._partial):
            return None
        output = self._partial.removesuffix(_PROMPT)
        return (_channel(output), output) if output else None

    def _finish_echo(self, verbatim: str | None = None) -> None:
        expected = self._expected.popleft()
        if verbatim is not None:
            self.emit(_channel(verbatim), verbatim)
        elif expected:
            self.emit("command", _PROMPT + expected)
        if self._setup_echo_pending and _starts_private_setup(expected):
            self._setup_echo_pending = False
        self._echo_offset = 0
        self._bare_echo = False

    def _receive(self, line: str) -> None:
        prompt = line.startswith(_PROMPT)
        content = line.removeprefix(_PROMPT)
        if self.private_input and not self._setup_echo_pending and (prompt or line.startswith("error: ")):
            self._private_prompt = ""
        for private_prompt in _PRIVATE_PROMPTS:
            if line.startswith(private_prompt):
                tail = line.removeprefix(private_prompt)
                channel = _channel(tail)
                if channel != "command":
                    # Preserve the unfinished interactive prompt across an
                    # asynchronous log, including while a password is being typed.
                    self.emit(channel, tail)
                    self._partial = private_prompt
                    return
        if self._expected and not self._bare_echo and not self._echo_offset:
            # Bytes before a queued echo can also be literal command output
            # ending in the exact prompt and next command. Preserve that line.
            echoed = _PROMPT + self._expected[0]
            if line != echoed and line.endswith(echoed):
                self._finish_echo(line)
                return
        if self._expected and (prompt or self._bare_echo):
            expected = self._expected[0]
            remaining = expected[self._echo_offset :]
            if content == remaining or (self._bare_echo and line == remaining):
                self._finish_echo()
                return

            # Firmware echoes individual characters. The logging worker can write
            # a complete record in the middle of that echo on the same USB port.
            offset = 0
            while offset < min(len(remaining), len(content)) and remaining[offset] == content[offset]:
                offset += 1
            suffix = content[offset:]
            channel = _channel(suffix)
            if channel != "command":
                self._echo_offset += offset
                self._bare_echo = True
                self.emit(channel, suffix)
                return

        channel = _channel(content)
        if prompt and (channel != "command" or not self._expected):
            # Asynchronous record arriving while the board waits at its prompt.
            self._bare_echo = True
            if content:
                self.emit(channel, content if channel != "command" else line)
        else:
            self.emit(_channel(line), line)
