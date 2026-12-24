"""Starts the MPI program with one process per physical core by default."""

import os
import re
import shutil
import signal
import subprocess
import sys
from pathlib import Path

CPU_FOLDER = Path("/sys/devices/system/cpu")
BUILD_FOLDER = Path(__file__).resolve().parents[3] / "build" / "parallel" / "bin"


# Open MPI frames each of its own explanations with two dashed lines.
MPI_TEXT = re.compile(r"^-{40,}\n.*?^-{40,}\n", re.DOTALL | re.MULTILINE)


class LaunchError(Exception):
    """A program is missing."""


class SettingError(Exception):
    """A setting is invalid."""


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
        # Allows more processes than cores. The system may move processes freely.
        "--oversubscribe",
        "--bind-to",
        "none",
        "-n",
        str(ranks or physical_cores()),
        find_program(),
        *map(str, arguments),
    ]


def only_ended_slowly(output, errors):
    """Tells whether mpirun reports a failure although the job is complete.

    When a process ends, PMIx, a part of Open MPI, waits 2 seconds for mpirun. If the
    computer is too busy for that, mpirun says that the process ended improperly.
    psnappy prints its result line only when the output file is complete, and a
    process that crashes or returns an error gets a different message from mpirun.
    """
    return output.startswith("op=") and "exiting improperly" in errors


def judge(code, output, errors):
    """Returns the exit code and the error text for the user."""
    if code == 0:
        return 0, errors
    if only_ended_slowly(output, errors):
        return 0, ""
    if "psnappy: error: " in errors:
        # Open MPI's own text adds nothing to an error that psnappy has explained.
        return code, MPI_TEXT.sub("", errors).lstrip("\n")
    return code, f"psnappy: error: the program ended unexpectedly\n{errors}"


def run(arguments, ranks=None):
    """Runs psnappy and returns its exit code, output and error text."""
    process = subprocess.Popen(
        build_command(arguments, ranks),
        stdin=subprocess.DEVNULL,
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
        text=True,
        errors="replace",
        # A signal to our process group must not reach mpirun directly. It would then
        # get two, and the second one makes it leave its processes running.
        start_new_session=True,
    )
    try:
        output, errors = process.communicate()
    except BaseException:
        process.terminate()  # mpirun then ends all processes of the job.
        process.wait()
        raise
    code, errors = judge(process.returncode, output, errors)
    return code, output, errors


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
            # More digits are never useful, and int() refuses thousands of them.
            valid = value.isascii() and value.isdigit() and len(value) <= 9
            if not (valid and int(value) > 0):
                raise SettingError("-n must be a whole number of at least 1")
            ranks = int(value)
        else:
            rest.append(arguments[i])
        i += 1
    return ranks, rest


def stop_on_signals():
    """Turns signals into exceptions, so that running jobs and files are removed."""
    numbers = [signal.SIGTERM, signal.SIGINT]
    if signal.getsignal(signal.SIGHUP) != signal.SIG_IGN:  # Set by nohup.
        numbers.append(signal.SIGHUP)
    for number in numbers:
        signal.signal(number, lambda number, _: sys.exit(128 + number))


def main():
    stop_on_signals()
    try:
        ranks, arguments = split_ranks(sys.argv[1:])
        code, output, errors = run(arguments, ranks)
    except (LaunchError, SettingError) as error:
        print(f"psnappy: error: {error}", file=sys.stderr)
        return 2 if isinstance(error, SettingError) else 1
    sys.stderr.write(errors)
    try:
        print(output, end="", flush=True)
    except OSError as error:
        sys.stdout = None  # Python would try again at the end.
        print(f"psnappy: error: cannot print the result: {error}", file=sys.stderr)
        return 1
    return code
