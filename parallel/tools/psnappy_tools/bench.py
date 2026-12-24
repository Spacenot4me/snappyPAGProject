"""Measures psnappy and draws graphs. See specs.md, section 6.5."""

import argparse
import csv
import filecmp
import json
import os
import platform
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

from . import launcher, plot
from .samples import write_sample

DEFAULT_BATCH = 16


class BenchmarkError(Exception):
    """A run failed, so the measurements cannot be used."""


def run_psnappy(ranks, *arguments):
    """Runs the program once and returns the values of its result line."""
    code, output, errors = launcher.run(arguments, ranks)
    if code != 0:
        sys.stderr.write(output + errors)  # Everything that can help to explain it.
        reason = (errors.strip() or "psnappy printed no error").splitlines()[0]
        plural = "" if ranks == 1 else "es"
        raise BenchmarkError(
            f"{arguments[0]} with {ranks} process{plural} "
            f"failed with exit code {code}: {reason}"
        )
    return dict(pair.split("=", 1) for pair in output.split())


def free_bytes(folder):
    return shutil.disk_usage(folder).free


def check_space(folders, needed, keep_free):
    """Stops before a disk is full, which could break other programs."""
    for folder in folders:
        if free_bytes(folder) < needed + keep_free * 2**30:
            raise BenchmarkError(
                f"not enough free space at '{folder}': {needed / 2**30:.1f} GiB are "
                f"needed, and {keep_free} GiB must stay free (--keep-free)"
            )


def watched_folders(work, results):
    """Virtual disks of WSL 2 grow on drive C:, whose space they do not know."""
    windows = Path("/mnt/c")
    return [work, results] + ([windows] if windows.is_mount() else [])


def measure_file(folder, watched, kind, size_mib, settings, report):
    """Yields one row per run for one input file."""
    source, packed, output = (folder / n for n in ("input", "packed", "output"))
    # The input, the compressed file and one output.
    check_space(watched, 3 * size_mib * 2**20, settings["keep_free"])
    write_sample(source, kind, size_mib * 2**20)

    # Not measured: proves the round trip and fills the system's file cache.
    most = max(settings["processes"])
    run_psnappy(most, "compress", source, packed)
    run_psnappy(most, "decompress", packed, output)
    if not filecmp.cmp(source, output, shallow=False):
        raise BenchmarkError("the restored file differs from the original")

    cases = [(ranks, DEFAULT_BATCH) for ranks in settings["processes"]]
    if size_mib == max(settings["sizes"]):
        extra = [b for b in settings["batches"] if b != DEFAULT_BATCH]
        cases += [(most, batch) for batch in extra]

    # Repeats are the outer loop, so that a slow moment of the computer does not
    # hit all runs of one case.
    for repeat in range(1, settings["repeats"] + 1):
        report(f"{kind}, {size_mib} MiB, repeat {repeat} of {settings['repeats']}")
        check_space(watched, size_mib * 2**20, settings["keep_free"])
        for ranks, batch in cases:
            for mode in settings["modes"]:
                extra = ["--in-memory"] if mode == "memory" else []
                for op, file in (("compress", source), ("decompress", packed)):
                    # Linux writes a file that replaces another one to the disk
                    # at once. That slows this run and the next ones, and lets
                    # virtual disks grow.
                    output.unlink(missing_ok=True)
                    values = run_psnappy(
                        ranks, op, file, output, "--batch", batch, *extra
                    )
                    yield {
                        "kind": kind,
                        "size_mib": size_mib,
                        "repeat": repeat,
                        **values,
                    }
    for path in folder.iterdir():
        path.unlink()


def first_line(*command):
    try:
        result = subprocess.run(command, check=True, capture_output=True, text=True)
    except (OSError, subprocess.CalledProcessError):
        return "unknown"
    return (result.stdout.splitlines() or ["unknown"])[0]


def processor_name():
    for line in Path("/proc/cpuinfo").read_text().splitlines():
        if line.startswith("model name"):
            return line.split(":", 1)[1].strip()
    return platform.machine()


def environment():
    """Where the measurements ran, because virtual machines affect them."""
    names = []
    if Path("/.dockerenv").exists():
        names.append("Docker")
    if "microsoft" in platform.release().lower():
        names.append("WSL 2")
    return " in ".join(names) or "Linux"


