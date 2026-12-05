"""Exercise the report archive on persistent FileX media across controller restarts."""

import subprocess


def test_report_archive_recovers_and_rotates(launcher, storage_probe, tmp_path, wall_time_factor):
    # Recovery also commits and rotates 33 crash documents on simulated flash.
    for action, timeout in (("reports-write", 60), ("reports-stage", 60), ("reports-recover", 180)):
        result = subprocess.run(
            [launcher, storage_probe, str(tmp_path), action],
            capture_output=True,
            text=True,
            timeout=timeout * wall_time_factor,
            check=False,
        )
        assert result.returncode == 0, (action, result.stdout, result.stderr)


def test_insufficient_space_and_retry(launcher, storage_probe, tmp_path, wall_time_factor):
    result = subprocess.run(
        [launcher, storage_probe, str(tmp_path), "reports-full"],
        capture_output=True,
        text=True,
        timeout=60 * wall_time_factor,
        check=False,
    )
    assert result.returncode == 0, (result.stdout, result.stderr)
