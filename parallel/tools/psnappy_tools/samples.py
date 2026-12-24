"""Creates reproducible benchmark files."""

import random
from pathlib import Path

TESTDATA = Path(__file__).resolve().parents[3] / "testdata"
BOOKS = ("alice29.txt", "asyoulik.txt", "lcet10.txt", "plrabn12.txt")
BLOCK = 64 * 2**20


def text_block(size, rng):
    """Random lines from the English books among Google's test files."""
    lines = []
    for name in BOOKS:
        text = (TESTDATA / name).read_bytes().decode("ascii", "ignore")
        lines += [line + "\n" for line in text.splitlines() if line]
    average = sum(map(len, lines)) / len(lines)
    block = ""
    while len(block) < size:
        count = int((size - len(block)) / average * 1.01) + 10
        block += "".join(rng.choices(lines, k=count))
    return block[:size].encode()


def write_sample(path, kind, size, seed=1):
    """Writes `size` bytes. The content depends only on kind, size and seed."""
    rng = random.Random(seed)
    if kind == "text":
        block = text_block(min(size, BLOCK), rng)
    elif kind != "random":
        raise ValueError(f"unknown kind of sample: {kind}")
    with Path(path).open("wb") as file:
        for start in range(0, size, BLOCK):
            length = min(BLOCK, size - start)
            file.write(block[:length] if kind == "text" else rng.randbytes(length))
