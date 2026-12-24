#!/usr/bin/env python3
"""Local web page for psnappy. See specs.md, section 6.4."""

import argparse
import logging
import os
import shutil
import signal
import sys
import tempfile
from pathlib import Path

from flask import Flask, abort, jsonify, request, send_file
from werkzeug.exceptions import HTTPException

TOOLS = Path(__file__).resolve().parents[1] / "tools"
sys.path.insert(0, str(TOOLS))

from jobs import BusyError, Jobs
from psnappy_tools.launcher import (
    LaunchError,
    build_command,
    physical_cores,
)

GIB = 2**30
MAX_CHUNK_KIB = 64
MAX_BATCH = 4096
DEFAULT_BATCH = 16
LOCAL_NAMES = ("localhost", "127.0.0.1")
BENCHMARK = ("--sizes", "4,16,64", "--kinds", "text", "--modes", "file")
BENCHMARK += ("--repeats", "3", "--batches", str(DEFAULT_BATCH))


def read_settings():
    processors = len(os.sched_getaffinity(0))
    return {
        "default_processes": min(physical_cores(), processors),
        "max_processes": processors,
        "default_chunk_kib": MAX_CHUNK_KIB,
        "max_chunk_kib": MAX_CHUNK_KIB,
        "default_batch": DEFAULT_BATCH,
        "max_batch": MAX_BATCH,
    }


def safe_name(name):
    """Keeps the last part of a path, without characters that a header forbids."""
    name = name.replace("\\", "/").rsplit("/", 1)[-1]
    name = "".join(c for c in name if c.isprintable()).strip()
    return name if name.strip(".") else "file"


def result_name(operation, name):
    if operation == "compress":
        return f"{name}.sz"
    shorter = name.removesuffix(".sz")
    return shorter if shorter not in ("", name) else f"{name}.out"


def whole_number(name, default, maximum):
    text = request.args.get(name, str(default))
    valid = text.isascii() and text.isdigit() and len(text) < 10
    if not valid or not 1 <= int(text) <= maximum:
        abort(400, f"{name} must be a whole number from 1 to {maximum}")
    return int(text)


def convert(value):
    for kind in (int, float):
        try:
            return kind(value)
        except ValueError:
            pass
    return value


def keep_result(job, output):
    pairs = (pair.split("=", 1) for pair in output.split())
    job.result = {key: convert(value) for key, value in pairs}


def keep_graphs(job, output):
    job.graphs = [Path(line).name for line in output.splitlines()]


def create_app(folder, max_upload=GIB):
    """Returns the web application. It keeps all its files in `folder`."""
    app = Flask(__name__)
    jobs = Jobs(folder)
    app.extensions["jobs"] = jobs

    @app.before_request
    def refuse_other_websites():
        """Any website can send requests to a local server through the browser."""
        origin = request.headers.get("Origin")
        local = request.host.rsplit(":", 1)[0] in LOCAL_NAMES
        if not local or origin not in (None, f"http://{request.host}"):
            abort(403, "only the page of this server may use it")

    @app.after_request
    def add_security_headers(response):
        response.headers["Content-Security-Policy"] = (
            "default-src 'self'; frame-ancestors 'none'"
        )
        response.headers["X-Content-Type-Options"] = "nosniff"
        response.headers["Cache-Control"] = "no-store"
        return response

    @app.errorhandler(HTTPException)
    def show_error(error):
        return jsonify(error=error.description), error.code

    @app.errorhandler(BusyError)
    def show_busy(_):
        return jsonify(error="another job is running, wait until it ends"), 409

    @app.errorhandler(LaunchError)
    def show_launch_error(error):
        return jsonify(error=str(error)), 500

    def find(job_id):
        return jobs.find(job_id) or abort(404, "this job does not exist any more")

    @app.get("/")
    def page():
        return app.send_static_file("index.html")

    @app.get("/api/settings")
    def settings():
        return jsonify(max_upload_bytes=max_upload, **read_settings())

    @app.post("/api/jobs")
    def start_job():
        limits = read_settings()
        operation = request.args.get("operation", "")
        if operation not in ("compress", "decompress"):
            abort(400, "operation must be compress or decompress")
        ranks = whole_number(
            "processes", limits["default_processes"], limits["max_processes"]
        )
        chunk_kib = whole_number("chunk_kib", MAX_CHUNK_KIB, MAX_CHUNK_KIB)
        batch = whole_number("batch", DEFAULT_BATCH, MAX_BATCH)
        # Without this header, a request that is not chunked has an empty body.
        if "Transfer-Encoding" in request.headers:
            abort(411, "the size of the upload is missing")
        if (request.content_length or 0) > max_upload:
            abort(413, f"the file is larger than {max_upload / GIB:g} GiB")

        job = jobs.reserve(safe_name(request.args.get("name", "")))
        try:
            with job.upload.open("wb") as file:
                shutil.copyfileobj(request.stream, file, 2**20)
            job.download_name = result_name(operation, job.name)
            arguments = [operation, job.upload, job.output, "--batch", batch]
            if operation == "compress":
                arguments += ["--chunk-size", chunk_kib]
            command = build_command(arguments, ranks)
        except BaseException:
            jobs.discard(job)
            raise
        jobs.start(job, command, keep_result)
        return jsonify(job.describe()), 202

    @app.post("/api/benchmark")
    def start_benchmark():
        job = jobs.reserve("benchmark")
        command = [sys.executable, TOOLS / "psnappy-bench", "run", job.folder]
        command += [*BENCHMARK, "--work-folder", job.folder]
        jobs.start(job, command, keep_graphs)
        return jsonify(job.describe()), 202

    @app.get("/api/jobs/<job_id>")
    def job_state(job_id):
        return jsonify(find(job_id).describe())

    @app.get("/api/jobs/<job_id>/file")
    def result_file(job_id):
        job = find(job_id)
        if job.state != "done" or not job.output.exists():
            abort(404, "this job has no result")
        return send_file(
            job.output,
            mimetype="application/octet-stream",
            as_attachment=True,
            download_name=job.download_name,
        )

    @app.get("/api/jobs/<job_id>/graphs/<name>")
    def graph(job_id, name):
        job = find(job_id)
        if name not in job.graphs:
            abort(404, "this graph does not exist")
        return send_file(job.folder / name)

    return app


def main():
    parser = argparse.ArgumentParser(description="Starts the local web page.")
    parser.add_argument("--port", type=int, default=8080)
    parser.add_argument(
        "--host",
        default="127.0.0.1",
        help="only change this inside a container, whose port is published locally",
    )
    arguments = parser.parse_args()
    logging.getLogger("werkzeug").setLevel(logging.ERROR)
    signal.signal(signal.SIGTERM, lambda *_: sys.exit(0))
    with tempfile.TemporaryDirectory(
        prefix="psnappy-web-", ignore_cleanup_errors=True
    ) as folder:
        app = create_app(folder)
        print(f"Open http://localhost:{arguments.port} in a browser.", flush=True)
        try:
            app.run(arguments.host, arguments.port, threaded=True)
        finally:
            app.extensions["jobs"].stop()


if __name__ == "__main__":
    main()
