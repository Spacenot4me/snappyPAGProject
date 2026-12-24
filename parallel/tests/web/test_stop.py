"""Ending the server in other ways than SIGTERM and Ctrl+C."""

import os
import signal
import subprocess
import sys
import time

from jobs import Jobs


def test_closed_terminal_leaves_no_files(server):
    """Closing the terminal sends SIGHUP."""
    pattern = ["pgrep", "-f", f"{server.folder}/psnappy-web-"]
    assert list(server.folder.glob("psnappy-web-*"))
    server.process.send_signal(signal.SIGHUP)
    server.process.wait(timeout=20)
    assert list(server.folder.glob("psnappy-web-*")) == []
    assert subprocess.run(pattern, check=False).returncode == 1


def test_stop_ignores_a_job_that_has_ended(tmp_path, monkeypatch):
    """Its process number may already belong to another program."""
    jobs = Jobs(tmp_path)
    job = jobs.reserve("a")
    jobs.start(job, [sys.executable, "-c", ""], lambda job, output: None)
    end = time.monotonic() + 20
    while job.state == "running":
        assert time.monotonic() < end
        time.sleep(0.01)
    signals = []
    monkeypatch.setattr(os, "killpg", lambda *args: signals.append(args))
    jobs.stop()
    assert signals == []
