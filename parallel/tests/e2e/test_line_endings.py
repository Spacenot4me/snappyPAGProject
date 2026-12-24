"""Git on Windows may convert line endings, which breaks scripts in Docker."""

import subprocess
from pathlib import Path

PARALLEL = Path(__file__).resolve().parents[2]


def test_git_keeps_linux_line_endings_on_every_system():
    result = subprocess.run(
        "git ls-files | git check-attr --stdin eol",
        shell=True,
        cwd=PARALLEL,
        check=True,
        capture_output=True,
        text=True,
    )
    lines = result.stdout.splitlines()
    assert any(line.startswith("tools/psnappy-run:") for line in lines)
    assert [line for line in lines if not line.endswith(": eol: lf")] == []
