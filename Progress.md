# Progress

## Status

**Phase 4, implementation.** `specs.md` and `plan.md` are approved.

| | |
| --- | --- |
| Current task | 9.2 Final measurements, to be repeated |
| Next task | 10.1 Full verification |
| Completed tasks | Milestones 0 to 7, tasks 8.1 and 9.1 |
| Remaining tasks | Milestones 8 to 11 |
| Review status | Not started. It follows the pull request. |

## Next steps

1. Docker and WSL checks, then measurements on the owner's computer.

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
| Unit tests | 34 passed |
| Whole program tests, without the large file | 70 passed |
| Frozen check from pull request 1 | 5 passed (1, 2, 3, 4 and 8 processes) |
| File of 2148 MiB with 4 processes | Round trip identical. Peak memory at most 17 MiB per rank when compressing and 18 MiB when decompressing, against 17 and 17 MiB for 256 MiB. |
| Benchmark files, runs, failures, disk use and graphs | 34 passed |
| Web page: requests, safety, real browser, small benchmark | 36 passed |
| Docker check, as root and as another user | 8 of 8 passed |
| README commands for Linux and Docker, in a clean copy | All worked, except `apt` and `playwright install`, which were not repeated |
| All five jobs of the `parallel` workflow on GitHub | Green at commit 22d4112 |
| Address and undefined behaviour sanitizers | Unit tests and 33 whole program tests passed |

Tests that passed at once were shown to fail with a deliberate, uncommitted mistake:

| Test | Mistake that makes it fail |
| --- | --- |
| Same file for every process count and batch size | Rank 0 takes batches in order of arrival |
| Files of other tools | Skippable or uncompressed frames not handled |
| Failure keeps the old file, and leaves nothing behind | Temporary file not deleted |
| Constant memory | Whole file kept in memory |

There are no benchmark results yet.

## Known issues and blockers

- `tests/unit/decode_frame_test.cc` was committed before it was formatted. It is frozen, so
  the format check leaves it out.
- Two tests in `tests/web/test_safety.py` were corrected after their commit, because the
  tests contained mistakes. The owner allowed exactly these two changes.
- On the owner's computer, the Docker check passed (8 of 8) and the program ran in WSL.
  The README's test section was not run in WSL, because it needs a password.
- Drive C: of the owner's computer became full during a stress test that wrote the same
  file again and again. The benchmark now deletes the old output before each run and
  watches the free space. Measuring then took 3.3 GB of that drive.
- The first final measurement was incomplete and disturbed by a screensaver. It will be
  repeated.
- PMIx, a part of Open MPI, waits 2 seconds for `mpirun` when a rank ends. On the owner's
  busy computer this gave a failing exit code after the work was complete, once in Docker
  and probably once in WSL. `tests/e2e/slow_goodbye.c` reproduces it by stopping `mpirun`
  for 4 seconds. `psnappy-run` now returns success when the result line was printed and
  `mpirun` names exactly this reason. Crashes and other exit codes stay failures. What
  delays `mpirun` on that computer is not proven. A direct `mpirun` is still affected.
- WSL and Docker show the i5-13500H as 8 cores with 2 threads each, so the default there
  is 8 processes instead of 12. Measurements must name the process counts.
- Google's own `riscv64-qemu-test` workflow fails on GitHub, because a package that it
  installs no longer exists. This is not caused by our change.
- Speedup will probably bend after 4 processes on the owner's computer, because 8 of its
  12 cores are slower.
