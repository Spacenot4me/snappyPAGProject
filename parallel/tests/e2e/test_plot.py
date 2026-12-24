"""Graphs show medians, speedup and efficiency calculated from the CSV."""

import csv
import re

import pytest
from psnappy_tools import plot

FIELDS = ["op", "kind", "mode", "size_mib", "ranks", "batch", "repeat", "elapsed_s"]
PARTS = ["index_s", "max_read_s", "max_codec_s", "rank0_comm_s", "rank0_write_s"]


def row(op="compress", kind="text", mode="file", size=64, ranks=1, batch=16, **more):
    values = {
        "op": op,
        "kind": kind,
        "mode": mode,
        "size_mib": str(size),
        "ranks": str(ranks),
        "batch": str(batch),
        "repeat": "1",
        "elapsed_s": "1.0",
        **dict.fromkeys(PARTS, "0.1"),
    }
    return {**values, **{k: str(v) for k, v in more.items()}}


def test_median_speedup_and_efficiency_match_hand_calculation():
    times = {1: [8.0, 9.0, 100.0], 4: [3.1, 2.9, 3.0]}
    rows = [
        row(ranks=ranks, repeat=i, elapsed_s=t)
        for ranks, values in times.items()
        for i, t in enumerate(values)
    ]
    summary = {s.ranks: s for s in plot.summarize(rows)}
    assert summary[1].seconds == 9.0
    assert summary[1].speedup == 1.0
    assert summary[1].efficiency == 1.0
    assert summary[4].seconds == 3.0
    assert summary[4].speedup == pytest.approx(3.0)
    assert summary[4].efficiency == pytest.approx(0.75)


def test_compares_only_runs_with_the_same_settings():
    rows = [
        row(ranks=1, elapsed_s=10),
        row(ranks=1, elapsed_s=2, mode="memory"),
        row(ranks=1, elapsed_s=3, kind="random"),
        row(ranks=1, elapsed_s=4, op="decompress"),
        row(ranks=1, elapsed_s=5, size=16),
        row(ranks=2, elapsed_s=5),
        row(ranks=2, elapsed_s=1, batch=1),
    ]
    found = {(s.ranks, s.batch): s for s in plot.summarize(rows) if s.ranks == 2}
    assert found[2, 16].speedup == pytest.approx(2.0)
    assert found[2, 1].speedup is None  # No run with 1 process and this batch.


@pytest.fixture
def rows():
    return [
        row(op, kind, mode, size, ranks, elapsed_s=size / 100 / ranks**0.8)
        for op in ("compress", "decompress")
        for kind in ("text", "random")
        for mode in ("file", "memory")
        for size in (16, 64, 256)
        for ranks in (1, 2, 4)
    ] + [
        row(op, "text", "file", 256, 4, batch, elapsed_s=1 / batch)
        for op in ("compress", "decompress")
        for batch in (1, 4, 64)
    ]


def test_every_graph_has_title_labels_and_units(rows):
    figures = plot.make_figures(rows)
    names = " ".join(figures)
    for required in ("scalability", "performance", "efficiency", "batch", "phases"):
        assert required in names
    for name, figure in figures.items():
        assert figure.get_suptitle(), name
        for axes in figure.axes:
            assert axes.get_title(), name
            assert axes.get_xlabel(), name
            assert axes.get_ylabel(), name
            labels = axes.get_xlabel() + axes.get_ylabel()
            assert re.search(r"MiB|\(s\)|processes|%", labels), (name, labels)


def test_scalability_graph_shows_the_calculated_speedup(rows):
    figure = plot.make_figures(rows)["scalability-text-file"]
    compress = figure.axes[0]
    lines = {line.get_label(): line for line in compress.get_lines()}
    assert list(lines["64 MiB"].get_xdata()) == [1, 2, 4]
    assert lines["64 MiB"].get_ydata() == pytest.approx([1, 2**0.8, 4**0.8])


def test_plot_command_reads_the_csv(tmp_path, rows):
    with (tmp_path / "results.csv").open("w", newline="") as file:
        writer = csv.DictWriter(file, FIELDS + PARTS)
        writer.writeheader()
        writer.writerows(rows)
    paths = plot.draw(tmp_path)
    assert len(paths) == len(plot.make_figures(rows))
    for path in paths:
        assert path.read_bytes().startswith(b"\x89PNG")
