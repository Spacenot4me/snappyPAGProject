"""Compress, decompress and compare with the original byte for byte."""

import pytest
from helpers import RANKS, edge_cases, mixed, succeed


@pytest.mark.parametrize("ranks", RANKS)
def test_edge_cases(tmp_path, ranks):
    for name, data in edge_cases().items():
        source, packed = tmp_path / name, tmp_path / f"{name}.sz"
        restored = tmp_path / f"{name}.out"
        source.write_bytes(data)
        succeed(ranks, "compress", source, packed)
        succeed(ranks, "decompress", packed, restored)
        assert restored.read_bytes() == data, name


@pytest.mark.parametrize("chunk_kib", [1, 16, 32, 64])
def test_chunk_and_batch_sizes(tmp_path, chunk_kib):
    data = mixed(2_000_000)
    source, packed = tmp_path / "input", tmp_path / "input.sz"
    source.write_bytes(data)
    succeed(3, "compress", source, packed, "--chunk-size", chunk_kib)
    for ranks in (1, 3, 4):
        for batch in (1, 5, 4096) if chunk_kib > 1 else (50, 4096):
            restored = tmp_path / f"{ranks}_{batch}.out"
            succeed(ranks, "decompress", packed, restored, "--batch", batch)
            assert restored.read_bytes() == data, (ranks, batch)
