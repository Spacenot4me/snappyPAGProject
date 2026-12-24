"""An existing output file is only replaced on request and only on success."""

import resource
import subprocess

import pytest
from helpers import BINARY, CHUNK, mpi, noise, succeed, text


@pytest.fixture
def source(tmp_path):
    path = tmp_path / "input"
    path.write_bytes(text(5 * CHUNK))
    return path


@pytest.mark.parametrize("operation", ["compress", "decompress"])
def test_existing_output_is_kept_without_force(tmp_path, source, operation):
    packed, output = tmp_path / "input.sz", tmp_path / "output"
    succeed(2, "compress", source, packed)
    output.write_bytes(b"precious")
    result = mpi(2, operation, packed if operation == "decompress" else source, output)
    assert result.returncode == 1
    assert "already exists" in result.stderr
    assert "--force" in result.stderr
    assert output.read_bytes() == b"precious"


def test_force_replaces_the_output(tmp_path, source):
    packed, output = tmp_path / "input.sz", tmp_path / "output"
    output.write_bytes(b"old")
    packed.write_bytes(b"old")
    succeed(2, "compress", source, packed, "--force")
    succeed(2, "decompress", packed, output, "--force")
    assert output.read_bytes() == source.read_bytes()


def test_failure_with_force_keeps_the_old_output(tmp_path, source):
    packed, output = tmp_path / "input.sz", tmp_path / "output"
    succeed(2, "compress", source, packed, "--batch", 1)
    packed.write_bytes(packed.read_bytes()[:-3] + b"bad")
    output.write_bytes(b"precious")
    result = mpi(3, "decompress", packed, output, "--force")
    assert result.returncode == 1
    assert output.read_bytes() == b"precious"
    assert {p.name for p in tmp_path.iterdir()} == {"input", "input.sz", "output"}


def test_input_and_output_must_differ_even_with_force(tmp_path, source):
    before = source.read_bytes()
    alias, hard = tmp_path / "alias", tmp_path / "hard"
    alias.symlink_to(source)
    hard.hardlink_to(source)
    for output in (source, alias, hard):
        result = mpi(2, "compress", source, output, "--force")
        assert result.returncode == 1
        assert "same file" in result.stderr
        assert source.read_bytes() == before


def test_output_must_be_a_regular_file(tmp_path, source):
    folder = tmp_path / "folder"
    folder.mkdir()
    for output in (folder, "/dev/null"):
        result = mpi(2, "compress", source, output, "--force")
        assert result.returncode == 1
        assert "not a file" in result.stderr


def test_write_failure_leaves_nothing_behind(tmp_path):
    """A file size limit stands in for a full disk."""
    source, output = tmp_path / "input", tmp_path / "output"
    source.write_bytes(noise(20 * CHUNK))
    limit = 10 * CHUNK
    result = subprocess.run(
        [str(BINARY), "compress", str(source), str(output)],
        check=False,
        capture_output=True,
        text=True,
        timeout=60,
        restore_signals=False,  # Python ignores SIGXFSZ, so write() returns an error.
        preexec_fn=lambda: resource.setrlimit(resource.RLIMIT_FSIZE, (limit, limit)),
    )
    assert result.returncode == 1, result
    assert "cannot write" in result.stderr
    assert [p.name for p in tmp_path.iterdir()] == ["input"]
