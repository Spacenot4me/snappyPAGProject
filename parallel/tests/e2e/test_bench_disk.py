"""The benchmark must not fill the disk or keep it busy without need."""

import os
import subprocess
import sys

from helpers import BINARY
from test_bench import SCRIPT

ONE_CASE = ["--sizes", "1", "--processes", "1", "--repeats", "3", "--kinds", "text"]
ONE_CASE += ["--modes", "file", "--batches", "16"]


def run(folder, *options, program=BINARY):
    return subprocess.run(
        [sys.executable, str(SCRIPT), "run", str(folder), *ONE_CASE, *options],
        check=False,
        capture_output=True,
        text=True,
        timeout=100,
        env={**os.environ, "PSNAPPY_BIN": str(program)},
    )


def test_no_run_replaces_an_old_output(tmp_path):
    """Linux writes a replacing file to the disk at once, a new one later."""
    program = tmp_path / "program"
    program.write_text(
        f'#!/bin/sh\necho x >> "{tmp_path}/starts"\n'
        f'[ -e "$3" ] && echo "$3" >> "{tmp_path}/replaced"\nexec "{BINARY}" "$@"\n'
    )
    program.chmod(0o755)
    result = run(tmp_path / "results", program=program)
    assert result.returncode == 0, result.stderr
    assert len((tmp_path / "starts").read_text().split()) == 8
    assert not (tmp_path / "replaced").exists()


def test_stops_before_the_disk_is_full(tmp_path):
    folder = tmp_path / "results"
    result = run(folder, "--keep-free", "1000000")
    assert result.returncode == 1
    assert "free" in result.stderr
    assert "1000000 GiB" in result.stderr
    assert not (folder / "results.csv").exists()


def test_checks_again_during_the_benchmark(tmp_path, monkeypatch):
    from psnappy_tools import bench

    checks = []

    def shrinking(folder):
        checks.append(folder)
        return 100 * 2**30 if len(checks) < 5 else 0

    monkeypatch.setattr(bench, "free_bytes", shrinking)
    monkeypatch.setenv("PSNAPPY_BIN", str(BINARY))
    settings = {
        "sizes": [1],
        "kinds": ["text"],
        "modes": ["file"],
        "processes": [1],
        "repeats": 50,
        "batches": [16],
        "keep_free": 5,
    }
    folder = tmp_path / "results"
    try:
        bench.run_benchmark(folder, settings)
    except bench.BenchmarkError as error:
        assert "free" in str(error)
    else:
        raise AssertionError("the benchmark did not stop")
    assert (folder / "results.partial.csv").exists()
    assert not (folder / "results.csv").exists()
