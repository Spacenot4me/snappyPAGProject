"""psnappy-bench measures with the real program and never saves failed runs."""

import csv
import json
import os
import subprocess
import sys
from collections import Counter
from pathlib import Path

import pytest
from helpers import BINARY
from psnappy_tools import bench

SCRIPT = Path(bench.__file__).resolve().parents[1] / "psnappy-bench"
SMALL = ["--sizes", "1,2", "--processes", "1,2", "--repeats", "2", "--batches", "4"]


def run(*args, program=BINARY):
    return subprocess.run(
        [sys.executable, str(SCRIPT), *map(str, args)],
        check=False,
        capture_output=True,
        text=True,
        timeout=300,
        env={**os.environ, "PSNAPPY_BIN": str(program)},
    )


@pytest.fixture(scope="module")
def results(tmp_path_factory):
    folder = tmp_path_factory.mktemp("bench") / "results"
    result = run("run", folder, *SMALL)
    assert result.returncode == 0, result.stderr
    return folder


def read_rows(folder):
    with (folder / "results.csv").open(newline="") as file:
        return list(csv.DictReader(file))


def test_one_row_per_run(results):
    rows = read_rows(results)
    grid = [r for r in rows if r["batch"] == "16"]
    key = ("kind", "size_mib", "ranks", "mode", "op")
    counts = Counter(tuple(r[k] for k in key) for r in grid)
    # 2 kinds, 2 sizes, 2 process counts, 2 modes and 2 operations.
    assert len(counts) == 32
    assert set(counts.values()) == {2}
    assert {r["repeat"] for r in grid} == {"1", "2"}
    # The extra batch size is measured on the largest file with most processes.
    extra = [r for r in rows if r["batch"] == "4"]
    assert {(r["size_mib"], r["ranks"]) for r in extra} == {("2", "2")}
    assert len(rows) == len(grid) + len(extra)


def test_rows_hold_measured_values(results):
    for row in read_rows(results):
        original = "in_bytes" if row["op"] == "compress" else "out_bytes"
        assert int(row[original]) == int(row["size_mib"]) * 2**20
        assert float(row["elapsed_s"]) > 0
        assert float(row["max_codec_s"]) > 0


def test_describes_the_system_and_the_settings(results):
    system = json.loads((results / "system.json").read_text())
    for key in ("processor", "physical_cores", "logical_processors"):
        assert system[key]
    for key in ("memory_gib", "operating_system", "environment", "open_mpi"):
        assert system[key]
    assert system["settings"]["sizes"] == [1, 2]
    assert system["settings"]["processes"] == [1, 2]
    assert system["settings"]["repeats"] == 2


def test_leaves_only_results_behind(results):
    names = {p.name for p in results.iterdir()}
    assert {"results.csv", "system.json"} <= names
    assert all(n in ("results.csv", "system.json") or n.endswith(".png") for n in names)
    assert any(n.endswith(".png") for n in names)


def test_a_failed_run_stops_everything(tmp_path):
    broken = tmp_path / "broken"
    broken.write_text("#!/bin/sh\necho 'psnappy: error: broken' >&2\nexit 1\n")
    broken.chmod(0o755)
    folder = tmp_path / "results"
    result = run("run", folder, *SMALL, program=broken)
    assert result.returncode == 1
    assert "broken" in result.stderr
    assert not (folder / "results.csv").exists()


def test_a_wrong_round_trip_stops_everything(tmp_path):
    """The program claims success but writes something else."""
    liar = tmp_path / "liar"
    liar.write_text(f'#!/bin/sh\n"{BINARY}" "$@" && echo x >> "$3"\n')
    liar.chmod(0o755)
    folder = tmp_path / "results"
    result = run("run", folder, *SMALL, "--processes", "1", program=liar)
    assert result.returncode == 1
    assert not (folder / "results.csv").exists()


def test_does_not_overwrite_earlier_results(results):
    before = (results / "results.csv").read_bytes()
    result = run("run", results, *SMALL)
    assert result.returncode == 1
    assert "already" in result.stderr
    assert (results / "results.csv").read_bytes() == before


@pytest.mark.parametrize("option", ["--sizes", "--processes", "--repeats"])
@pytest.mark.parametrize("value", ["0", "x", "-1", ""])
def test_invalid_settings(tmp_path, option, value):
    result = run("run", tmp_path / "results", f"{option}={value}")
    assert result.returncode == 2
    assert option in result.stderr
