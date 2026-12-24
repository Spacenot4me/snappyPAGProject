"""Reads valid .sz files that this program did not write."""

import cramjam
import pytest
from helpers import CHUNK, edge_cases, mixed, noise, succeed, text


@pytest.mark.parametrize("ranks", [1, 3, 8])
def test_reads_files_of_the_independent_library(tmp_path, ranks):
    for name, data in edge_cases().items():
        packed, restored = tmp_path / f"{name}.sz", tmp_path / f"{name}.out"
        packed.write_bytes(
            bytes(cramjam.snappy.compress(data)) or b"\xff\x06\x00\x00sNaPpY"
        )
        succeed(ranks, "decompress", packed, restored, "--batch", 3)
        assert restored.read_bytes() == data, name


@pytest.mark.parametrize("ranks", [1, 3])
def test_reads_joined_files_with_padding_and_skippable_frames(tmp_path, ranks):
    parts = [text(CHUNK * 3 + 5), noise(CHUNK), mixed(CHUNK * 4)]
    padding = b"\xfe" + (5000).to_bytes(3, "little") + bytes(5000)
    skippable = b"\x80\x03\x00\x00abc" + b"\xfd\x00\x00\x00"
    packed, restored = tmp_path / "joined.sz", tmp_path / "joined.out"
    stream = b""
    for part in parts:
        first, rest = split_first_frame(bytes(cramjam.snappy.compress(part)))
        stream += first + padding + skippable + rest + padding
    packed.write_bytes(stream)
    succeed(ranks, "decompress", packed, restored, "--batch", 2)
    assert restored.read_bytes() == b"".join(parts)


def split_first_frame(data):
    """Splits after the stream identifier and the first data frame."""
    end = 14 + int.from_bytes(data[11:14], "little")
    return data[:end], data[end:]
