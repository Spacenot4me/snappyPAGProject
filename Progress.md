# Progress

## Status

**Phase 8, final report.** `specs.md` and `plan.md` are approved.

| | |
| --- | --- |
| Current task | Waiting for the owner |
| Next task | None |
| Completed tasks | All of `plan.md` |
| Remaining tasks | The owner's decision about merging |
| Review status | Round 1: 0 Critical, 0 High, 4 Medium, 8 Low. All are fixed or described in `parallel/README.md`. Round 2: 0 Critical, 0 High, 1 Medium (a missing test), 9 Low. Fixed, or listed below as known limits. |

## Next steps

The owner reads the report and the slides and decides about the pull request.

## Decisions

| Decision | Reason |
| --- | --- |
| MPI only, no OpenMP or CUDA | Follows the presented approach and keeps one design to test and explain. |
| Rebuild test-first, with pull request 1 as a prototype | It was written before the specification and without TDD. |
| Batches dealt in turns instead of one block per rank | Rank 0 can write steadily, and memory does not grow with the file. |
| Rank 0 writes all output | Owner's choice. It matches the presented approach. It is the expected limit on speedup. |
| 64 KiB default and maximum chunk size | The `.sz` format allows no more, and smaller chunks usually compress worse. |
| Docker, plus direct use on Linux and in WSL | One program for all systems. A native Windows build would need Microsoft MPI and a second setup. |
| Web page is local and only starts the program | No hosting, and timings come from the same program as the command line. |
| Existing files are replaced only with `--force` | Prevents losing a file by mistake. |
| No required speedup | Disk speed and mixed fast and slow cores could make correct code miss a fixed number. |
| Ranks end through messages instead of `MPI_Abort` after an error | `MPI_Abort` made Open MPI print internal warnings after our error text. |
| Final measurements in WSL, not in Docker | Both were about equally fast. In WSL the benchmark can watch drive C:. |
| Processes are not tied to cores | Works on any computer and in containers. Tying them can fail where cores are limited. |
| A test is frozen when it is committed after failing for the right reason | Owner's choice. Typos in a new test can still be corrected before that. |

## Test and benchmark results

Seen on the development container: Ubuntu 24.04, 4 cores, GCC 13.3, CMake 3.28, Open MPI
4.1.6.

| Check | Result |
| --- | --- |
| Google's `snappy_unittest`, release build | 25 passed. Google ships 1 more disabled (`DISABLED_MoreThan4GB`). |
| Unit tests | 53 passed |
| Whole program tests, without the large file | 137 passed |
| Frozen check from pull request 1 | 5 passed (1, 2, 3, 4 and 8 processes) |
| File of 2148 MiB with 4 processes | Round trip identical. Peak memory at most 17 MiB per rank when compressing and 18 MiB when decompressing, against 17 and 17 MiB for 256 MiB. |
| Web page: requests, safety, real browser, small benchmark | 41 passed |
| Docker check, as root and as another user on Linux, and on Windows | 8 of 8 passed |
| README commands for Linux and Docker, in a clean copy | All worked, except `apt` and `playwright install`, which were not repeated |
| All five jobs of the `parallel` workflow on GitHub | Green at commit 64e3b08 |
| Address and undefined behaviour sanitizers | Unit tests and 33 whole program tests passed |

Tests that passed at once were shown to fail with a deliberate, uncommitted mistake:

| Test | Mistake that makes it fail |
| --- | --- |
| Same file for every process count and batch size | Rank 0 takes batches in order of arrival |
| Files of other tools | Skippable or uncompressed frames not handled |
| Failure keeps the old file, and leaves nothing behind | Temporary file not deleted |
| Constant memory | Whole file kept in memory |
| Fast ranks wait for a slow one | `MPI_Isend` instead of `MPI_Issend` |
| Loaded batches in memory mode | Every batch taken from the first one |
| File that appeared during the work | No check before the rename |
| Damaged file in memory mode | Error of a batch ignored |
| Benchmark notices wrong decompression | No comparison of the files |
| Interrupted upload frees the page | Job not discarded |
| Upload of unknown size | No check of the request |
| Phases belong to the slowest process | `MPI_MIN` instead of `MPI_MAX` |

### Final measurements

Owner's computer: Intel i5-13500H, 4 fast and 8 slower cores, Windows with WSL 2, Ubuntu
24.04, Open MPI 4.1.6, commit d8ad6cb. Files of 16, 64, 256 and 1024 MiB, text and random
data, 1, 2, 4, 8 and 12 processes, 5 runs of each setting: 960 runs, no failure. The
values below are the median seconds for 1024 MiB with batch size 16.

| Data, operation, mode | 1 | 2 | 4 | 8 | 12 |
| --- | --- | --- | --- | --- | --- |
| Text, compress, file | 3.972 | 2.346 | 1.507 | 1.288 | 1.141 |
| Text, compress, memory | 3.481 | 1.821 | 1.188 | 0.834 | 0.705 |
| Text, decompress, file | 2.278 | 1.578 | 1.231 | 1.165 | 1.192 |
| Text, decompress, memory | 1.857 | 1.161 | 0.742 | 0.578 | 0.568 |
| Random, compress, file | 0.954 | 0.637 | 0.620 | 0.801 | 0.818 |
| Random, compress, memory | 0.508 | 0.336 | 0.291 | 0.455 | 0.396 |
| Random, decompress, file | 0.770 | 0.684 | 0.664 | 0.724 | 0.730 |
| Random, decompress, memory | 0.485 | 0.348 | 0.268 | 0.318 | 0.334 |

