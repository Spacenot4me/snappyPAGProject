"""psnappy-run picks the number of processes and passes everything else on."""

import os
import re
import subprocess
from pathlib import Path

import pytest
from helpers import BINARY, text
from psnappy_tools import launcher

SCRIPT = Path(launcher.__file__).resolve().parents[1] / "psnappy-run"


def run(*args, cwd=None):
    return subprocess.run(
        [str(SCRIPT), *map(str, args)],
        check=False,
        capture_output=True,
        text=True,
        timeout=60,
        cwd=cwd,
        env={**os.environ, "PSNAPPY_BIN": str(BINARY)},
    )


def ranks_used(result):
    return int(re.search(r"\branks=(\d+)", result.stdout).group(1))


# Logical processor -> (package, core).
FOUR_CORES_EIGHT_THREADS = {cpu: (0, cpu // 2) for cpu in range(8)}
# Intel i5-13500H: 4 fast cores with 2 threads each and 8 slower cores.
FAST_AND_SLOW = {
    **{cpu: (0, cpu // 2 * 4) for cpu in range(8)},
    **{cpu: (0, 8 + cpu) for cpu in range(8, 16)},
}
TWO_PACKAGES = {0: (0, 0), 1: (0, 1), 2: (1, 0), 3: (1, 1)}


def test_counts_physical_cores():
    assert launcher.count_cores(FOUR_CORES_EIGHT_THREADS) == 4
    assert launcher.count_cores(FAST_AND_SLOW) == 12
    assert launcher.count_cores(TWO_PACKAGES) == 4


def test_counts_only_the_processors_it_may_use():
    assert launcher.count_cores(FAST_AND_SLOW, allowed={0, 1, 2, 8, 9}) == 4


def test_falls_back_to_logical_processors_without_a_layout():
    assert launcher.count_cores({}, allowed={0, 1, 2}) == 3


def test_this_computer_has_at_least_one_core():
    assert 1 <= launcher.physical_cores() <= os.cpu_count()


@pytest.fixture
def source(tmp_path):
    path = tmp_path / "a file; with $(odd) name"
    path.write_bytes(text(300_000))
    return path


def test_default_is_one_process_per_core(tmp_path, source):
    result = run("compress", source, tmp_path / "out")
    assert result.returncode == 0, result.stderr
    assert ranks_used(result) == launcher.physical_cores()


@pytest.mark.parametrize("ranks", [1, 3, 9])
def test_chosen_number_of_processes(tmp_path, source, ranks):
    packed = tmp_path / "packed file.sz"
    result = run("-n", ranks, "compress", source, packed)
    assert result.returncode == 0, result.stderr
    assert ranks_used(result) == ranks
    result = run("decompress", packed, tmp_path / "restored", "-n", ranks)
    assert result.returncode == 0, result.stderr
    assert (tmp_path / "restored").read_bytes() == source.read_bytes()


def test_relative_paths(tmp_path, source):
    result = run("-n", 2, "compress", source.name, "out.sz", cwd=tmp_path)
    assert result.returncode == 0, result.stderr
    assert (tmp_path / "out.sz").exists()


@pytest.mark.parametrize("value", ["0", "-2", "x", "1.5", ""])
def test_invalid_number_of_processes(tmp_path, source, value):
    result = run("-n", value, "compress", source, tmp_path / "out")
    assert result.returncode == 2
    assert result.stderr.startswith("psnappy: error: -n must be a whole number")
    assert not (tmp_path / "out").exists()


def test_passes_exit_codes_and_errors_on(tmp_path, source):
    result = run("-n", 2, "decompress", source, tmp_path / "out")
    assert result.returncode == 1
    assert "not a Snappy framed" in result.stderr
    result = run("-n", 2, "compress", source, tmp_path / "out", "--batch", 0)
    assert result.returncode == 2
    assert "--batch" in result.stderr
