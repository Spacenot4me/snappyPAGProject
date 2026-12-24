"""Pipes as input must not make the program wait for ever."""

import os

import pytest
from helpers import mpi


@pytest.mark.parametrize("operation", ["compress", "decompress"])
@pytest.mark.parametrize("ranks", [1, 3])
def test_pipe_as_input(tmp_path, operation, ranks):
    pipe = tmp_path / "pipe"
    os.mkfifo(pipe)
    result = mpi(ranks, operation, pipe, tmp_path / "out", timeout=20)
    assert result.returncode == 1
    assert "not a file" in result.stderr
    assert [p.name for p in tmp_path.iterdir()] == ["pipe"]
