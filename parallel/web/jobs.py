"""Runs one job at a time in the background and keeps only its result."""

import contextlib
import os
import shutil
import signal
import subprocess
import threading
import time
import uuid
from pathlib import Path


class BusyError(Exception):
    """Another job is running."""


class Job:
    """One upload or benchmark. Only its own thread changes it after the start."""

    def __init__(self, root, name):
        self.id = uuid.uuid4().hex
        self.folder = Path(root) / self.id
        self.name = name
        self.state = "running"
        self.progress = ""
        self.result = {}
        self.error = ""
        self.graphs = []
        self.download_name = None
        self.folder.mkdir()

    @property
    def upload(self):
        return self.folder / "input"

    @property
    def output(self):
        return self.folder / "output"

    def describe(self):
        return {
            "id": self.id,
            "state": self.state,
            "progress": self.progress,
            "result": self.result,
            "error": self.error,
            "graphs": self.graphs,
        }


class Jobs:
    """Owns the only job, its files and its processes."""

    def __init__(self, root):
        self.root = Path(root)
        self.lock = threading.Lock()
        self.job = None
        self.process = None
        self.stopped = False

    def reserve(self, name):
        """Starts a new job and deletes the files of the previous one."""
        with self.lock:
            if self.stopped or (self.job and self.job.state == "running"):
                raise BusyError
            if self.job:
                shutil.rmtree(self.job.folder, ignore_errors=True)
            self.job = Job(self.root, name)
            return self.job

    def discard(self, job):
        """Forgets a job whose upload did not arrive completely."""
        with self.lock:
            shutil.rmtree(job.folder, ignore_errors=True)
            self.job = None

    def find(self, job_id):
        job = self.job
        return job if job and job.id == job_id else None

    def start(self, job, command, finish):
        """Runs `command`, then `finish(job, output)` when it succeeded."""
        threading.Thread(
            target=self._run, args=(job, command, finish), daemon=True
        ).start()

    def _run(self, job, command, finish):
        state = "failed"
        try:
            output, errors, code = self._execute(job, command)
            if code == 0:
                finish(job, output)
                state = "done"
            else:
                job.error = explain(errors, job)
        except Exception as error:  # noqa: BLE001 - shown to the user instead of lost
            job.error = f"the server could not run the job: {error}"
        job.upload.unlink(missing_ok=True)
        if state == "failed":
            shutil.rmtree(job.folder, ignore_errors=True)
        job.state = state  # Last, because readers rely on everything else then.

    def _execute(self, job, command):
        with self.lock:
            if self.stopped:
                raise BusyError
            process = self.process = subprocess.Popen(
                command,
                stdout=subprocess.PIPE,
                stderr=subprocess.PIPE,
                text=True,
                errors="replace",
                env={**os.environ, "TMPDIR": str(self.root)},
                # A group of its own, so that stop() reaches every process.
                start_new_session=True,
            )
        errors = []
        # The commands print little on standard output, so it cannot fill up
        # while this loop reads the other pipe.
        for line in process.stderr:
            errors.append(line.strip())
            job.progress = errors[-1]
        output = process.stdout.read()
        return output, errors, process.wait()

    def stop(self):
        """Ends a running job, so that its files can be deleted."""
        with self.lock:
            self.stopped = True
            process = self.process
        if process is None or process.returncode is not None:
            return  # The number of an ended process may belong to another one.
        with contextlib.suppress(ProcessLookupError):
            os.killpg(process.pid, signal.SIGTERM)
            for _ in range(100):
                process.poll()
                os.killpg(process.pid, 0)
                time.sleep(0.05)
            os.killpg(process.pid, signal.SIGKILL)


def explain(errors, job):
    """Returns the program's error line with the name that the user knows."""
    lines = [line for line in errors if ": error: " in line] or errors[-1:]
    text = lines[0].split(": error: ", 1)[-1] if lines else "the program failed"
    return text.replace(str(job.upload), job.name).replace(str(job.output), "result")