A Windows background download used 0.3 to 0.7 of a core during the end of the text runs
and the start of the random runs. Absolute times may be too high. Each repeat goes
through all process counts, so the comparison between them is less affected.

The fixes after the review do not change the speed measurably. Seven runs of the old and
the new program in turns, with 512 MiB of text and 4 processes on the development
container, gave medians within 4 % of each other, in both directions.

## Requirements and evidence

| Requirement ID | Expected behavior | Verification | Result | Evidence |
| --- | --- | --- | --- | --- |
| FR-1 | Standard `.sz` file from a file of any size | `test_other_tools.py`, `test_compress.py`, `frame_test.cc` | Pass | An independent Rust library reads our files |
| FR-2 | Any valid `.sz` file is restored | `test_other_tools.py`, `test_round_trip.py`, `frame_index_test.cc` | Pass | Files of that library, joined files, padding and skippable frames |
| FR-3 | Same file for every process count and batch size | `test_same_output.py` | Pass | 1, 2, 3, 4 and 8 processes, 4 chunk sizes |
| FR-4 | Process count can be set, default one per physical core | `test_launcher.py` | Pass | WSL reports 8 of the owner's 12 cores, see below |
| FR-5 | Chunk size 1 to 64 KiB, default 64 | `test_compress.py`, `test_round_trip.py`, `options_test.cc` | Pass | 1, 16, 32 and 64 KiB |
| FR-6 | Batch size can be set, default 16 | `test_same_output.py`, `options_test.cc` | Pass | |
| FR-7 | Batches in turns, process 0 writes in order | `batch_plan_test.cc`, `test_same_output.py` | Pass | Fails when batches are taken in order of arrival |
| FR-8 | Clear errors and failing exit codes | `test_damaged_input.py`, `options_test.cc` | Pass | |
| FR-9 | No half-written result | `test_output_file.py` | Pass | Includes a write failure |
| FR-10 | No replacing without `--force` | `test_output_file.py` | Pass | |
| FR-11 | Empty file works | `test_round_trip.py`, `test_other_tools.py` | Pass | |
| FR-12 | Time, speed, sizes and phases | `test_result_line.py` | Pass | |
| FR-13 | In-memory timing | `test_result_line.py` | Pass | |
| FR-14 | Benchmark with CSV and graphs | `test_bench*.py`, `test_plot.py` | Pass | 960 runs on the owner's computer |
| FR-15 | Web page: upload, operation, settings | `test_page.py`, `test_jobs.py`, `test_safety.py` | Pass | Real browser |
| FR-16 | Web page: results, errors, download | `test_page.py`, `test_jobs.py` | Pass | Real browser |
| FR-17 | Web page: small benchmark | `test_page.py`, `test_small_benchmark.py` | Pass | Real browser |
| NFR-1 | Linux, WSL and Docker on Windows and Linux | `check_docker.py`, tests in WSL | Pass | Windows: 8 of 8 at commit 64e3b08, the final code. WSL: 39 and 112 tests at d8ad6cb |
| NFR-2 | Over 1 GiB with constant memory | `test_large_file.py` | Pass | 2148 MiB, at most 18 MiB per rank |
| NFR-3 | Google's files unchanged | `git diff --stat origin/main...HEAD` | Pass | Only `parallel/`, five documents and one workflow |
| NFR-4 | Local page, one job, uploads deleted | `test_safety.py`, `check_docker.py` | Pass | |
| NFR-5 | No compiler warnings | Build with `-Werror` | Pass | GCC 13.3 |
| NFR-6 | Real measurements with their settings | `system.json` and `results.csv` of the final runs | Pass | See the table above |

## Known issues and blockers

- `tests/unit/decode_frame_test.cc` was committed before it was formatted. It is frozen, so
  the format check leaves it out.
- Two tests in `tests/web/test_safety.py` were corrected after their commit, because the
  tests contained mistakes. The owner allowed exactly these two changes.
- `OneEighthRuleTest` counts how many samples lie near the limit. It was committed with a
  wrong minimum of 100, while correct code gives 50. The owner allowed the change to 40.
- The browser tests were not run in WSL, because their setup needs a password.
- Drive C: of the owner's computer became full during a stress test that wrote the same
  file again and again. The benchmark now deletes the old output before each run and
  watches the free space. Measuring then took 3.3 GB of that drive.
- PMIx, a part of Open MPI, waits 2 seconds for `mpirun` when a rank ends. On the owner's
  busy computer this gave a failing exit code after the work was complete, once in Docker
  and probably once in WSL. `tests/e2e/slow_goodbye.c` reproduces it by stopping `mpirun`
  for 4 seconds. `psnappy-run` now returns success when the result line was printed and
  `mpirun` names exactly this reason. Crashes and other exit codes stay failures. What
  delays `mpirun` on that computer is not proven. A direct `mpirun` is still affected.
- WSL and Docker show the i5-13500H as 8 cores with 2 threads each, so the default there
  is 8 processes instead of 12. Measurements must name the process counts.
- Left open after the second review, all Low: a constructed file of millions of empty frames
  needs more memory than its size, output names near the length limit fail, a failing
  `close` has no test, and there is no `fsync` before the final rename. The first, second
  and fourth are described in `parallel/README.md`.
- Google's own `riscv64-qemu-test` workflow fails on GitHub, because a package that it
  installs no longer exists. This is not caused by our change.
- Speedup bends after 4 processes, and random data gets slower with more. Possible reasons,
  not proven: 8 of the 12 cores are slower, memory speed is shared, and process 0 writes
  everything.
