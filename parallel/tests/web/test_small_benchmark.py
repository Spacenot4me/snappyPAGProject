"""The small benchmark that the page can start (FR-17)."""

PNG = b"\x89PNG\r\n"


def test_benchmark_gives_graphs(client):
    job = client.wait(client.http.post("/api/benchmark"), timeout=300)
    assert job["state"] == "done", job
    names = " ".join(job["graphs"])
    for word in ("scalability", "performance", "efficiency"):
        assert word in names
    for name in job["graphs"]:
        response = client.http.get(f"/api/jobs/{job['id']}/graphs/{name}")
        assert response.status_code == 200
        assert response.mimetype == "image/png"
        assert response.data.startswith(PNG)
    for name in ("results.csv", "other.png", "..%2Fresults.csv"):
        response = client.http.get(f"/api/jobs/{job['id']}/graphs/{name}")
        assert response.status_code == 404
    client.run("compress", b"abc", processes=1)
    assert len(client.files()) == 1, "the graphs are deleted by the next job"


def test_failing_benchmark_shows_the_error(client, monkeypatch):
    monkeypatch.setenv("PSNAPPY_BIN", "/bin/false")
    job = client.wait(client.http.post("/api/benchmark"))
    assert job["state"] == "failed"
    assert job["error"]
    monkeypatch.undo()
