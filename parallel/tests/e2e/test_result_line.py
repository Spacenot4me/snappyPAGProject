"""The result line of specs.md, section 6.2, and the in-memory mode."""

import pytest
from helpers import mixed, succeed

KEYS = [
    "op",
    "ranks",
    "batch",
    "chunk_kib",
    "mode",
    "chunks",
    "in_bytes",
    "out_bytes",
    "elapsed_s",
    "mib_per_s",
    "index_s",
    "max_read_s",
    "max_codec_s",
    "rank0_comm_s",
    "rank0_write_s",
]


def parse(result):
    lines = result.stdout.splitlines()
    assert len(lines) == 1, result.stdout
    values = dict(pair.split("=") for pair in lines[0].split(" "))
    assert list(values) == KEYS
    return values


@pytest.fixture
def source(tmp_path):
    path = tmp_path / "input"
    path.write_bytes(mixed(20_000_000))
    return path


def check(values, original, stored_in, stored_out, **settings):
    for key, value in settings.items():
        assert values[key] == str(value), key
    assert int(values["in_bytes"]) == stored_in
    assert int(values["out_bytes"]) == stored_out
    elapsed = float(values["elapsed_s"])
    assert elapsed > 0
    speed = original / 2**20 / elapsed
    assert float(values["mib_per_s"]) == pytest.approx(speed, rel=0.01)
    for key in KEYS[10:]:
        assert float(values[key]) >= 0, key
    assert float(values["max_codec_s"]) > 0
    if values["mode"] == "file":
        parts = ("max_read_s", "rank0_comm_s", "rank0_write_s")
        assert all(0 < float(values[key]) <= elapsed for key in parts)
    else:
        assert float(values["max_read_s"]) == 0
        assert float(values["rank0_write_s"]) == 0
        assert 0 < float(values["rank0_comm_s"]) <= elapsed


@pytest.mark.parametrize("mode", ["file", "memory"])
def test_values_match_the_files(tmp_path, source, mode):
    packed, restored = tmp_path / "input.sz", tmp_path / "restored"
    extra = ["--in-memory"] if mode == "memory" else []
    size = source.stat().st_size

    result = succeed(3, "compress", source, packed, "--chunk-size", 32, *extra)
    small = packed.stat().st_size
    common = {"ranks": 3, "mode": mode, "chunks": 611}
    settings = {"op": "compress", "batch": 16, "chunk_kib": 32, "index_s": "0.000000"}
    check(parse(result), size, size, small, **common, **settings)

    result = succeed(3, "decompress", packed, restored, "--batch", 5, *extra)
    values = parse(result)
    settings = {"op": "decompress", "batch": 5, "chunk_kib": 0}
    check(values, size, small, size, **common, **settings)
    assert float(values["index_s"]) > 0
    assert restored.read_bytes() == source.read_bytes()


@pytest.mark.parametrize("ranks", [1, 2, 4, 8])
def test_in_memory_mode_writes_the_same_files(tmp_path, ranks):
    for size in (0, 1, 65536, 3_000_001):
        source = tmp_path / f"{size}"
        source.write_bytes(mixed(size))
        by_file, by_memory = tmp_path / f"{size}.sz", tmp_path / f"{size}.mem.sz"
        succeed(ranks, "compress", source, by_file)
        succeed(ranks, "compress", source, by_memory, "--in-memory")
        assert by_memory.read_bytes() == by_file.read_bytes()
        restored = tmp_path / f"{size}.out"
        succeed(ranks, "decompress", by_memory, restored, "--in-memory")
        assert restored.read_bytes() == source.read_bytes()
