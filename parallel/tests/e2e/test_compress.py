"""Compressed files must be valid for an independent Snappy implementation."""

import cramjam
import pytest
from helpers import CHUNK, RANKS, edge_cases, noise, succeed


@pytest.mark.parametrize("ranks", RANKS)
def test_independent_library_reads_our_files(tmp_path, ranks):
    for name, data in edge_cases().items():
        source, packed = tmp_path / name, tmp_path / f"{name}.sz"
        source.write_bytes(data)
        succeed(ranks, "compress", source, packed)
        assert bytes(cramjam.snappy.decompress(packed.read_bytes())) == data, name


def test_empty_file_becomes_only_the_stream_identifier(tmp_path):
    source, packed = tmp_path / "empty", tmp_path / "empty.sz"
    source.write_bytes(b"")
    succeed(3, "compress", source, packed)
    assert packed.read_bytes() == b"\xff\x06\x00\x00sNaPpY"


def test_incompressible_data_grows_by_the_headers_only(tmp_path):
    source, packed = tmp_path / "noise", tmp_path / "noise.sz"
    source.write_bytes(noise(10 * CHUNK))
    succeed(3, "compress", source, packed)
    assert packed.stat().st_size == 10 * CHUNK + 10 * 8 + 10
