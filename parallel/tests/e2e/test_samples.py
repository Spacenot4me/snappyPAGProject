"""Benchmark files are reproducible and behave as their names say."""

import cramjam
import pytest
from psnappy_tools.samples import write_sample

MIB = 2**20


@pytest.mark.parametrize("kind", ["text", "random"])
def test_size_and_content_depend_only_on_the_arguments(tmp_path, kind):
    first, second, other = (tmp_path / n for n in ("first", "second", "other"))
    for size in (0, 1, 3 * MIB + 7):
        write_sample(first, kind, size)
        write_sample(second, kind, size)
        assert first.stat().st_size == size
        assert first.read_bytes() == second.read_bytes()
    write_sample(other, kind, 3 * MIB + 7, seed=2)
    assert other.read_bytes() != first.read_bytes()


def test_text_compresses_and_random_data_does_not(tmp_path):
    ratios = {}
    for kind in ("text", "random"):
        path = tmp_path / kind
        write_sample(path, kind, 4 * MIB)
        data = path.read_bytes()
        ratios[kind] = len(cramjam.snappy.compress(data)) / len(data)
    assert 0.3 < ratios["text"] < 0.8
    assert ratios["random"] >= 1


def test_text_consists_of_readable_lines(tmp_path):
    path = tmp_path / "text"
    write_sample(path, "text", MIB)
    assert path.read_bytes().isascii()
    assert path.read_bytes().count(b"\n") > 1000


def test_large_samples_do_not_repeat_within_64_mib(tmp_path):
    path = tmp_path / "text"
    write_sample(path, "text", 40 * MIB)
    data = path.read_bytes()
    chunks = {data[i : i + 65536] for i in range(0, len(data), 65536)}
    assert len(chunks) == 640


def test_unknown_kind(tmp_path):
    with pytest.raises(ValueError, match="music"):
        write_sample(tmp_path / "x", "music", 1)
