"""Runs the real program and creates input files for the end-to-end tests."""

import os
import random
import subprocess
from pathlib import Path

REPO = Path(__file__).resolve().parents[3]
BUILD = Path(os.environ.get("PSNAPPY_BUILD", REPO / "build" / "parallel"))
BINARY = BUILD / "bin" / "psnappy"
TESTDATA = REPO / "testdata"

RANKS = [1, 2, 3, 4, 8]
CHUNK = 65536


def mpi(ranks, *args, timeout=120):
    """Starts the MPI program directly. A hang fails the test by timeout."""
    command = ["mpirun", "--oversubscribe", "--quiet", "-n", str(ranks), str(BINARY)]
    return subprocess.run(
        command + [str(a) for a in args],
        check=False,
        capture_output=True,
        text=True,
        timeout=timeout,
    )


def succeed(ranks, *args, timeout=120):
    result = mpi(ranks, *args, timeout=timeout)
    assert result.returncode == 0, result.stderr
    return result


def text(size, seed=1):
    """Compressible bytes, the same for the same size and seed."""
    rng = random.Random(seed)
    lines = []
    total = 0
    while total < size:
        line = f"record {rng.randrange(5000)} user {rng.randrange(90)} status=ok\n"
        lines.append(line)
        total += len(line)
    return "".join(lines).encode()[:size]


def noise(size, seed=1):
    """Bytes that do not compress."""
    return random.Random(seed).randbytes(size)


def mixed(size, seed=1):
    """Alternates between text and noise every 100,000 bytes."""
    parts = []
    for i, start in enumerate(range(0, size, 100_000)):
        length = min(100_000, size - start)
        parts.append((noise if i % 3 == 2 else text)(length, seed + i))
    return b"".join(parts)


def edge_cases():
    """Name and content of the inputs named in specs.md, section 7."""
    return {
        "empty": b"",
        "one_byte": b"x",
        "chunk_minus_1": text(CHUNK - 1),
        "chunk": text(CHUNK),
        "chunk_plus_1": text(CHUNK + 1),
        "five_chunks_and_1": mixed(5 * CHUNK + 1),
        "noise": noise(1_000_000),
        "mixed": mixed(3_000_000),
        "jpeg": (TESTDATA / "fireworks.jpeg").read_bytes(),
        "urls": (TESTDATA / "urls.10K").read_bytes(),
    }
