"""What the program and the launcher tell the user in rare cases."""

import os
import subprocess
import sys

from helpers import BINARY, CHUNK, succeed, text
from test_bench import SCRIPT
from test_result_line import parse

READ_ERROR = """
#define _GNU_SOURCE
#include <dlfcn.h>
#include <errno.h>
#include <unistd.h>
/* Only reads the start of the file, like a broken disk. */
ssize_t pread(int fd, void* data, size_t size, off_t offset) {
  if (offset > 100000) {
    errno = EIO;
    return -1;
  }
  ssize_t (*real)(int, void*, size_t, off_t) = dlsym(RTLD_NEXT, "pread");
  return real(fd, data, size, offset);
}
ssize_t pread64(int fd, void* data, size_t size, off_t offset) {
  return pread(fd, data, size, offset);
}
"""


def test_phases_belong_to_the_slowest_process(tmp_path):
    """Ranks 1 and 2 have nothing to do, so their times are 0."""
    source, packed = tmp_path / "input", tmp_path / "packed"
    source.write_bytes(text(CHUNK))
    compress = parse(succeed(3, "compress", source, packed))
    decompress = parse(succeed(3, "decompress", packed, tmp_path / "output"))
    for values in (compress, decompress):
        assert float(values["max_codec_s"]) > 0
        assert float(values["max_read_s"]) > 0


def test_read_error_while_looking_for_frames(tmp_path):
    source, packed = tmp_path / "input", tmp_path / "packed"
    source.write_bytes(os.urandom(5 * CHUNK))
    succeed(2, "compress", source, packed)
    code, library = tmp_path / "error.c", tmp_path / "error.so"
    code.write_text(READ_ERROR)
    subprocess.run(["cc", "-shared", "-fPIC", "-o", library, code, "-ldl"], check=True)
    result = subprocess.run(
        [str(BINARY), "decompress", str(packed), str(tmp_path / "output")],
        check=False,
        capture_output=True,
        text=True,
        timeout=60,
        env={**os.environ, "LD_PRELOAD": str(library)},
    )
    assert result.returncode == 1
    assert "Input/output error" in result.stderr
    assert result.stderr.count("\n") == 1
    assert not (tmp_path / "output").exists()


def test_launcher_output_that_cannot_be_written(tmp_path):
    source = tmp_path / "input"
    source.write_bytes(b"abc")
    with open("/dev/full", "w") as full:
        result = subprocess.run(
            [sys.executable, SCRIPT.with_name("psnappy-run"), "-n", "1", "compress"]
            + [source, tmp_path / "output"],
            check=False,
            stdout=full,
            stderr=subprocess.PIPE,
            text=True,
            timeout=60,
        )
    assert result.returncode == 1
    assert result.stderr.startswith("psnappy: error: ")
    assert "No space left" in result.stderr
    assert result.stderr.count("\n") == 1
