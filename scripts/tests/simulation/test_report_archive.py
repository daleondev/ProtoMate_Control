"""Exercise the report archive on persistent FileX media across controller restarts."""

import subprocess


def test_report_archive_recovers_and_rotates(launcher, storage_probe, tmp_path, wall_time_factor):
    for action in ("reports-write", "reports-stage", "reports-recover"):
        result = subprocess.run(
            [launcher, storage_probe, str(tmp_path), action],
            capture_output=True,
            text=True,
            timeout=60 * wall_time_factor,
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
