# Progress

## Status

**Phase 3, project documents.** The requirements are approved. `specs.md` and
`plan.md` are waiting for the owner's approval. No production code has been written.

| | |
| --- | --- |
| Current task | Owner approval of `specs.md` and `plan.md` |
| Next task | 0.1 Build and test setup |
| Completed tasks | None. The interview and the requirements summary are finished. |
| Remaining tasks | All tasks in `plan.md`, 0.1 to 11.3 |
| Review status | Not started. It follows the pull request. |

## Next steps

1. The owner approves or changes `specs.md` (section 11 first) and `plan.md`.
2. Start task 0.1 with a failing test.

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
| A test is frozen when it is committed after failing for the right reason | Owner's choice. Typos in a new test can still be corrected before that. |

## Test and benchmark results

Checked on Ubuntu 24.04 with GCC 13.3, CMake 3.28 and Open MPI 4.1.6, before any code
of this project:

| Check | Result |
| --- | --- |
| Google's `snappy_unittest`, release build | 25 passed. Google ships 1 more disabled (`DISABLED_MoreThan4GB`). |
| `cramjam` 2.15.1 reads a file written by the prototype | Original bytes recovered |
| Prototype reads a file written by `cramjam` | Original bytes recovered |

The last two show that the reference library suits the tests. They say nothing about the
new program. There are no benchmark results yet.

## Known issues and blockers

- Docker has not been tried yet. The development container has no running Docker service,
  so task 8.2 needs GitHub's machines and the owner's computer.
- Speedup will probably bend after 4 processes on the owner's computer, because 8 of its
  12 cores are slower.
