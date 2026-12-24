"""Shared helpers for the web tests. The real program does the work."""

import os
import random
import socket
import subprocess
import sys
import time
import urllib.error
import urllib.request
from pathlib import Path

import pytest

PARALLEL = Path(__file__).resolve().parents[2]
sys.path[:0] = [str(PARALLEL / "tools"), str(PARALLEL / "web")]
BUILD = Path(os.environ.get("PSNAPPY_BUILD", PARALLEL.parent / "build" / "parallel"))
os.environ.setdefault("PSNAPPY_BIN", str(BUILD / "bin" / "psnappy"))


class Client:
    """Talks to the server like the page does."""

    def __init__(self, app, folder):
        self.app = app
        self.folder = folder
        self.http = app.test_client()

    def start(self, operation, data, name="notes.txt", **settings):
        query = {"operation": operation, "name": name, **settings}
        return self.http.post("/api/jobs", query_string=query, data=data)

    def wait(self, response, timeout=120):
        assert response.status_code == 202, response.get_json()
        address = f"/api/jobs/{response.get_json()['id']}"
        end = time.monotonic() + timeout
        while time.monotonic() < end:
            job = self.http.get(address).get_json()
            if job["state"] != "running":
                return job
            time.sleep(0.05)
        raise TimeoutError(address)

    def run(self, *args, **kwargs):
        return self.wait(self.start(*args, **kwargs))

    def download(self, job):
        return self.http.get(f"/api/jobs/{job['id']}/file")

    def files(self):
        """All files that the server currently keeps."""
        return sorted(p.name for p in self.folder.rglob("*") if p.is_file())


@pytest.fixture
def make_client(tmp_path):
    from server import create_app

    def make(**options):
        folder = tmp_path / "server"
        folder.mkdir()
        return Client(create_app(folder, **options), folder)

    return make


@pytest.fixture
def client(make_client):
    return make_client()


@pytest.fixture
def text():
    rng = random.Random(4)
    return "".join(
        f"line {rng.randrange(9999)} of a log\n" for _ in range(40_000)
    ).encode()


class Server:
    """The server as the user starts it, in a process of its own."""

    def __init__(self, folder):
        self.folder = folder
        with socket.socket() as s:
            s.bind(("127.0.0.1", 0))
            self.port = s.getsockname()[1]
        self.address = f"http://127.0.0.1:{self.port}"
        self.process = subprocess.Popen(
            [sys.executable, PARALLEL / "web" / "server.py", "--port", str(self.port)],
            env={**os.environ, "TMPDIR": str(folder)},
            stdout=subprocess.DEVNULL,
            stderr=subprocess.DEVNULL,
        )
        for _ in range(200):
            if self.process.poll() is not None:
                break
            try:
                urllib.request.urlopen(self.address, timeout=5).close()
                return
            except urllib.error.URLError:
                time.sleep(0.1)
        self.process.kill()
        raise RuntimeError("the server did not start")

    def upload(self, data):
        address = f"{self.address}/api/jobs?operation=compress&name=a&processes=1"
        return urllib.request.Request(address, data=data, method="POST")


@pytest.fixture
def server(tmp_path):
    folder = tmp_path / "temporary"
    folder.mkdir()
    server = Server(folder)
    yield server
    server.process.terminate()
    server.process.wait(timeout=20)
