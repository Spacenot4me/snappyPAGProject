"""Starts the MPI program with one process per physical core by default."""

import os
import shutil
import sys
from pathlib import Path

CPU_FOLDER = Path("/sys/devices/system/cpu")
BUILD_FOLDER = Path(__file__).resolve().parents[3] / "build" / "parallel" / "bin"


class LaunchError(Exception):
    """A setting is invalid or a program is missing."""


def read_layout():
    """Returns {logical processor: (package, core)} as Linux describes it."""
    layout = {}
    for folder in CPU_FOLDER.glob("cpu[0-9]*"):
        try:
            package = int((folder / "topology/physical_package_id").read_text())
            core = int((folder / "topology/core_id").read_text())
        except OSError:
            continue  # Switched off, or not described on this system.
        layout[int(folder.name[3:])] = (package, core)
    return layout


def count_cores(layout, allowed=None):
    """Counts physical cores among the allowed logical processors."""
    allowed = set(layout) if allowed is None else set(allowed)
    known = {layout[cpu] for cpu in allowed if cpu in layout}
    return len(known) or len(allowed)


def physical_cores():
    return count_cores(read_layout(), os.sched_getaffinity(0))


def find_program():
    configured = os.environ.get("PSNAPPY_BIN")
    if configured:
        return configured
    built = BUILD_FOLDER / "psnappy"
    if built.exists():
        return str(built)
    installed = shutil.which("psnappy")
    if installed:
        return installed
    raise LaunchError("the psnappy program is missing, build it first")


def build_command(arguments, ranks=None):
    """Returns the argument list that runs psnappy on `ranks` processes."""
    if shutil.which("mpirun") is None:
        raise LaunchError("mpirun is missing, install Open MPI first")
    return [
        "mpirun",
        # Hides Open MPI's own text after an error that psnappy has explained.
        "--quiet",
        # Allows more processes than cores. The system may move processes freely.
        "--oversubscribe",
        "--bind-to",
        "none",
        "-n",
        str(ranks or physical_cores()),
        find_program(),
        *map(str, arguments),
    ]


def split_ranks(arguments):
    """Separates the -n option from the arguments for psnappy."""
    rest = []
    ranks = None
    i = 0
    while i < len(arguments):
        if arguments[i] == "--":
            rest += arguments[i:]
            break
        if arguments[i] == "-n":
            i += 1
            value = arguments[i] if i < len(arguments) else ""
            if not (value.isascii() and value.isdigit() and int(value) > 0):
                raise LaunchError("-n must be a whole number of at least 1")
            ranks = int(value)
        else:
            rest.append(arguments[i])
        i += 1
    return ranks, rest


def main():
    try:
        ranks, arguments = split_ranks(sys.argv[1:])
        command = build_command(arguments, ranks)
    except LaunchError as error:
        print(f"psnappy: error: {error}", file=sys.stderr)
        return 2
    os.execvp(command[0], command)
