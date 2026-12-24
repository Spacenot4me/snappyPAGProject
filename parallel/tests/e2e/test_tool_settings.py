"""Unusual settings of the launcher and the benchmark."""

import os
import signal
import subprocess
import sys
import time

import pytest
from helpers import BINARY
from psnappy_tools import bench, launcher, plot
from test_bench import SCRIPT

RUN = SCRIPT.with_name("psnappy-run")


def run(*command, **environment):
    return subprocess.run(
        [sys.executable, *map(str, command)],
        check=False,
        capture_output=True,
        text=True,
        timeout=100,
        env={**os.environ, **environment},
    )


def test_absurd_number_of_processes(tmp_path):
    result = run(RUN, "-n", "9" * 5000, "compress", RUN, tmp_path / "out")
    assert result.returncode == 2
    assert result.stderr.startswith("psnappy: error: -n must be")
    assert result.stderr.count("\n") == 1


def test_missing_program_is_not_an_invalid_setting(tmp_path, monkeypatch):
    monkeypatch.delenv("PSNAPPY_BIN", raising=False)
    monkeypatch.setattr(launcher, "BUILD_FOLDER", tmp_path)
    monkeypatch.setenv("PATH", str(tmp_path))
    monkeypatch.setattr(launcher, "stop_on_signals", lambda: None)
    for arguments, code in (["compress", "a", "b"], 1), (["-n", "0"], 2):
        monkeypatch.setattr(sys, "argv", ["psnappy-run", *arguments])
        assert launcher.main() == code


def test_plot_without_measurements(tmp_path):
    for text in ("", "kind,size_mib,repeat,op\n"):
        (tmp_path / "results.csv").write_text(text)
        result = run(SCRIPT, "plot", tmp_path)
        assert result.returncode == 1
        assert result.stderr.startswith("psnappy-bench: error: ")
        assert "no measurements" in result.stderr
        assert result.stderr.count("\n") == 1


def test_a_kind_is_measured_once_even_if_named_twice():
    names = bench.names_from(plot.KINDS)
    assert names("text,text") == ["text"]
    assert names("random,text,random") == ["random", "text"]


def test_a_single_number_must_be_single():
    assert bench.number("6") == 6
    with pytest.raises(ValueError):
        bench.number("5,6")
    with pytest.raises(ValueError):
        bench.number("0")


def test_benchmark_notices_wrong_decompression(tmp_path):
    """Compression works, and only the restored file is wrong."""
    program = tmp_path / "program"
    program.write_text(
        f'#!/bin/sh\n"{BINARY}" "$@" || exit\n'
        '[ "$1" = compress ] || printf x | dd of="$3" conv=notrunc status=none\n'
    )
    program.chmod(0o755)
    folder = tmp_path / "results"
    settings = ["--sizes", "1", "--processes", "1", "--repeats", "1"]
    result = run(SCRIPT, "run", folder, *settings, PSNAPPY_BIN=str(program))
    assert result.returncode == 1
    assert "the restored file differs" in result.stderr
    assert not (folder / "results.csv").exists()


def test_nohup_protects_a_long_benchmark(tmp_path):
    """nohup asks programs to go on when their terminal is closed."""
    marker = tmp_path / "running"
    program = tmp_path / "program"
    program.write_text(f'#!/bin/sh\ntouch "{marker}"\nexec sleep 47.31\n')
    program.chmod(0o755)
    process = subprocess.Popen(
        ["nohup", sys.executable, SCRIPT, "run", tmp_path / "results"]
        + ["--work-folder", tmp_path, "--sizes", "1"],
        env={**os.environ, "PSNAPPY_BIN": str(program)},
        stdout=subprocess.DEVNULL,
        stderr=subprocess.DEVNULL,
        start_new_session=True,
    )
    try:
        while not marker.exists():
            assert process.poll() is None, "the benchmark did not start"
            time.sleep(0.05)
        process.send_signal(signal.SIGHUP)
        with pytest.raises(subprocess.TimeoutExpired):
            process.wait(timeout=6)
    finally:
        process.terminate()
        process.wait(timeout=20)