def describe_system(settings):
    pages = os.sysconf("SC_PHYS_PAGES") * os.sysconf("SC_PAGE_SIZE")
    release = platform.freedesktop_os_release()
    return {
        "processor": processor_name(),
        "physical_cores": launcher.physical_cores(),
        "logical_processors": len(os.sched_getaffinity(0)),
        "memory_gib": round(pages / 2**30, 1),
        "operating_system": f"{release['PRETTY_NAME']}, Linux {platform.release()}",
        "environment": environment(),
        "open_mpi": first_line("mpirun", "--version"),
        "python": platform.python_version(),
        "program": launcher.find_program(),
        "settings": settings,
    }


def run_benchmark(folder, settings, work_folder=None, report=lambda text: None):
    """Measures everything, then saves the results and the graphs in `folder`."""
    results = folder / "results.csv"
    if results.exists():
        raise BenchmarkError(f"'{results}' already exists, choose another folder")
    folder.mkdir(parents=True, exist_ok=True)
    system = describe_system(settings)
    partial = folder / "results.partial.csv"
    rows = 0
    with (
        partial.open("w", newline="") as file,
        tempfile.TemporaryDirectory(prefix="psnappy-", dir=work_folder) as work,
    ):
        for kind in settings["kinds"]:
            for size_mib in settings["sizes"]:
                watched = watched_folders(Path(work), folder)
                case = measure_file(
                    Path(work), watched, kind, size_mib, settings, report
                )
                try:
                    for row in case:
                        if rows == 0:
                            writer = csv.DictWriter(file, list(row))
                            writer.writeheader()
                        writer.writerow(row)
                        rows += 1
                except BenchmarkError as error:
                    raise BenchmarkError(
                        f"{error} ({rows} earlier runs are in '{partial}')"
                    ) from error
    (folder / "system.json").write_text(json.dumps(system, indent=2) + "\n")
    partial.rename(results)  # Only complete results get the final name.
    return plot.draw(folder)


def numbers(text):
    values = sorted({int(part) for part in text.split(",")})
    if values[0] < 1:
        raise ValueError
    return values


def number(text):
    return numbers(str(int(text)))[0]


def names_from(allowed):
    def names(text):
        values = text.split(",")
        if not set(values) <= set(allowed):
            raise ValueError
        return list(dict.fromkeys(values))

    return names


def default_processes():
    """1, 2, 4, ... and the number of physical cores."""
    cores = launcher.physical_cores()
    return sorted({2**i for i in range(cores.bit_length())} | {cores})


def parse_arguments():
    parser = argparse.ArgumentParser(prog="psnappy-bench")
    commands = parser.add_subparsers(dest="command", required=True)
    run = commands.add_parser("run", help="measure and draw graphs")
    run.add_argument("folder", type=Path, help="new folder for the results")
    run.add_argument("--sizes", type=numbers, default=[16, 64, 256, 1024], help="MiB")
    run.add_argument("--kinds", type=names_from(plot.KINDS), default=list(plot.KINDS))
    run.add_argument("--modes", type=names_from(plot.MODES), default=list(plot.MODES))
    run.add_argument("--processes", type=numbers, default=default_processes())
    run.add_argument("--repeats", type=number, default=5)
    run.add_argument(
        "--batches",
        type=numbers,
        default=[1, 4, 16, 64, 256],
        help="batch sizes to compare on the largest file with the most processes",
    )
    run.add_argument("--work-folder", type=Path, help="place for temporary files")
    run.add_argument(
        "--keep-free",
        type=number,
        default=5,
        metavar="GIB",
        help="stop when a disk has less free space than this",
    )
    draw = commands.add_parser("plot", help="draw the graphs again")
    draw.add_argument("folder", type=Path, help="folder with results.csv")
    return parser.parse_args()


def main():
    arguments = parse_arguments()
    launcher.stop_on_signals()
    try:
        if arguments.command == "plot":
            paths = plot.draw(arguments.folder)
        else:
            keys = ("sizes", "kinds", "modes", "processes", "repeats", "batches")
            keys += ("keep_free",)
            paths = run_benchmark(
                arguments.folder,
                {key: getattr(arguments, key) for key in keys},
                arguments.work_folder,
                lambda text: print(text, file=sys.stderr, flush=True),
            )
    except (BenchmarkError, launcher.LaunchError, plot.PlotError, OSError) as error:
        print(f"psnappy-bench: error: {error}", file=sys.stderr)
        return 1
    for path in paths:
        print(path)
    return 0
