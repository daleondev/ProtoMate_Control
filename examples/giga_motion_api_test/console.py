"""CLI driver for the real application; command return never owns a motion."""

import re
import time


def require_successful_motion(result, allowed_errors=()):
    """A stopped shaft is not proof that the requested operation succeeded."""
    fields = [field.strip() for field in result.split(';')]
    if not re.fullmatch(r'\d+: (?:motor|robot|axis) (?:completed|stopped)', fields[0]):
        raise RuntimeError('Unexpected motion outcome: ' + result)
    for field in fields[1:]:
        if field.startswith(('axes=', 'planned ', 'quantized endpoint (motor steps)=')):
            continue
        if field in allowed_errors:
            continue
        # All unrecognized fields are rejected, including future error codes.
        raise RuntimeError('Motion ended with an error: ' + result)


class Console:
    def __init__(self, port, log):
        self.port = port
        self.log = log
        self.pending = b""

    def synchronize(self):
        """Discard an old prompt before starting a new command/response exchange."""
        self.port.reset_input_buffer()
        self.pending = b""
        self.port.write(b"\r\n")
        self.prompt()

    def prompt(self, timeout=10, *, command=None):
        deadline = time.monotonic() + timeout
        while True:
            prompt = re.search(rb"^> ", self.pending, re.MULTILINE)
            if prompt:
                result, self.pending = self.pending[: prompt.start()], self.pending[prompt.end() :]
                return result.decode(errors="replace")
            if time.monotonic() >= deadline:
                raise TimeoutError("Application CLI did not return a prompt")
            data = self.port.read(8192)
            if data:
                self.log.write(data.decode(errors="replace"))
                self.log.flush()
                self.pending += data
            elif self.pending.endswith(b"> "):
                # cat can print a file without a final newline. Its prompt then
                # follows the last byte. Wait for an idle read and a complete
                # command echo so a fragmented redirect cannot end the reply.
                lines = self.pending.split(b"\n")
                if command is None or any(line.rstrip().endswith(command.encode()) for line in lines[:-1]):
                    result, self.pending = self.pending[:-2], b""
                    return result.decode(errors="replace")

    def command(self, command, timeout=10):
        self.port.write((command + "\r\n").encode())
        # USB reconnect can deliver a delayed initial prompt after the input
        # buffer was cleared. Pair the response with the CLI's command echo.
        deadline = time.monotonic() + timeout
        while True:
            result = self.prompt(max(0, deadline - time.monotonic()), command=command)
            # Logging can precede the echo on the same physical line. Match
            # its line ending, while still rejecting unrelated/stale prompts.
            if any(line.rstrip().endswith(command) for line in result.splitlines()):
                break
            if time.monotonic() >= deadline:
                raise TimeoutError(f"No response to {command}")
        if (
            any(line.lstrip().lower().startswith("error:") for line in result.splitlines())
            or "[panic]" in result
        ):
            raise RuntimeError(command + "\n" + result)
        return result

    def submit(self, command):
        result = self.command(command)
        # Asynchronous diagnostics may mention a previous job before this
        # command's acknowledgement. Only the CLI's Submitted line owns its ID.
        matches = re.findall(r"^Submitted (?:motion|motor) job (\d+);", result, re.MULTILINE)
        if len(matches) != 1:
            raise RuntimeError("Missing or ambiguous job acknowledgement: " + result)
        return int(matches[0])

    def wait(self, job, expected="completed", timeout=90):
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            result = self.command(f"motion jobs {job}")
            lines = [line for line in result.splitlines() if line.startswith(f"{job}: ")]
            if len(lines) != 1:
                raise RuntimeError("Missing job status: " + result)
            line = lines[0]
            # The diagnostic after the semicolon can name a different outcome
            # (for example "schedule replacement rejected" on a stopped job).
            header = line.partition(";")[0]
            state = header.split(" ", 2)[-1]
            if expected == state:
                return line
            if state in ("rejected", "faulted", "unknown", "stopped", "completed", "timed out"):
                raise RuntimeError("Unexpected terminal result: " + line)
            time.sleep(0.1)
        raise TimeoutError(f"Job {job} did not reach {expected}")
