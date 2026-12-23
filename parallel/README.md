# Parallel Snappy

`psnappy` compresses or decompresses one file with several MPI processes. It uses
Google's Snappy codec from this repository, unmodified, and writes standard
Snappy framed files (`.sz`, see `../framing_format.txt`).

## Build and check

On Linux, or on Windows inside WSL (Ubuntu), from the repository root:

```sh
sudo apt install build-essential cmake openmpi-bin libopenmpi-dev
cmake -S parallel -B build
cmake --build build -j
ctest --test-dir build --output-on-failure
```

Configure `parallel`, not the repository root. The root is Google's own project
and needs extra submodules for its tests.

`ctest` runs the round trip check with 1, 2, 3, 4 and 8 processes. For each input
it compresses, decompresses, and compares the result with the original byte for
byte. It also checks that the `.sz` file is the same at every process count and
that damaged files are rejected. Expect a few minutes: it starts MPI several
hundred times. `ctest --test-dir build -R np4` runs one process count.

## Run

```sh
mpirun -n 4 build/bin/psnappy compress   big.txt    big.txt.sz
mpirun -n 4 build/bin/psnappy decompress big.txt.sz recovered.txt
cmp big.txt recovered.txt && echo identical
```

- `--batch N` sets how many 64 KiB chunks travel in one MPI message (1 to 4096,
  default 16).
- An existing output file is replaced. A run that fails midway can leave
  `OUTPUT.part` behind, which is safe to delete.
- If Open MPI says there are not enough slots, add `--oversubscribe`. Processes
  then share cores, so do not use those runs as measurements.
- Across machines, every process must be able to open the input path, so put it
  on a shared file system. Only rank 0 writes.

## How it works

1. The file is split into 64 KiB chunks. Each rank gets one consecutive range,
   and range sizes differ by at most one chunk.
2. Compressing, a rank works out its byte offsets from the file size.
   Decompressing, rank 0 first follows the frame headers to locate every chunk,
   then sends each rank its list.
3. Each rank reads its own range from the input and runs Snappy on it, one batch
   at a time. Rank 0 processes a share too.
4. Ranks send finished batches to rank 0 without blocking. Each message starts
   with the ID of its first chunk. Rank 0 writes batches in chunk order and keeps
   early ones in memory, which can add up to most of the output file.

## Output line

Each run prints one line of `key=value` pairs:

| Key | Meaning |
| --- | --- |
| `elapsed_s` | From a barrier before opening the input until rank 0 closes the output |
| `max_read_s` | Reading input, slowest rank |
| `max_codec_s` | Snappy and CRC-32C, slowest rank |
| `rank0_comm_s` | Rank 0 waiting for batches and receiving them |
| `rank0_write_s` | Rank 0 writing the output |

`elapsed_s` leaves out MPI startup. The file system cache affects read and write
times, and closing the file does not force data onto the disk.
