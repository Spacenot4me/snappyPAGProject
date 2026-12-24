"""The .sz file depends on the input and the chunk size, and on nothing else."""

import pytest
from helpers import RANKS, mixed, succeed

SIZE = 3_000_000


@pytest.mark.parametrize("chunk_kib", [1, 16, 32, 64])
def test_same_file_for_every_process_count_and_batch(tmp_path, chunk_kib):
    source = tmp_path / "input"
    source.write_bytes(mixed(SIZE))
    expected = None
    for ranks in RANKS:
        for batch in (1, 7, 16) if chunk_kib > 1 else (64,):
            packed = tmp_path / f"{ranks}_{batch}.sz"
            succeed(
                ranks,
                "compress",
                source,
                packed,
                "--chunk-size",
                chunk_kib,
                "--batch",
                batch,
            )
            expected = expected or packed.read_bytes()
            assert packed.read_bytes() == expected, (ranks, batch)


def test_same_file_on_every_run(tmp_path):
    source = tmp_path / "input"
    source.write_bytes(mixed(SIZE, seed=5))
    files = []
    for i in range(10):
        packed = tmp_path / f"{i}.sz"
        succeed(4, "compress", source, packed, "--batch", 1)
        files.append(packed.read_bytes())
    assert all(f == files[0] for f in files)


def test_chunk_size_limits_the_data_in_each_frame(tmp_path):
    source = tmp_path / "input"
    source.write_bytes(bytes(100 * 1024))
    counts = {}
    for chunk_kib in (1, 16, 32, 64):
        packed = tmp_path / f"{chunk_kib}.sz"
        succeed(2, "compress", source, packed, "--chunk-size", chunk_kib)
        data = packed.read_bytes()
        position, frames = 10, 0
        while position < len(data):
            position += 4 + int.from_bytes(data[position + 1 : position + 4], "little")
            frames += 1
        counts[chunk_kib] = frames
    assert counts == {1: 100, 16: 7, 32: 4, 64: 2}
