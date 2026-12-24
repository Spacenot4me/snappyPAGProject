#!/usr/bin/env python3
"""Checks the Docker version from the outside, like a user (NFR-1, NFR-4).

Needs only Docker and Python, so it also runs on Windows:
    python parallel/tests/docker/check_docker.py
"""

import json
import os
import subprocess
import sys
import tempfile
import time
import urllib.error
import urllib.request
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
PORT = "18080"
ADDRESS = f"http://127.0.0.1:{PORT}"
# A project name of its own keeps a container that the user runs untouched.
COMPOSE = ["docker", "compose", "-p", "psnappy-check", "-f", "parallel/compose.yaml"]
DATA = b"".join(b"line %d of a log\n" % (i * i % 10007) for i in range(400_000))


def compose(*arguments, capture=True):
    result = subprocess.run(
        [*COMPOSE, *arguments],
        cwd=ROOT,
        env={**os.environ, "PSNAPPY_PORT": PORT},
        check=False,
        text=True,
        stdout=subprocess.PIPE if capture else None,
        stderr=subprocess.PIPE if capture else None,
    )
    if result.returncode != 0:
        raise RuntimeError(f"{' '.join(arguments)}\n{result.stderr or ''}")
    return result


def request(path, data=None, headers=None):
    call = urllib.request.Request(ADDRESS + path, data=data, headers=headers or {})
    with urllib.request.urlopen(call, timeout=60) as response:
        return response.read()


def wait_for_page():
    for _ in range(120):
        try:
            return request("/")
        except (urllib.error.URLError, ConnectionError):
            time.sleep(0.5)
    raise RuntimeError("the page does not answer")


def run_job(operation, name, data):
    query = f"/api/jobs?operation={operation}&name={name}&processes=2"
    job = json.loads(request(query, data))
    while job["state"] == "running":
        time.sleep(0.1)
        job = json.loads(request(f"/api/jobs/{job['id']}"))
    assert job["state"] == "done", job
    return request(f"/api/jobs/{job['id']}/file")


def check_page():
    assert b"Parallel Snappy" in wait_for_page()


def check_round_trip_in_the_page():
    packed = run_job("compress", "a.txt", DATA)
    assert len(packed) < len(DATA)
    assert run_job("decompress", "a.txt.sz", packed) == DATA


def check_port_is_local():
    container = compose("ps", "-q", "psnappy").stdout.strip()
    text = subprocess.run(
        ["docker", "inspect", container], check=True, capture_output=True, text=True
    ).stdout
    published = json.loads(text)[0]["NetworkSettings"]["Ports"]
    hosts = {entry["HostIp"] for ports in published.values() for entry in ports or []}
    assert hosts == {"127.0.0.1"}, hosts


def check_other_websites_are_refused():
    try:
        request("/", headers={"Host": "example.com"})
    except urllib.error.HTTPError as error:
        assert error.code == 403, error.code
    else:
        raise AssertionError("the request was accepted")


def check_user_is_not_root():
    assert compose("exec", "-T", "psnappy", "id", "-u").stdout.strip() != "0"


def check_command_line():
    with tempfile.TemporaryDirectory() as folder:
        Path(folder, "a.txt").write_bytes(DATA)
        run = ["run", "--rm", "-T", "-v", f"{folder}:/data"]
        if hasattr(os, "getuid"):
            run += ["--user", f"{os.getuid()}:{os.getgid()}"]
        run += ["psnappy", "psnappy-run", "-n", "3"]
        result = compose(*run, "compress", "/data/a.txt", "/data/a.sz")
        assert "op=compress ranks=3" in result.stdout, result.stdout
        assert "Read -1" not in result.stderr, result.stderr
        compose(*run, "decompress", "/data/a.sz", "/data/b.txt")
        assert Path(folder, "b.txt").read_bytes() == DATA


def check_benchmark():
    with tempfile.TemporaryDirectory() as folder:
        run = ["run", "--rm", "-T", "-v", f"{folder}:/data"]
        if hasattr(os, "getuid"):
            run += ["--user", f"{os.getuid()}:{os.getgid()}"]
        sizes = ["--sizes", "1,2", "--processes", "1,2", "--repeats", "1"]
        compose(*run, "psnappy", "psnappy-bench", "run", "/data/results", *sizes)
        assert Path(folder, "results", "results.csv").exists()
        assert any(Path(folder, "results").glob("scalability*.png"))
        system = json.loads(Path(folder, "results", "system.json").read_text())
        assert "Docker" in system["environment"]


def check_stops_quickly():
    """Docker kills a container that ignores the stop signal after 10 seconds."""
    start = time.monotonic()
    compose("stop")
    assert time.monotonic() - start < 8


CHECKS = [
    check_page,
    check_round_trip_in_the_page,
    check_port_is_local,
    check_other_websites_are_refused,
    check_user_is_not_root,
    check_command_line,
    check_benchmark,
    check_stops_quickly,
]


def main():
    failed = 0
    try:
        compose("up", "--build", "--detach", capture=False)
        for check in CHECKS:
            try:
                check()
                print(f"passed  {check.__name__}", flush=True)
            except (AssertionError, RuntimeError, OSError) as error:
                failed += 1
                print(f"FAILED  {check.__name__}: {error}", flush=True)
    except RuntimeError as error:
        print(f"FAILED  start: {error}")
        return 1
    finally:
        subprocess.run([*COMPOSE, "down", "--volumes"], cwd=ROOT, check=False)
    print(f"{len(CHECKS) - failed} of {len(CHECKS)} checks passed")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
