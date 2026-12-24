"""Draws the graphs from results.csv. It never measures anything."""

import csv
from collections import defaultdict
from dataclasses import dataclass
from statistics import median

from matplotlib.figure import Figure
from matplotlib.ticker import FixedLocator, FuncFormatter, NullLocator, PercentFormatter

KINDS = ("text", "random")
MODES = ("file", "memory")
OPERATIONS = ("compress", "decompress")
TITLES = {"compress": "Compression", "decompress": "Decompression"}
KIND_NAMES = {"text": "text", "random": "random data"}
MODE_NAMES = {"file": "file to file", "memory": "in memory"}
DEFAULT_BATCH = 16

INK, MUTED, GRID = "#191919", "#666666", "#e4e4e4"
# Light to dark in one hue, because sizes and process counts have an order.
STEPS = ("#84b9f3", "#519ced", "#2370cd", "#1757ac", "#0e3d7e")
# Separate hues, because the phases have no order.
PHASES = (
    ("max_read_s", "Reading (slowest process)", "#257de0"),
    ("max_codec_s", "Snappy and checksums (slowest process)", "#f47230"),
    ("rank0_comm_s", "Process 0 receiving", "#00b894"),
    ("rank0_write_s", "Process 0 writing", "#f2a600"),
)


@dataclass(frozen=True)
class Summary:
    """The median of all repeats of one case."""

    op: str
    kind: str
    mode: str
    size_mib: int
    ranks: int
    batch: int
    seconds: float
    speedup: float | None
    efficiency: float | None
    phases: dict


def summarize(rows):
    groups = defaultdict(list)
    for r in rows:
        case = (r["op"], r["kind"], r["mode"], int(r["size_mib"]))
        groups[*case, int(r["ranks"]), int(r["batch"])].append(r)

    def middle(group, key):
        return median(float(r[key]) for r in group)

    summaries = []
    for (*case, ranks, batch), group in sorted(groups.items()):
        seconds = middle(group, "elapsed_s")
        alone = groups.get((*case, 1, batch))
        speedup = middle(alone, "elapsed_s") / seconds if alone else None
        efficiency = speedup / ranks if alone else None
        phases = {key: middle(group, key) for key, *_ in PHASES}
        summaries.append(
            Summary(*case, ranks, batch, seconds, speedup, efficiency, phases)
        )
    return summaries


def shades(count):
    """`count` steps of the ramp that keep its lightest and darkest colour."""
    if count == 1:
        return [STEPS[2]]
    last = len(STEPS) - 1
    return [STEPS[min(last, round(i * last / (count - 1)))] for i in range(count)]


def new_figure(title, height=4.2):
    figure = Figure(figsize=(9.6, height), layout="constrained")
    figure.suptitle(title, color=INK, fontsize=13, fontweight="bold")
    axes = figure.subplots(1, 2, sharey=True)
    for ax, op in zip(axes, OPERATIONS, strict=True):
        ax.set_title(TITLES[op], color=INK, fontsize=11)
        ax.grid(axis="y", color=GRID, linewidth=0.8)
        ax.set_axisbelow(True)
        ax.margins(y=0.08)
        ax.tick_params(which="both", colors=MUTED, labelsize=9, length=0)
        ax.tick_params(labelleft=True)
        for side in ("top", "right", "left"):
            ax.spines[side].set_visible(False)
        ax.spines["bottom"].set_color(GRID)
    return figure, axes


def label(ax, x, y):
    ax.set_xlabel(x, color=MUTED, fontsize=10)
    ax.set_ylabel(y, color=MUTED, fontsize=10)


def ordered_axis(ax, values, *, logarithmic):
    """Marks exactly the measured values on the x axis."""
    if logarithmic:
        ax.set_xscale("log", base=2)
    ax.xaxis.set_major_locator(FixedLocator(values))
    ax.xaxis.set_minor_locator(NullLocator())
    ax.set_xticklabels([str(v) for v in values])


def add_line(ax, x, y, name, color):
    ax.plot(x, y, color=color, linewidth=2, marker="o", markersize=6, label=name)


def add_legend(figure, ax, title):
    handles, names = ax.get_legend_handles_labels()
    if not handles:
        return
    legend = figure.legend(
        handles,
        names,
        title=title,
        loc="outside lower center",
        ncols=min(len(names), 6),
        frameon=False,
        fontsize=9,
        labelcolor=INK,
    )
    legend.get_title().set(color=MUTED, fontsize=9)


def draw_scalability(cases, where):
    figure, axes = new_figure(f"Speedup by number of processes, {where}")
    ranks = sorted({s.ranks for s in cases})
    sizes = sorted({s.size_mib for s in cases})
    for ax, op in zip(axes, OPERATIONS, strict=True):
        ax.plot(ranks, ranks, color=MUTED, linewidth=1, linestyle="--", label="Ideal")
        for size, color in zip(sizes, shades(len(sizes)), strict=True):
            line = [s for s in cases if s.op == op and s.size_mib == size and s.speedup]
            points = [s.ranks for s in line], [s.speedup for s in line]
            add_line(ax, *points, f"{size} MiB", color)
        ordered_axis(ax, ranks, logarithmic=False)
        ax.set_ylim(bottom=0)
        label(ax, "Number of processes", "Speedup (times faster than 1 process)")
    add_legend(figure, axes[0], "File size")
    return figure


