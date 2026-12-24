"""Files over 2 GiB work, and memory does not grow with the file (AC-6)."""

import hashlib
import subprocess
import sys
from pathlib import Path

import pytest
from helpers import BINARY, mixed

MIB = 2**20
RANKS = 4


def write_input(path, size):
    """Every MiB starts with its number, so that swapped batches are noticed."""
    block = mixed(64 * MIB)
    with path.open("wb") as file:
        for i in range(0, size, MIB):
            start = i % len(block)
            part = f"{i:20d}".encode() + block[start + 20 : start + MIB]
            file.write(part[: size - i])


def digest(path):
    with path.open("rb") as file:
        return hashlib.file_digest(file, "sha256").hexdigest()


def run_and_measure(tmp_path, *args):
    """Returns the peak memory of every rank in MiB."""
    folder = tmp_path / "memory"
    folder.mkdir(exist_ok=True)
    wrapper = [sys.executable, str(Path(__file__).with_name("peak_memory.py"))]
    subprocess.run(
        ["mpirun", "--oversubscribe", "-n", str(RANKS), *wrapper, str(folder)]
        + [str(BINARY), *map(str, args)],
        check=True,
        timeout=600,
    )
    return [int((folder / str(r)).read_text()) / 1024 for r in range(RANKS)]


def round_trip(tmp_path, size):
    source, packed, restored = (tmp_path / n for n in ("input", "packed", "restored"))
    write_input(source, size)
    compress = run_and_measure(tmp_path, "compress", source, packed)
    decompress = run_and_measure(tmp_path, "decompress", packed, restored)
    assert digest(source) == digest(restored)
    for path in (source, packed, restored):
        path.unlink()
    return compress, decompress


@pytest.mark.large
def test_large_round_trip_with_constant_memory(tmp_path):
    small = round_trip(tmp_path, 256 * MIB)
    large = round_trip(tmp_path, 2148 * MIB + 1)
    print("peak MiB per rank, compress and decompress:", small, large)
    for small_ranks, large_ranks in zip(small, large, strict=True):
        for before, after in zip(small_ranks, large_ranks, strict=True):
            assert after <= max(before * 1.1, before + 32)
