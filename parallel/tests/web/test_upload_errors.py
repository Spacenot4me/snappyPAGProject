"""Uploads that do not arrive or cannot be saved."""

import errno
import shutil
import socket
import time
import urllib.request


def test_interrupted_upload_frees_the_page(server):
    """This happens when the page is closed or reloaded during an upload."""
    with socket.create_connection(("127.0.0.1", server.port), timeout=10) as s:
        s.sendall(
            b"POST /api/jobs?operation=compress&name=a&processes=1 HTTP/1.1\r\n"
            + f"Host: 127.0.0.1:{server.port}\r\n".encode()
            + b"Content-Length: 1000000\r\n\r\n"
            + b"x" * 5000
        )
        end = time.monotonic() + 10
        while not list(server.folder.rglob("input")):
            assert time.monotonic() < end, "the upload did not start"
            time.sleep(0.02)
    while list(server.folder.rglob("input")):
        assert time.monotonic() < end, "the partial upload was kept"
        time.sleep(0.02)
    with urllib.request.urlopen(server.upload(b"abc"), timeout=30) as response:
        assert response.status == 202


def test_full_disk_during_an_upload(client, text, monkeypatch):
    def fail(*_):
        raise OSError(errno.ENOSPC, "No space left on device")

    with monkeypatch.context() as patch:
        patch.setattr(shutil, "copyfileobj", fail)
        response = client.start("compress", text, processes=1)
    assert response.status_code == 507
    assert "No space left on device" in response.get_json()["error"]
    assert client.files() == []
    assert client.run("compress", text, processes=1)["state"] == "done"


def test_upload_of_unknown_size(client):
    response = client.http.post(
        "/api/jobs?operation=compress&name=a",
        data=b"abc",
        headers={"Transfer-Encoding": "chunked"},
    )
    assert response.status_code == 411
    assert "size" in response.get_json()["error"]
    assert client.files() == []