def draw_by_size(cases, where, title, y_label, value, *, percent):
    figure, axes = new_figure(f"{title} by file size, {where}")
    ranks = sorted({s.ranks for s in cases})
    sizes = sorted({s.size_mib for s in cases})
    for ax, op in zip(axes, OPERATIONS, strict=True):
        for count, color in zip(ranks, shades(len(ranks)), strict=True):
            line = [s for s in cases if s.op == op and s.ranks == count and value(s)]
            points = [s.size_mib for s in line], [value(s) for s in line]
            add_line(ax, *points, str(count), color)
        ordered_axis(ax, sizes, logarithmic=True)
        if percent:
            ax.set_ylim(bottom=0)
            ax.yaxis.set_major_formatter(PercentFormatter(1.0))
        else:
            ax.set_yscale("log")
            ax.yaxis.set_major_formatter(FuncFormatter(lambda v, _: f"{v:g}"))
        label(ax, "File size (MiB)", y_label)
    add_legend(figure, axes[0], "Number of processes")
    return figure


def draw_batches(cases, where):
    figure, axes = new_figure(f"Time by batch size, {where}")
    batches = sorted({s.batch for s in cases})
    for ax, op in zip(axes, OPERATIONS, strict=True):
        line = [s for s in cases if s.op == op]
        add_line(ax, [s.batch for s in line], [s.seconds for s in line], "", STEPS[2])
        ordered_axis(ax, batches, logarithmic=True)
        ax.set_ylim(bottom=0)
        label(ax, "Batch size (chunks per message)", "Time (s)")
    return figure


def draw_phases(cases, where):
    """Side by side and not stacked, because phases of different processes overlap."""
    figure, axes = new_figure(f"Time per phase, {where}", height=4.6)
    ranks = sorted({s.ranks for s in cases})
    width = 0.8 / len(PHASES)
    for ax, op in zip(axes, OPERATIONS, strict=True):
        line = {s.ranks: s for s in cases if s.op == op}
        for i, (key, name, color) in enumerate(PHASES):
            x = [ranks.index(r) - 0.4 + width * (i + 0.5) for r in line]
            y = [s.phases[key] for s in line.values()]
            ax.bar(x, y, width * 0.88, color=color, label=name)
        ax.set_xticks(range(len(ranks)), [str(r) for r in ranks])
        label(ax, "Number of processes", "Time (s)")
    handles, names = axes[0].get_legend_handles_labels()
    figure.legend(
        handles,
        names,
        loc="outside lower center",
        ncols=2,
        frameon=False,
        fontsize=9,
        labelcolor=INK,
    )
    return figure


class PlotError(Exception):
    """There is nothing to draw."""


def make_figures(rows):
    """Returns {name: figure} for everything that the rows contain."""
    summaries = summarize(rows)
    largest = max(s.size_mib for s in summaries)
    figures = {}
    for kind in KINDS:
        for mode in MODES:
            chosen = [s for s in summaries if s.kind == kind and s.mode == mode]
            if not chosen:
                continue
            where = f"{KIND_NAMES[kind]}, {MODE_NAMES[mode]}"
            grid = [s for s in chosen if s.batch == DEFAULT_BATCH]
            tail = f"{kind}-{mode}"
            figures[f"scalability-{tail}"] = draw_scalability(grid, where)
            figures[f"performance-{tail}"] = draw_by_size(
                grid, where, "Time", "Time (s)", lambda s: s.seconds, percent=False
            )
            figures[f"efficiency-{tail}"] = draw_by_size(
                grid,
                where,
                "Efficiency",
                "Efficiency (% of ideal speedup)",
                lambda s: s.efficiency,
                percent=True,
            )
            big = [s for s in chosen if s.size_mib == largest]
            on_largest = f"{largest} MiB of {where}"
            figures[f"phases-{tail}"] = draw_phases(
                [s for s in big if s.batch == DEFAULT_BATCH], on_largest
            )
            most = max(s.ranks for s in big)
            sweep = [s for s in big if s.ranks == most]
            if len({s.batch for s in sweep}) > 1:
                title = f"{on_largest}, {most} processes"
                figures[f"batch-{tail}"] = draw_batches(sweep, title)
    return figures


def draw(folder):
    """Draws all graphs next to results.csv and returns their paths."""
    with (folder / "results.csv").open(newline="") as file:
        rows = list(csv.DictReader(file))
    if not rows:
        raise PlotError(f"'{file.name}' has no measurements")
    paths = []
    for name, figure in make_figures(rows).items():
        path = folder / f"{name}.png"
        figure.savefig(path, dpi=200, facecolor="white")
        paths.append(path)
    return paths
