"""Stopping the benchmark leaves no process and no large file behind."""

import os
import signal
import subprocess
import sys
import time

import pytest
from test_bench import SCRIPT


@pytest.mark.parametrize("number", [signal.SIGTERM, signal.SIGINT])
@pytest.mark.parametrize("whole_group", [True, False])
def test_stop(tmp_path, number, whole_group):
    """The web page signals the whole group, and Ctrl+C in a terminal does too."""
    marker = tmp_path / "running"
    program = tmp_path / "program"
    program.write_text(f'#!/bin/sh\ntouch "{marker}"\nexec sleep 48.12\n')
    program.chmod(0o755)
    work = tmp_path / "work"
    work.mkdir()
    process = subprocess.Popen(
        [sys.executable, SCRIPT, "run", tmp_path / "results", "--work-folder", work],
        env={**os.environ, "PSNAPPY_BIN": str(program)},
        stdout=subprocess.DEVNULL,
        stderr=subprocess.DEVNULL,
        start_new_session=True,
    )
    while not marker.exists():
        assert process.poll() is None, "the benchmark did not start"
        time.sleep(0.05)
    if whole_group:
        os.killpg(process.pid, number)
    else:
        process.send_signal(number)
    assert process.wait(timeout=20) != 0
    left = subprocess.run(["pgrep", "-f", "sleep 48.12"], check=False)
    subprocess.run(["pkill", "-f", "sleep 48.12"], check=False)
    assert left.returncode == 1, "the program still runs"
    assert list(work.iterdir()) == []
