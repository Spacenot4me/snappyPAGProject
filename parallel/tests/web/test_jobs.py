"""Upload, status and download, without a browser."""

import os

import cramjam
import pytest


def test_settings_describe_this_computer(client):
    settings = client.http.get("/api/settings").get_json()
    assert 1 <= settings["default_processes"] <= settings["max_processes"]
    assert settings["max_processes"] == len(os.sched_getaffinity(0))
    assert settings["max_upload_bytes"] == 2**30
    assert settings["default_chunk_kib"] == settings["max_chunk_kib"] == 64
    assert settings["default_batch"] == 16
    assert settings["max_batch"] == 4096


def test_round_trip(client, text):
    job = client.run("compress", text, processes=2, chunk_kib=32, batch=4)
    assert job["state"] == "done", job
    result = job["result"]
    assert result["ranks"] == 2
    assert result["chunk_kib"] == 32
    assert result["batch"] == 4
    assert result["in_bytes"] == len(text)
    assert result["elapsed_s"] > 0
    assert result["mib_per_s"] > 0
    download = client.download(job)
    assert download.status_code == 200
    assert "notes.txt.sz" in download.headers["Content-Disposition"]
    packed = download.data
    assert len(packed) == result["out_bytes"]
    assert bytes(cramjam.snappy.decompress(packed)) == text

    job = client.run("decompress", packed, name="notes.txt.sz", processes=3)
    assert job["state"] == "done", job
    download = client.download(job)
    assert "notes.txt" in download.headers["Content-Disposition"]
    assert ".sz" not in download.headers["Content-Disposition"]
    assert download.data == text


def test_default_settings(client, text):
    job = client.run("compress", text)
    assert job["state"] == "done", job
    settings = client.http.get("/api/settings").get_json()
    assert job["result"]["ranks"] == settings["default_processes"]
    assert job["result"]["chunk_kib"] == 64
    assert job["result"]["batch"] == 16


def test_empty_file(client):
    job = client.run("compress", b"", processes=2)
    assert job["state"] == "done", job
    packed = client.download(job).data
    job = client.run("decompress", packed, name="x.sz", processes=2)
    assert client.download(job).data == b""


def test_program_errors_are_shown_with_the_name_of_the_upload(client, text):
    job = client.run("decompress", text, name="holiday.jpg", processes=2)
    assert job["state"] == "failed"
    assert "holiday.jpg" in job["error"]
    assert "not a Snappy framed (.sz) file" in job["error"]
    assert str(client.folder) not in job["error"]
    assert client.download(job).status_code == 404


@pytest.mark.parametrize(
    ("setting", "values"),
    [
        ("operation", ["", "delete"]),
        ("processes", ["0", "-1", "x", "100000", "1.5"]),
        ("chunk_kib", ["0", "65", "x"]),
        ("batch", ["0", "4097", "x"]),
    ],
)
def test_invalid_settings(client, setting, values):
    for value in values:
        query = {"operation": "compress", "name": "a", setting: value}
        response = client.http.post("/api/jobs", query_string=query, data=b"abc")
        assert response.status_code == 400, value
        assert setting in response.get_json()["error"]
    assert client.files() == []


def test_unknown_job(client):
    assert client.http.get("/api/jobs/none").status_code == 404
    assert client.http.get("/api/jobs/none/file").status_code == 404
