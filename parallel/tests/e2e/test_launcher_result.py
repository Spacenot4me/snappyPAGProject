"""psnappy-run tells a failed job from a job that only ended slowly."""

import os
import signal
import subprocess
import time
from pathlib import Path

import pytest
from helpers import BINARY, text
from test_launcher import SCRIPT


def start(program, *args):
    return subprocess.Popen(
        [str(SCRIPT), "-n", "2", *map(str, args)],
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
        text=True,
        env={**os.environ, "PSNAPPY_BIN": str(program)},
    )


def finish(process):
    output, errors = process.communicate(timeout=60)
    return process.returncode, output, errors


@pytest.fixture
def source(tmp_path):
    path = tmp_path / "source"
    path.write_bytes(text(300_000))
    return path


@pytest.fixture
def make_program(tmp_path):
    def make(script):
        path = tmp_path / "program"
        path.write_text(f"#!/bin/sh\n{script}\n")
        path.chmod(0o755)
        return path

    return make


def test_slow_goodbye_after_the_work_is_no_failure(tmp_path, source, make_program):
    library = tmp_path / "slow_goodbye.so"
    code = Path(__file__).with_name("slow_goodbye.c")
    subprocess.run(["cc", "-shared", "-fPIC", "-o", library, code, "-ldl"], check=True)
    program = make_program(f'LD_PRELOAD="{library}" exec "{BINARY}" "$@"')

    begin = time.monotonic()
    code, output, errors = finish(
        start(program, "compress", source, tmp_path / "out.sz")
    )
    assert time.monotonic() - begin > 3, "mpirun was not delayed"
    assert code == 0, errors
    assert output.startswith("op=compress ranks=2")
    assert errors == ""
    result = finish(start(BINARY, "decompress", tmp_path / "out.sz", tmp_path / "back"))
    assert result[0] == 0
    assert (tmp_path / "back").read_bytes() == source.read_bytes()


def test_slow_goodbye_does_not_hide_an_error(tmp_path, source, make_program):
    library = tmp_path / "slow_goodbye.so"
    code = Path(__file__).with_name("slow_goodbye.c")
    subprocess.run(["cc", "-shared", "-fPIC", "-o", library, code, "-ldl"], check=True)
    program = make_program(f'LD_PRELOAD="{library}" exec "{BINARY}" "$@"')
    code, output, errors = finish(
        start(program, "decompress", source, tmp_path / "out")
    )
    assert code == 1
    assert output == ""
    assert "not a Snappy framed" in errors


@pytest.mark.parametrize("end", ["exit 1", "kill -SEGV $$"])
def test_failure_after_the_result_line_is_a_failure(
    tmp_path, source, make_program, end
):
    program = make_program(f'"{BINARY}" "$@"\n{end}')
    code, _, errors = finish(start(program, "compress", source, tmp_path / "out.sz"))
    assert code != 0
    assert errors.startswith("psnappy: error: ")


def test_program_errors_stay_one_line(tmp_path, source):
    code, output, errors = finish(start(BINARY, "decompress", source, tmp_path / "out"))
    assert code == 1
    assert output == ""
    assert len(errors.splitlines()) == 1


@pytest.mark.parametrize("number", [signal.SIGTERM, signal.SIGINT])
def test_stopping_the_launcher_stops_the_program(
    tmp_path, source, make_program, number
):
    marker = tmp_path / "running"
    program = make_program(f'touch "{marker}"\nexec sleep 47.11')
    process = start(program, "compress", source, tmp_path / "out")
    while not marker.exists():
        time.sleep(0.05)
    process.send_signal(number)
    code, _, _ = finish(process)
    assert code != 0
    left = subprocess.run(["pgrep", "-f", "sleep 47.11"], check=False)
    assert left.returncode == 1
