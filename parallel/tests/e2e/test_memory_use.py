"""Too little memory is an error like any other, and waiting batches are few."""

import os
import resource
import signal
import subprocess
import time
from pathlib import Path

import pytest
from helpers import BINARY, CHUNK, mixed, mpi, succeed

GIB = 2**30


def sparse(path, size):
    """A large file that uses no disk space."""
    with path.open("wb") as file:
        file.truncate(size)


def run_with_little_memory(ranks, *args):
    limit = 3 * GIB // 2
    return subprocess.run(
        ["mpirun", "--oversubscribe", "-n", str(ranks), str(BINARY), *map(str, args)],
        check=False,
        capture_output=True,
        text=True,
        timeout=60,
        preexec_fn=lambda: resource.setrlimit(resource.RLIMIT_AS, (limit, limit)),
    )


@pytest.mark.parametrize("ranks", [1, 3])
def test_file_that_does_not_fit_in_memory(tmp_path, ranks):
    source = tmp_path / "input"
    sparse(source, 6 * GIB)
    result = run_with_little_memory(
        ranks, "compress", source, tmp_path / "out", "--in-memory"
    )
    assert result.returncode not in (0, None)
    errors = [e for e in result.stderr.splitlines() if e.startswith("psnappy: error")]
    assert len(errors) == 1, result.stderr
    assert "not enough memory" in errors[0]
    assert "terminate called" not in result.stderr
    assert [p.name for p in tmp_path.iterdir()] == ["input"]


@pytest.mark.parametrize("ranks", [1, 3])
def test_buffers_that_do_not_fit_in_memory(tmp_path, ranks):
    """The setting is valid, so only the reservation of the memory can fail."""
    source = tmp_path / "input"
    sparse(source, GIB)
    limit = 280 * 2**20
    code = (
        "import resource, os, sys;"
        f"resource.setrlimit(resource.RLIMIT_AS, ({limit}, {limit}));"
        "os.execv(sys.argv[1], sys.argv[1:])"
    )
    command = ["mpirun", "--oversubscribe", "-n", str(ranks), "python3", "-c", code]
    command += [str(BINARY), "compress", source, tmp_path / "out", "--batch", "4096"]
    result = subprocess.run(
        command, check=False, capture_output=True, text=True, timeout=60
    )
    assert result.returncode not in (0, None)
    assert "psnappy: error: not enough memory" in result.stderr, result.stderr
    assert "terminate called" not in result.stderr
    assert [p.name for p in tmp_path.iterdir()] == ["input"]


def find_ranks(launcher):
    """Returns {rank: process number} of the job that `launcher` started."""
    found = {}
    children = subprocess.run(
        ["pgrep", "-P", str(launcher.pid)], check=False, capture_output=True, text=True
    )
    for pid in children.stdout.split():
        try:
            environment = Path("/proc", pid, "environ").read_bytes().split(b"\0")
            program = Path("/proc", pid, "comm").read_text().strip()
        except OSError:
            continue
        for entry in environment:
            if program == "psnappy" and entry.startswith(b"OMPI_COMM_WORLD_RANK="):
                found[int(entry.split(b"=")[1])] = int(pid)
    return found


def bytes_read(pid):
    first = Path("/proc", str(pid), "io").read_text().splitlines()[0]
    return int(first.split()[1])


def test_fast_ranks_wait_for_a_slow_one(tmp_path):
    """Otherwise, their small batches would pile up in the memory of rank 0.

    Open MPI accepts messages of less than 4 KiB before the program asks for them.
    """
    source = tmp_path / "input"
    size = 16 * GIB
    sparse(source, size)
    launcher = subprocess.Popen(
        ["mpirun", "--oversubscribe", "-n", "3", str(BINARY), "compress"]
        + [str(source), str(tmp_path / "out"), "--batch", "1", "--chunk-size", "4"],
        stdout=subprocess.DEVNULL,
        stderr=subprocess.DEVNULL,
    )
    try:
        end = time.monotonic() + 30
        ranks = {}
        while len(ranks) < 3 or bytes_read(ranks[1]) < 8 * 2**20:
            assert time.monotonic() < end, "the program did not start"
            ranks = find_ranks(launcher)
        os.kill(ranks[2], signal.SIGSTOP)
        time.sleep(0.2)
        before = bytes_read(ranks[1])
        time.sleep(1)
        after = bytes_read(ranks[1])
        assert after < size / 3, "the program was too fast for this test"
        assert after == before
        os.kill(ranks[2], signal.SIGCONT)
    finally:
        launcher.terminate()
        launcher.wait(timeout=20)


@pytest.mark.parametrize("ranks", [1, 4])
def test_damaged_file_in_memory_mode(tmp_path, ranks):
    source, packed = tmp_path / "input", tmp_path / "input.sz"
    source.write_bytes(mixed(12 * CHUNK))
    succeed(2, "compress", source, packed)
    data = bytearray(packed.read_bytes())
    data[-1] ^= 0x55
    packed.write_bytes(data)
    result = mpi(
        ranks, "decompress", packed, tmp_path / "out", "--in-memory", "--batch", 1
    )
    assert result.returncode == 1
    assert result.stderr.startswith("psnappy: error: ")
    assert result.stderr.count("\n") == 1
    assert "input.sz" in result.stderr
    assert {p.name for p in tmp_path.iterdir()} == {"input", "input.sz"}
