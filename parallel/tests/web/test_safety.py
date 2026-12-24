"""Limits, clean-up and protection against other websites (NFR-4)."""

import os
import signal
import subprocess
import time
import urllib.request
from pathlib import Path

import pytest


def test_too_large_upload(make_client):
    client = make_client(max_upload=1000)
    assert client.start("compress", bytes(1001)).status_code == 413
    assert client.files() == []
    assert client.run("compress", bytes(1000))["state"] == "done"


def test_one_gib_is_the_limit(client):
    """Only the announced length is checked, so nothing large is sent."""
    response = client.http.post(
        "/api/jobs",
        query_string={"operation": "compress", "name": "a"},
        environ_overrides={"CONTENT_LENGTH": str(2**30 + 1)},
    )
    assert response.status_code == 413
    assert "1 GiB" in response.get_json()["error"]


@pytest.fixture
def slow_program(tmp_path, monkeypatch):
    """Waits for a file named "go" and then runs the real program."""
    script = tmp_path / "slow"
    real = os.environ["PSNAPPY_BIN"]
    script.write_text(
        f'#!/bin/sh\nwhile [ ! -e "{tmp_path}/go" ]; do sleep 0.05; done\n'
        f'exec "{real}" "$@"\n'
    )
    script.chmod(0o755)
    monkeypatch.setenv("PSNAPPY_BIN", str(script))
    return tmp_path / "go"


def test_only_one_job_at_a_time(client, text, slow_program):
    first = client.start("compress", text, processes=1)
    assert first.status_code == 202
    second = client.start("compress", text, processes=1)
    assert second.status_code == 409
    assert "running" in second.get_json()["error"]
    assert client.http.post("/api/benchmark").status_code == 409
    slow_program.touch()
    assert client.wait(first)["state"] == "done"
    assert client.run("compress", text, processes=1)["state"] == "done"


def test_uploads_and_old_results_are_deleted(client, text):
    first = client.run("compress", text, processes=1)
    assert len(client.files()) == 1, "only the result is kept"
    second = client.run("compress", text[:1000], processes=1)
    assert len(client.files()) == 1
    assert client.download(first).status_code == 404
    assert client.download(second).status_code == 200
    client.run("decompress", b"damaged", processes=1)
    assert client.files() == []


@pytest.mark.parametrize(
    "name",
    ["../../etc/passwd", "a/b", "..", "", "x\r\ny: z", '"; rm -rf ~', "č 中.txt"],
)
def test_strange_file_names(client, text, name):
    job = client.run("compress", text, name=name, processes=1)
    assert job["state"] == "done", job
    download = client.download(job)
    assert download.status_code == 200
    header = download.headers["Content-Disposition"]
    assert header.startswith("attachment")
    assert "/" not in header.replace("%2F", "/")
    assert "\n" not in header
    assert all(client.folder in p.parents for p in client.folder.rglob("*"))


def test_other_websites_are_refused(client, text):
    query = {"operation": "compress", "name": "a", "processes": 1}
    for headers in (
        {"Origin": "https://example.com"},
        {"Origin": "null"},
        {"Origin": "http://localhost:9999"},
        {"Host": "example.com"},
        {"Host": "localhost.example.com"},
    ):
        response = client.http.post(
            "/api/jobs", query_string=query, data=text, headers=headers
        )
        assert response.status_code == 403, headers
    assert client.http.get("/", headers={"Host": "example.com"}).status_code == 403
    for host in ("localhost:8080", "127.0.0.1:8080"):
        headers = {"Host": host, "Origin": f"http://{host}"}
        response = client.http.post(
            "/api/jobs", query_string=query, data=text, headers=headers
        )
        assert client.wait(response)["state"] == "done"


def test_page_only_loads_its_own_content(client):
    policy = client.http.get("/").headers["Content-Security-Policy"]
    assert "default-src 'self'" in policy


def listening_addresses(port):
    """Reads the kernel's list, because `ss` is not installed everywhere."""
    found = []
    for name in ("tcp", "tcp6"):
        table = Path("/proc/net", name)
        if not table.exists():
            continue  # IPv6 is switched off.
        for line in table.read_text().splitlines()[1:]:
            _, local, _, state, *_ = line.split()
            address, local_port = local.split(":")
            if state == "0A" and int(local_port, 16) == port:
                found.append(address)
    return found


def test_server_listens_on_the_local_address_only(server):
    assert listening_addresses(server.port) == ["0100007F"]


@pytest.mark.parametrize("number", [signal.SIGTERM, signal.SIGINT])
def test_results_are_deleted_when_the_server_stops(server, number):
    urllib.request.urlopen(server.upload(b"abc"), timeout=30).close()
    assert any(p.is_file() for p in server.folder.rglob("*"))
    server.process.send_signal(number)
    server.process.wait(timeout=20)
    assert not any(server.folder.iterdir())


def test_stopping_the_server_also_stops_a_running_job(slow_program, server):
    urllib.request.urlopen(server.upload(b"abc"), timeout=30).close()
    pattern = ["pgrep", "-f", str(slow_program.parent / "slow")]
    end = time.monotonic() + 10
    while subprocess.run(pattern, check=False, capture_output=True).returncode != 0:
        assert time.monotonic() < end, "the job did not start"
        time.sleep(0.05)
    server.process.send_signal(signal.SIGTERM)
    server.process.wait(timeout=20)
    while subprocess.run(pattern, check=False, capture_output=True).returncode == 0:
        assert time.monotonic() < end + 10, "the job still runs"
        time.sleep(0.05)
    assert not any(server.folder.iterdir())
