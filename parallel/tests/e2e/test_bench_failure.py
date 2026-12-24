"""A failure late in a long benchmark keeps the measurements taken so far."""

import csv
import os
import subprocess
import sys

from helpers import BINARY
from psnappy_tools import bench
from test_bench import SCRIPT


def test_failure_after_some_runs(tmp_path):
    """The eighth start does its work, prints its result and then fails."""
    program = tmp_path / "program"
    program.write_text(
        f'#!/bin/sh\necho x >> "{tmp_path}/starts"\n"{BINARY}" "$@" || exit\n'
        f'[ "$(wc -l < "{tmp_path}/starts")" -lt 8 ]\n'
    )
    program.chmod(0o755)
    folder = tmp_path / "results"
    arguments = ["--sizes", "1", "--processes", "1", "--repeats", "9"]
    arguments += ["--kinds", "text", "--modes", "file", "--batches", "16"]
    result = subprocess.run(
        [sys.executable, str(SCRIPT), "run", str(folder), *arguments],
        check=False,
        capture_output=True,
        text=True,
        timeout=100,
        env={**os.environ, "PSNAPPY_BIN": str(program)},
    )
    assert result.returncode == 1
    message = result.stderr.splitlines()[-1]
    # Two starts were not measured, so the sixth measured one failed.
    for part in ("exit code 1", "decompress", "1 process", "results.partial.csv"):
        assert part in message
    assert not (folder / "results.csv").exists()
    with (folder / "results.partial.csv").open(newline="") as file:
        rows = list(csv.DictReader(file))
    assert [r["op"] for r in rows] == ["compress", "decompress"] * 2 + ["compress"]
    assert bench.DEFAULT_BATCH == int(rows[0]["batch"])
