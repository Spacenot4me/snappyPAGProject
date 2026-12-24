# Parallel Snappy

Compresses and decompresses one file with several MPI processes, using Google's
Snappy codec from this repository. The result is a standard `.sz` file that other
Snappy tools can read. The same input always gives the same `.sz` file, whatever the
number of processes.

There is a command line, a local web page and a benchmark that draws graphs.
[specs.md](../specs.md) describes the algorithm and formats in detail.

Run all commands from the root of this repository.

## Docker (Windows and Linux)

You need Docker with Compose, for example Docker Desktop.

```sh
docker compose -f parallel/compose.yaml up --build --detach
```

Open <http://localhost:8080>. The page is reachable only from your own computer. If
port 8080 is taken, set the environment variable `PSNAPPY_PORT` to another one first.
To stop:

```sh
docker compose -f parallel/compose.yaml down
```

The command line works on the files of the current folder. This form is the same in
PowerShell and in Linux:

```sh
docker compose -f parallel/compose.yaml run --rm -v "${PWD}:/data" psnappy psnappy-run compress /data/README.md /data/README.md.sz
```

On Linux, add `--user "$(id -u):$(id -g)"` before `-v`, so that the new file belongs to
you.

## Linux and WSL without Docker

On Ubuntu or in WSL with Ubuntu:

```sh
sudo apt install build-essential cmake openmpi-bin libopenmpi-dev python3-venv
cmake -S parallel -B build/parallel -DPSNAPPY_BUILD_TESTS=OFF
cmake --build build/parallel -j --target psnappy
```

Compress and decompress:

```sh
parallel/tools/psnappy-run compress README.md README.md.sz
parallel/tools/psnappy-run decompress README.md.sz copy.md
```

The web page and the benchmark need two Python packages:

```sh
python3 -m venv parallel/.venv
. parallel/.venv/bin/activate
pip install -r parallel/requirements.txt
```

Start the web page and open <http://localhost:8080>. It also works in a Windows
browser when the server runs in WSL. Ctrl+C stops it.

```sh
python3 parallel/web/server.py
```

## Command line

```text
psnappy-run [-n PROCESSES] compress   INPUT OUTPUT [--chunk-size KIB] [options]
psnappy-run [-n PROCESSES] decompress INPUT OUTPUT [options]
```

| Option | Meaning | Default |
| --- | --- | --- |
| `-n` | Number of processes. | One per physical core |
| `--chunk-size` | Original data per chunk, 1 to 64 KiB. | 64 |
| `--batch` | Chunks per message, 1 to 4096. | 16 |
| `--force` | Replace an existing output file. | Off |
| `--in-memory` | Leave file reading and writing out of the timing. Needs memory for the whole file. | Off |

A successful run prints one line of `key=value` pairs with sizes, time and speed. An
error prints one line, and a wrong setting also the usage. Errors return a failing exit
code and leave no output file.

With `--force`, the old file is replaced only after the new one is complete. The new file
keeps the permissions of the old one. A link as the output is replaced by a normal file.
If the program is killed, a file with a name like `OUTPUT.1234.part` can remain. It is
safe to delete.

`psnappy-run` starts `build/parallel/bin/psnappy` with `mpirun`. You can also do that
yourself.

## Web page

Choose a file of up to 1 GiB, change the settings if you like, and press Compress or
Decompress. Larger files need the command line. One job runs at a time. The upload is
deleted when its job ends, and the result when the next job starts or the server
stops.

## Benchmark

```sh
parallel/tools/psnappy-bench run results
```

This measures text and random data in several sizes with 1, 2, 4 and more processes,
five times each, with and without file access. It writes `results.csv`, `system.json` and the
graphs to the new folder `results`. Close other programs and plug a laptop in first.

The largest default file has 1 GiB, so up to 3 GiB of disk space is used for a while.
The benchmark stops when less than 5 GiB would stay free, which `--keep-free` changes.
The virtual disks of Docker and WSL grow on drive C: of Windows and do not shrink by
themselves. In WSL the benchmark watches drive C: too. In Docker it can only do so when
the results go to a folder on that drive, as in the command above.

Smaller example, and drawing the graphs again without measuring:

```sh
parallel/tools/psnappy-bench run small-results --sizes 1,4 --repeats 2
parallel/tools/psnappy-bench plot small-results
```

`psnappy-bench run --help` lists all settings. In Docker, use the form above with
`psnappy-bench run /data/results`.

## Tests

```sh
sudo apt install clang-format
git submodule update --init
. parallel/.venv/bin/activate
pip install -r parallel/requirements-dev.txt
playwright install --with-deps chromium
cmake -S parallel -B build/parallel -DPSNAPPY_BUILD_TESTS=ON
cmake --build build/parallel -j
ctest --test-dir build/parallel --output-on-failure
python3 -m pytest parallel/tests/e2e parallel/tests/web -m "not large"
```

`-m large` instead runs the check with a file above 2 GiB, which needs 6 GB of disk
space. With Docker running, `python3 parallel/tests/docker/check_docker.py` checks the
container.

## Limits

- One computer, one file at a time.
- Rank 0 writes the whole output, so a slow disk limits the speedup.
- Small files gain little, because starting the processes takes about a second and is
  not part of the reported time.
- Open MPI waits only 2 seconds for its processes to say goodbye. On a very busy computer
  it can therefore report a failure after the job is complete. `psnappy-run`, the web page
  and the benchmark recognise this. A direct `mpirun` still returns a failing exit code.
- Memory does not grow with the size of the original file. Decompression keeps 16 bytes
  for each frame of the `.sz` file, which matters only for files with very small chunks.
- Output names of more than about 240 characters fail, because the temporary file needs a
  longer one.
- The program does not force the system to write the result to the disk at once. After a
  power failure, a file finished just before it can be incomplete.
- Matches between two chunks are not used, so the file is slightly larger than one
  compressed without chunks.
