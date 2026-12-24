# Parallel Snappy specification

Source of truth for approved requirements. The project owner approved the
requirement tables, acceptance criteria, Definition of Done and exclusions.
Section 11 lists the technical details added while writing this file. Any
change to an approved requirement needs the owner's approval first.

Contents: [1 Objective](#1-objective) · [2 Terms](#2-terms) ·
[3 Functional](#3-functional-requirements) ·
[4 Non-functional](#4-non-functional-requirements) ·
[5 Algorithms](#5-algorithms) · [6 Interfaces](#6-interfaces-and-formats) ·
[7 Edge cases](#7-edge-cases) · [8 Constraints](#8-constraints-and-exclusions) ·
[9 Testing and measurements](#9-testing-and-measurements) ·
[10 Acceptance and done](#10-acceptance-criteria-and-definition-of-done) ·
[11 Details to approve](#11-details-added-in-this-specification)

## 1. Objective

Build a program that compresses and decompresses one file with several MPI
processes, using Google's Snappy codec. Then measure how speed changes with file
size, process count and batch size, and explain why.

Deliverables: the `psnappy` command line program, a local web page, a benchmark
that draws graphs, a test suite, the project documents, a report and slides.

## 2. Terms

| Term | Meaning |
| --- | --- |
| Process, rank | One MPI process. Ranks are numbered from 0. |
| Chunk | A piece of the original file, at most 64 KiB, that Snappy compresses on its own. |
| Frame | One entry of a `.sz` file: type, length and usually a checksum and data. |
| Batch | Neighbouring chunks that travel in one MPI message. |
| *n*, *P*, *B* | File size, number of processes, batch size in bytes. |

## 3. Functional requirements

| ID | Requirement |
| --- | --- |
| FR-1 | Compress one file of any size into a standard Snappy framed `.sz` file. |
| FR-2 | Decompress any valid `.sz` file, including files made by other tools, back to the original bytes. |
| FR-3 | Produce the same `.sz` file for every process count and batch size when the chunk size is the same. |
| FR-4 | Let the user set the number of processes. The default is one per physical core. |
| FR-5 | Let the user set the chunk size. The default and maximum are 64 KiB, and smaller sizes such as 16 and 32 KiB are available. |
| FR-6 | Let the user set the batch size in chunks. The default is 16. |
| FR-7 | Deal batches to processes in turns. Process 0 works on its own share and writes all output in order. |
| FR-8 | Reject damaged files, wrong formats and invalid settings with a clear error and a failing exit code. |
| FR-9 | Never leave a half-written result under the output name. |
| FR-10 | Refuse to replace an existing output file unless `--force` is given. |
| FR-11 | Accept an empty file and return it empty. |
| FR-12 | Report the time, speed, sizes and time spent reading, compressing, communicating and writing. |
| FR-13 | Offer an in-memory timing mode, which leaves out file reading and writing. |
| FR-14 | Provide a benchmark command that repeats runs, saves the results as CSV and draws the graphs from that CSV. |
| FR-15 | In the web page, let the user upload a file up to 1 GiB, choose compress or decompress, and set processes, chunk size and batch size. |
| FR-16 | In the web page, show the time, speed, compressed size and any error, and let the user download the result. |
| FR-17 | In the web page, let the user run a small benchmark and see its graphs. |

## 4. Non-functional requirements

| ID | Requirement |
| --- | --- |
| NFR-1 | Run on Linux and in WSL directly, and on Windows and Linux through Docker with one start command. |
| NFR-2 | Handle files over 1 GiB from the command line. Memory for file data depends on the number of processes and the batch size, not on the file size. |
| NFR-3 | Leave Google's source files unchanged. |
| NFR-4 | Make the web page reachable only from the computer it runs on. Run one job at a time and delete uploaded files afterwards. |
| NFR-5 | Build without compiler warnings in our own code. |
| NFR-6 | Report measured results only, with the hardware, software and settings used. |

## 5. Algorithms

### 5.1 Dividing the work

The file has `ceil(n / chunk size)` chunks. Batch `k` holds chunks `k * b` up to
`(k + 1) * b`, where `b` is the batch size in chunks. The last batch may be
shorter. Batch `k` belongs to rank `k mod P`. Finding the owner is O(1).

One large block per rank was rejected: rank 0 could not write the second block
before finishing the first, so it might hold most of the output in memory.

### 5.2 Compression

1. Rank 0 sends the file size to all ranks. Each rank calculates its batches.
2. Each rank reads a batch directly from the input, compresses every chunk
   separately and builds complete frames.
3. Ranks other than 0 send each finished batch to rank 0.
4. Rank 0 writes the stream header, then all batches in order.

A chunk is stored uncompressed when Snappy saves less than one eighth of it.

### 5.3 Decompression

1. Rank 0 follows the frame headers and builds an index of the data frames.
   Compressed lengths differ, so positions cannot be calculated.
2. Rank 0 sends each rank the entries for its batches.
3. Each rank reads its frames, decompresses them and verifies each checksum.
4. Rank 0 receives and writes the batches in order.

### 5.4 Ordered writing and flow control

Rank 0 receives batch `k` only from rank `k mod P`, so the order is always known.
Each rank has at most two unfinished batches. A rank that is ahead waits. This
bounds memory without a scheduler and rules out holding the whole output.

### 5.5 Cost

| Step | Time | Memory |
| --- | --- | --- |
| Compress or decompress | O(n) in total, about O(n / P) per rank | O(B) per rank |
| Ordered writing | O(n) on rank 0 | O(P × B) on rank 0 |
| Frame index | O(n / chunk size) on rank 0 | 16 bytes or less per chunk, about 0.02% of *n* |
| CRC-32C | O(n), included in the codec work | O(1) |

Writing on rank 0 is serial. It is the expected limit on speedup, and the report
examines it.

## 6. Interfaces and formats

### 6.1 Command line

```text
psnappy-run [-n PROCESSES] compress   INPUT OUTPUT [options]
psnappy-run [-n PROCESSES] decompress INPUT OUTPUT [options]
mpirun -n PROCESSES psnappy compress|decompress INPUT OUTPUT [options]
```

`psnappy` is the MPI program. `psnappy-run` is a small launcher that finds the
number of physical cores and calls `mpirun`. The web page and the benchmark use
the same launcher.

| Option | Values | Default | Applies to |
| --- | --- | --- | --- |
| `-n` (launcher) | 1 or more | physical cores | both |
| `--chunk-size KIB` | whole number, 1 to 64 | 64 | compress only |
| `--batch CHUNKS` | whole number, 1 to 4096 | 16 | both |
| `--force` | | off | both |
| `--in-memory` | | off | both |

Exit codes: 0 success, 1 the operation failed, 2 invalid command or setting.
Errors go to standard error and name the file or setting, and the frame position
when a `.sz` file is damaged.

### 6.2 Result line

A successful run prints one line of `key=value` pairs on standard output.

| Key | Meaning |
| --- | --- |
| `op`, `ranks`, `batch`, `chunk_kib`, `mode` | Settings used. `chunk_kib` is 0 when decompressing. `mode` is `file` or `memory`. |
| `chunks`, `in_bytes`, `out_bytes` | Sizes. |
| `elapsed_s` | Time of the measured part. |
| `mib_per_s` | Original (uncompressed) MiB divided by `elapsed_s`, for both operations. |
| `index_s` | Rank 0 finding the frames. 0 when compressing. |
| `max_read_s`, `max_codec_s` | Slowest rank reading, and compressing or decompressing with checksums. |
| `rank0_comm_s`, `rank0_write_s` | Rank 0 waiting for and receiving batches, and writing. |

**File mode** measures from a barrier before the input is opened until rank 0 has
closed the output. MPI start-up is not included, and data may still be in the
operating system's cache.

**In-memory mode** loads every rank's input before the clock starts and collects
the result in rank 0's memory. The output file is written after the clock stops,
so it can still be checked. Indexing happens before the clock and is reported as
`index_s`. This mode needs memory for the whole file, so NFR-2 does not apply.

### 6.3 `.sz` format

`framing_format.txt` in this repository defines the format. The program writes
the 10-byte stream identifier, then one compressed (`0x00`) or uncompressed
(`0x01`) frame per chunk, each with a masked CRC-32C of the original bytes.

When reading, it also accepts repeated stream identifiers, padding (`0xfe`) and
skippable frames (`0x80` to `0xfd`). It rejects reserved frames (`0x02` to
`0x7f`), frames that hold more than 64 KiB of original data, wrong checksums and
incomplete frames.

### 6.4 Web page

A Flask server on the user's computer serves one page. It starts the launcher
with an argument list, never through a shell, and holds no compression code.

| Request | Purpose |
| --- | --- |
| `GET /` | The page. |
| `GET /api/settings` | Limits and defaults, including the core count. |
| `POST /api/jobs` | Upload a file as the request body and start a job. 409 when a job is running, 413 above 1 GiB, 400 for invalid settings. |
| `GET /api/jobs/<id>` | State, result values or error text. |
| `GET /api/jobs/<id>/file` | Download the result. |
| `POST /api/benchmark` | Start a small benchmark. It counts as the one running job. |
| `GET /api/jobs/<id>/graphs/<name>` | A graph from that benchmark. |

The upload is deleted when its job ends. The result is deleted when the next job
starts or the server stops. The server listens on `127.0.0.1`. In Docker, the
port is published on `127.0.0.1` only. Requests from other websites are refused
by checking the `Host` and `Origin` headers.

### 6.5 Benchmark

`run` writes a CSV with one row per run, including repeats, plus a second file
describing the processor, cores, memory, operating system, versions and settings.
It then draws the graphs from that CSV. `plot` redraws them from an existing CSV
without measuring anything.

| Graph | x | y | Lines |
| --- | --- | --- | --- |
| Scalability | processes | speedup | file sizes |
| Performance | file size | time | process counts |
| Efficiency | file size | efficiency | process counts |

More graphs may be added, such as time per phase, batch size, and file against
in-memory timing. Every graph has a title, axis labels and units.

## 7. Edge cases

| Case | Expected behaviour |
| --- | --- |
| Empty input, compress | A `.sz` file with only the stream identifier. |
| `.sz` file with only the stream identifier | An empty output file. |
| Empty input, decompress | Error, because it is not a `.sz` file. |
| Input smaller than one chunk, or fewer batches than ranks | Works. Some ranks have nothing to do. |
| Size is an exact multiple of the chunk size, or one byte more or less | Works, with no empty chunk. |
| Data that does not compress | Stored uncompressed. The output grows by 8 bytes per chunk plus 10 bytes. |
| Changed byte, cut file, wrong format, reserved frame | Error, exit code 1, no output file. |
| Input missing, unreadable, or a directory | Error, exit code 1, no output file. |
| Output exists without `--force` | Error, exit code 1, the existing file is unchanged. |
| Failure with `--force` | The existing file is unchanged. |
| Input and output are the same file | Error, even with `--force`. |
| Invalid setting, or `--chunk-size` with decompress | Error, exit code 2. |
| Disk full or write failure | Error, exit code 1, no output file. |
| Process killed from outside | No file under the output name. A temporary `.part` file may remain and is safe to delete. |

## 8. Constraints and exclusions

- C++17, Open MPI and CMake for the program. Python with Flask and Matplotlib for
  the web server and benchmark. Plain HTML and JavaScript for the page.
- GoogleTest from the `third_party/googletest` submodule, and pytest.
- All our code lives in `parallel/`. Google's files stay unchanged. Files we add
  outside `parallel/` are the project documents and one GitHub workflow.
- Pull request 1 is a prototype and stays unmerged. A piece is reused only when a
  new test requires it.

Not included:

- OpenMP threads, CUDA or any GPU version.
- Dictionary overlap between chunks, because standard tools could not read the files.
- Every process writing its own part of the output.
- Chunks larger than 64 KiB, because the `.sz` format does not allow them.
- Windows without Docker or WSL.
- Measurements on a cluster or across several computers.
- A public website, user accounts or several jobs at once.

## 9. Testing and measurements

`AGENTS.md` holds the mandatory TDD workflow and the test immutability policy.

- **Unit tests:** checksums, frames, dividing the work, ordered writing, options.
- **Whole program tests:** 1, 2, 3, 4 and 8 processes with several batch and chunk
  sizes, and the inputs from section 7.
- **Prototype check:** `check_roundtrip.cmake` and `make_test_data.cc` from pull
  request 1, copied without changes and frozen.
- **Repeatability:** the same input gives the same file on every run.
- **Reference:** the independent Rust Snappy implementation, through the Python
  package `cramjam`, reads our files, and we read its files.
- **Large file:** one file over 1 GiB, run before delivery and not at every push.
- **Google's tests:** built and run unchanged.

Final measurements:

- Files of 16, 64, 256 and 1024 MiB, each as text and as random data. A fixed seed
  makes them reproducible.
- 1, 2, 4, 8 and 12 processes on the owner's computer, an Intel i5-13500H with 4
  fast and 8 slower cores.
- 5 runs of each setting, reported as the median.
- Compression and decompression separately, file and in-memory mode, and several
  batch sizes.
- A short first test compares WSL with Docker on that computer. The final
  measurements use one of them throughout.
- Speedup is the time with one process divided by the time with *P* processes.
  Efficiency is speedup divided by *P*.
- There is no required speedup. Results must be real and explained.

## 10. Acceptance criteria and Definition of Done

| ID | How it is checked | Covers |
| --- | --- | --- |
| AC-1 | All tests pass from a clean copy on Linux and in Docker on the owner's Windows computer. | NFR-1, NFR-5 |
| AC-2 | Every test file comes back byte for byte identical at every tested process count. | FR-1, FR-2, FR-4, FR-11 |
| AC-3 | The `.sz` files are identical at 1, 2, 3, 4 and 8 processes and at every tested batch size. | FR-3, FR-6, FR-7 |
| AC-4 | The independent library and our program can read each other's files, at each tested chunk size. | FR-1, FR-2, FR-5 |
| AC-5 | Each bad input gives an error, a failing exit code and no output file, and existing files survive without `--force`. | FR-8, FR-9, FR-10 |
| AC-6 | A file over 1 GiB makes the round trip, and peak memory is about the same as for a 256 MiB file. "About the same" means at most 10% or 32 MiB more on any rank, whichever is larger. | NFR-2 |
| AC-7 | Upload, compress, decompress, settings, graphs and download all work in a real browser. | FR-15, FR-16, FR-17, NFR-4 |
| AC-8 | One benchmark command produces the CSV and all graphs, including in-memory timings. | FR-12, FR-13, FR-14, NFR-6 |
| AC-9 | The final code difference contains no change to Google's source files. | NFR-3 |

Definition of Done:

- [ ] Every test is green, with none skipped or disabled, and every acceptance
      criterion has recorded evidence.
- [ ] The graphs come from real measurements on the owner's computer.
- [ ] The independent review has no open Critical or High findings.
- [ ] The five project documents match the code.
- [ ] The pull request is open and waiting for the owner's decision to merge.
- [ ] The report (PDF, English, at most 3 A4 pages), the slides (PDF, no limit on
      their number, plus the editable PowerPoint file) and an Obsidian friendly
      Markdown file with the main words of each slide are ready to send. They stay
      out of this public repository.

## 11. Details added in this specification

These were not in the approved summary. Approving this file approves them.

1. A launcher, `psnappy-run`, chooses the default number of processes, because an
   MPI program cannot set its own process count.
2. `--chunk-size` accepts whole KiB from 1 to 64, and `--batch` accepts 1 to 4096.
3. In-memory mode still writes the output file after timing, so results can be
   checked. Finding the frames is timed separately.
4. Speed is always original size divided by time, so both operations compare.
5. The web server refuses requests that come from other websites.
6. AC-6 now has a number for "about the same" memory.
7. Google ships one of its own tests disabled (`DISABLED_MoreThan4GB`). It stays
   that way, because Google's files must not change. "None skipped or disabled"
   refers to all other tests.
