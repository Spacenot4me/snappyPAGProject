"""Bad input gives an error and exit code 1, never a result and never a hang."""

import pytest
from helpers import CHUNK, RANKS, TESTDATA, mixed, mpi, succeed


def expect_rejection(tmp_path, ranks, operation, source, *words):
    output = tmp_path / "result"
    before = set(tmp_path.iterdir())
    result = mpi(ranks, operation, source, output, "--batch", 1, timeout=60)
    assert result.returncode == 1, result
    assert result.stderr.startswith("psnappy: error: "), result.stderr
    assert result.stderr.count("\n") == 1, result.stderr
    for word in words:
        assert word in result.stderr
    assert result.stdout == ""
    assert set(tmp_path.iterdir()) == before, "a file was left behind"


@pytest.fixture
def packed(tmp_path):
    source, packed = tmp_path / "input", tmp_path / "input.sz"
    source.write_bytes(mixed(12 * CHUNK))
    succeed(2, "compress", source, packed)
    return packed


def frame_positions(data):
    positions, position = [], 10
    while position < len(data):
        positions.append(position)
        position += 4 + int.from_bytes(data[position + 1 : position + 4], "little")
    return positions


@pytest.mark.parametrize("ranks", RANKS)
def test_changed_byte_in_the_frame_of_any_rank(tmp_path, packed, ranks):
    data = packed.read_bytes()
    # With one chunk per batch, frame i belongs to rank i mod ranks.
    for frame in (0, 1, 2, 11):
        position = frame_positions(data)[frame]
        damaged = bytearray(data)
        damaged[position + 4] ^= 0x55  # In the checksum.
        packed.write_bytes(damaged)
        expect_rejection(
            tmp_path, ranks, "decompress", packed, f"byte {position} ", "input.sz"
        )


@pytest.mark.parametrize("ranks", [1, 4])
def test_changed_byte_in_the_data(tmp_path, packed, ranks):
    data = packed.read_bytes()
    for position in (100, len(data) // 2, len(data) - 1):
        damaged = bytearray(data)
        damaged[position] ^= 0x55
        packed.write_bytes(damaged)
        expect_rejection(tmp_path, ranks, "decompress", packed, "input.sz")


@pytest.mark.parametrize("ranks", [1, 4])
def test_cut_file(tmp_path, packed, ranks):
    data = packed.read_bytes()
    last = frame_positions(data)[-1]
    for size in (len(data) - 1, last + 2):
        packed.write_bytes(data[:size])
        expect_rejection(
            tmp_path, ranks, "decompress", packed, f"incomplete frame at byte {last}"
        )


@pytest.mark.parametrize("ranks", [1, 4])
def test_wrong_format(tmp_path, ranks):
    empty = tmp_path / "empty"
    empty.write_bytes(b"")
    reserved = tmp_path / "reserved.sz"
    reserved.write_bytes(b"\xff\x06\x00\x00sNaPpY\x02\x00\x00\x00")
    for source in (empty, TESTDATA / "urls.10K", TESTDATA / "baddata1.snappy"):
        expect_rejection(tmp_path, ranks, "decompress", source, "not a Snappy framed")
    expect_rejection(tmp_path, ranks, "decompress", reserved, "unsupported frame type")


@pytest.mark.parametrize("operation", ["compress", "decompress"])
def test_missing_input_and_directory(tmp_path, operation):
    folder = tmp_path / "folder"
    folder.mkdir()
    for ranks in (1, 4):
        expect_rejection(
            tmp_path, ranks, operation, tmp_path / "none", "none", "No such file"
        )
        expect_rejection(tmp_path, ranks, operation, folder, "folder", "not a file")


def test_output_folder_does_not_exist(tmp_path):
    result = mpi(3, "compress", TESTDATA / "urls.10K", tmp_path / "none" / "out")
    assert result.returncode == 1
    assert "No such file" in result.stderr


def test_invalid_settings_give_exit_code_2(tmp_path):
    output = tmp_path / "out"
    for args in (
        ["compress", TESTDATA / "urls.10K", output, "--chunk-size", 65],
        ["decompress", TESTDATA / "urls.10K", output, "--chunk-size", 64],
        ["compress", TESTDATA / "urls.10K", output, "--batch", 0],
        ["squeeze", TESTDATA / "urls.10K", output],
        [],
    ):
        result = mpi(3, *args)
        assert result.returncode == 2
        assert result.stderr.startswith("psnappy: error: ")
        assert result.stderr.count("psnappy: error: ") == 1
        assert not output.exists()
