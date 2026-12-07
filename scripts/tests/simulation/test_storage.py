"""Verify actual FileX/LevelX persistence across controller restarts."""

import subprocess
import time
from pathlib import Path

from _console import console


def test_storage_persists_across_restart(launcher, storage_probe, tmp_path):
    for action in ("write", "read", "interrupt", "recover"):
        result = subprocess.run(
            [launcher, storage_probe, str(tmp_path), action],
            capture_output=True,
            text=True,
            timeout=60,
            check=False,
        )
        assert result.returncode == 0, (action, result.stdout, result.stderr)
    assert (tmp_path / "flash.img").stat().st_size == 16 * 1024 * 1024
    assert (tmp_path / "sd.img").stat().st_size == 64 * 1024 * 1024


def test_console_without_media_directory_uses_temporary_flash(simulator, tmp_path, wall_time_factor):
    with console(simulator, wall_time_factor=wall_time_factor, cwd=tmp_path) as command:
        assert command("pwd") == "/flash"
        assert "robot.toml" in command("ls").split()
        assert command("echo temporary > session.txt") == ""
        assert command("cat session.txt") == "temporary"

    with console(simulator, wall_time_factor=wall_time_factor, cwd=tmp_path) as command:
        assert command("pwd") == "/flash"
        assert "session.txt" not in command("ls").split()
    assert not (tmp_path / "session.txt").exists()


def test_console_uses_controller_volumes(simulator, tmp_path, wall_time_factor):
    media = tmp_path / "sim-media"
    host_file = tmp_path / "host-only.txt"
    host_file.write_text("host contents\n")
    template = Path(__file__).resolve().parents[3] / "docs/robot/profiles/commissioning-template.toml"

    with console(simulator, media, wall_time_factor, cwd=tmp_path) as command:
        assert command("pwd") == "/flash"
        listing = command("ls").split()
        assert "robot.toml" in listing and host_file.name not in listing
        assert command("cat robot.toml") == template.read_text().strip()
        assert command("ls -1 /").splitlines() == ["flash", "sd"]

        assert command("mkdir samples") == ""
        assert command("cd samples") == ""
        assert command("pwd -P") == "/flash/samples"
        assert command("echo alpha > sample-a.txt") == ""
        assert command("echo beta >> sample-a.txt") == ""
        assert command("cp sample-a.txt /sd/copy.txt") == ""
        assert command("mv sample-a.txt sample-b.txt") == ""
        assert command("cat sample-*.txt | grep -n beta") == "2:beta"
        assert command("grep -n alpha /sd/copy.txt") == "1:alpha"
        assert command("cd ..") == ""
        assert command("pwd") == "/flash"
        assert command("reports level") == "error"
        assert command("""echo 'level = "off"' > diagnostics.toml""") == ""

        # A host file reachable from the launch directory cannot be addressed by the shell.
        for path in (str(host_file), f"../../{host_file.name}"):
            assert "error:" in command(f'cat "{path}"')
            assert "error:" in command(f'echo overwritten > "{path}"')
        assert str(host_file) not in command(f'echo "{tmp_path}"/host-*.txt')
        assert host_file.read_text() == "host contents\n"
        assert not (tmp_path / "samples").exists()

    with console(simulator, media, wall_time_factor, cwd=tmp_path) as command:
        assert command("pwd") == "/flash"
        assert command("reports level") == "off"
        assert command("cat samples/sample-b.txt") == "alpha\nbeta"
        assert command("cat /sd/copy.txt") == "alpha\nbeta"


def test_hotspot_profile_recovery_and_listener_lifetime(simulator, tmp_path, wall_time_factor):
    def wait(command, operation, marker):
        deadline = time.monotonic() + 20 * wall_time_factor
        while time.monotonic() < deadline:
            reply = command(operation)
            if marker in reply and "busy=1" not in reply:
                return reply
            time.sleep(0.1)
        raise AssertionError(reply)

    with console(simulator, tmp_path, wall_time_factor) as command:
        assert "ssid=ProtoMate-Simulator" in wait(command, "network status", "address=127.0.0.1")
        wait(command, "opcua status", "running=1")
        wait(command, "state", "Combined: Ready")
        assert "permission ON" in command("opcua remote on")
        assert "queued" in command("network disable")
        wait(command, "network status", "enabled=0")
        assert "remote_permission=0" in wait(command, "opcua status", "running=0")
        assert "active listener" in command("opcua remote on")
        assert "remote_permission=0" in command("opcua status")

    with console(simulator, tmp_path, wall_time_factor) as command:
        assert "enabled=0" in wait(command, "network status", "saved=1")
        assert "queued" in command("network enable")
        assert "remote_permission=0" in wait(command, "opcua status", "running=1")
        assert "queued" in command("opcua stop")
        wait(command, "opcua status", "running=0")
        assert "active listener" in command("opcua remote on")
        assert "queued" in command("opcua start")
        assert "remote_permission=0" in wait(command, "opcua status", "running=1")
        assert "queued" in command("network rotate")
        wait(command, "network status", "address=127.0.0.1")
        wait(command, "opcua status", "running=1")
        # A partial latest slot leaves the previous committed profile available.
        command("echo truncated > hotspot0.cfg")

    with console(simulator, tmp_path, wall_time_factor) as command:
        wait(command, "network status", "address=127.0.0.1")
        command("echo truncated > hotspot1.cfg")

    with console(simulator, tmp_path, wall_time_factor) as command:
        assert "saved=0" in wait(command, "network status", "state=5")
        assert "running=0" in command("opcua status")
        assert "queued" in command("network rotate")
        wait(command, "network status", "address=127.0.0.1")
        wait(command, "opcua status", "running=1")
