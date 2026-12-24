# Implementation plan

Roadmap for [specs.md](specs.md). Status and evidence are in
[Progress.md](Progress.md), and the rules for working are in [AGENTS.md](AGENTS.md).

**How to read a task.** Each task is one or more Red-Green-Refactor cycles. "Test
first" is what the failing test checks. A box is ticked only when the task's tests
are green and `Progress.md` has the result. "After" lists the tasks that must be
finished first.

## Verification commands

These become available as the tasks create them. All run from the repository root.

| Name | Command | From |
| --- | --- | --- |
| BUILD | `cmake -S parallel -B build/parallel && cmake --build build/parallel -j` | 0.1 |
| UNIT | `ctest --test-dir build/parallel -L unit --output-on-failure` | 0.1 |
| E2E | `python3 -m pytest parallel/tests/e2e -m "not large"` | 2.3 |
| PROTO | `ctest --test-dir build/parallel -L prototype --output-on-failure` | 3.4 |
| WEB | `python3 -m pytest parallel/tests/web` | 7.1 |
| DOCKER | `python3 parallel/tests/docker/check_docker.py` | 8.2 |
| LARGE | `python3 -m pytest parallel/tests/e2e -m large` | 5.3 |
| GOOGLE | `cmake -S . -B build/google && cmake --build build/google -j && build/google/snappy_unittest` | now |

## Planned layout

```text
parallel/
  CMakeLists.txt
  src/             C++ program
  tools/           psnappy-run launcher, benchmark and graphs (Python)
  web/             Flask server and page
  tests/unit/      GoogleTest
  tests/e2e/       pytest, runs the real program
  tests/web/       pytest, server and browser
  tests/prototype/ frozen files from pull request 1
  Dockerfile, compose.yaml, requirements.txt, README.md
.github/workflows/parallel.yml
```

## Milestone 0: foundation

Outcome: an empty project that builds and runs one test.

- [x] **0.1 Build and test setup.** Test first: a GoogleTest that calls a missing
  `StreamHeader()` and expects the 10 bytes from `framing_format.txt`. Then the CMake
  project, with warnings treated as errors for our code only. After: none.
  Covers FR-1, NFR-3, NFR-5. Verify: BUILD, UNIT.

## Milestone 1: one chunk

Outcome: correct frames in memory, without MPI.

- [x] **1.1 Masked CRC-32C.** Test first: the published RFC 3720 values, an empty
  input, and the same data at different lengths and alignments. After: 0.1.
  Covers FR-1. Verify: UNIT.
- [x] **1.2 Write a frame.** Test first: header bytes and length for data that
  compresses, data that does not, 1 byte, and exactly 64 KiB. After: 1.1.
  Covers FR-1, FR-5. Verify: UNIT.
- [x] **1.3 Read a frame.** Test first: every frame from 1.2 comes back. Wrong
  checksum, bad Snappy data, short body and more than 64 KiB are rejected with a
  reason. After: 1.2. Covers FR-2, FR-8. Verify: UNIT.
- [x] **1.4 Index frames.** Test first: data, padding, skippable and repeated
  identifier frames. Reserved types, cut headers, cut bodies and a missing
  identifier are rejected with their position. After: 1.3. Covers FR-2, FR-8,
  FR-11. Verify: UNIT.

## Milestone 2: parallel compression

Outcome: `psnappy compress` works at any process count.

- [x] **2.1 Divide the work.** Test first: for many file sizes, chunk sizes, batch
  sizes and process counts, every chunk belongs to exactly one rank, in the order of
  specs 5.1. Includes 0 chunks and fewer batches than ranks. After: 0.1.
  Covers FR-5, FR-6, FR-7. Verify: UNIT.
- [x] **2.2 Options.** Test first: valid commands, defaults and each invalid value.
  After: 0.1. Covers FR-5, FR-6, FR-8. Verify: UNIT.
- [x] **2.3 Compress with MPI.** Test first: at 1, 2, 3, 4 and 8 processes,
  `cramjam` turns our file back into the input, for the sizes in specs 7. After: 1.2,
  2.1, 2.2. Covers FR-1, FR-7, FR-11. Verify: E2E.
- [x] **2.4 Same file every time.** Test first: identical `.sz` files across process
  counts, batch sizes and repeated runs, for each tested chunk size. After: 2.3.
  Covers FR-3, FR-5, FR-6. Verify: E2E.

2.4 may pass at once, because 2.3 already writes in order. In that case, show that
the test can fail by breaking the order on purpose in an uncommitted change, and
record it in `Progress.md`.

## Milestone 3: parallel decompression

Outcome: full round trip, compatible with other tools.

- [x] **3.1 Decompress with MPI.** Test first: round trip at every tested process
  count, chunk size and batch size. After: 1.3, 1.4, 2.4. Covers FR-2, FR-7, FR-11.
  Verify: E2E.
- [x] **3.2 Files from other tools.** Test first: files made by `cramjam`, and files
  with padding, skippable frames and joined streams. After: 3.1. Covers FR-2.
  Verify: E2E.
- [x] **3.3 Damaged input.** Test first: changed bytes, cut files and wrong formats,
  with the damage on rank 0 and on another rank. Error, exit code 1, no output, no
  hang. After: 3.1. Covers FR-8, FR-9. Verify: E2E.
- [x] **3.4 Prototype check.** Copy `check_roundtrip.cmake` and `make_test_data.cc`
  from pull request 1 unchanged and register them with ctest. After: 3.3.
  Covers FR-1, FR-2, FR-3, FR-8. Verify: PROTO, and the files are identical to the
  ones on the pull request 1 branch.

## Milestone 4: safe and easy to use

Outcome: strict behaviour and a default process count.

- [x] **4.1 Protect output files.** Test first: refusal without `--force`,
  replacement with it, the old file kept after a failure, input equal to output
  refused, and no temporary file after an error. After: 3.3. Covers FR-9, FR-10.
  Verify: E2E.
- [x] **4.2 Launcher.** Test first: core counts from recorded processor layouts,
  including fast and slow cores mixed, the `-n` option, paths with spaces, and exit
  codes passed through. After: 2.3. Covers FR-4, NFR-1. Verify: E2E.

## Milestone 5: measuring and memory

Outcome: trustworthy numbers and bounded memory.

- [x] **5.1 Result line.** Test first: every key from specs 6.2 is present, sizes match
  the files, and the speed follows from size and time. After: 3.1. Covers FR-12,
  NFR-6. Verify: E2E.
- [x] **5.2 In-memory mode.** Test first: correct output, `mode=memory`, and zero
  read and write time inside the measured part. After: 5.1. Covers FR-13.
  Verify: E2E.
- [x] **5.3 Large file and memory.** Test first: a round trip over 1 GiB, and peak
  memory compared with 256 MiB, using the limit in AC-6. After: 4.1. Covers FR-1,
  NFR-2. Verify: LARGE.

## Milestone 6: benchmark

Outcome: one command from measurement to graphs.

- [x] **6.1 Benchmark files.** Test first: exact sizes, the same bytes for the same
  seed, text that compresses and random data that does not. After: 0.1.
  Covers FR-14. Verify: E2E.
- [x] **6.2 Run and save.** Test first: a tiny run writes one CSV row per run and the
  system description. A failed run stops the benchmark and is never saved as a
  result. After: 4.2, 5.2, 6.1. Covers FR-14, NFR-6. Verify: E2E.
- [x] **6.3 Graphs.** Test first: medians, speedup and efficiency from a hand-made
  CSV match values calculated by hand, and every graph has a title, labels and units.
  After: 6.2. Covers FR-14. Verify: E2E.

## Milestone 7: web page

Outcome: everything in the approved summary works in a browser.

- [x] **7.1 Settings and jobs.** Test first: upload, status and download for both
  operations, invalid settings, and errors from the program shown as text. After: 4.2,
  5.1. Covers FR-15, FR-16. Verify: WEB.
- [x] **7.2 Limits and safety.** Test first: over 1 GiB refused, a second job refused,
  uploads and old results deleted, listening on the local address only, requests from
  other websites refused, and strange file names harmless. After: 7.1. Covers FR-15,
  NFR-4. Verify: WEB.
- [x] **7.3 Page.** Test first: a real browser uploads, compresses, downloads,
  decompresses and compares the bytes, then changes each setting and sees an error.
  After: 7.2. Covers FR-15, FR-16. Verify: WEB.
- [x] **7.4 Small benchmark.** Test first: starting it in the browser shows graphs from
  its own CSV. After: 6.3, 7.3. Covers FR-17. Verify: WEB.

## Milestone 8: packaging

Outcome: one start command, and tests at every push.

- [x] **8.1 GitHub tests.** A new workflow runs BUILD, UNIT, PROTO, E2E, WEB, formatting
  and a sanitizer build. After: 3.4. Starts here and grows with later milestones.
  Covers NFR-1, NFR-5. Verify: a green run on the branch.
- [ ] **8.2 Docker.** Test first: a script that starts the container, makes a round trip
  through the web page and the command line, and checks that the port is local only.
  After: 7.4. Covers NFR-1, NFR-4. Verify: that script on Linux and on Windows.
- [ ] **8.3 README.** Instructions for Linux, WSL and Docker, each run exactly as
  written. After: 8.2. Covers NFR-1. Verify: every command run from a clean copy.

## Milestone 9: measurements

Outcome: real results from the owner's computer.

- [x] **9.1 WSL or Docker.** Short comparison, then choose one and record why.
  After: 8.3. Covers NFR-6. The owner plugs the computer in and leaves it idle.
- [ ] **9.2 Final measurements.** The full set in specs 9. After: 9.1. Covers FR-14,
  NFR-6. Verify: the CSV has every setting with 5 runs.

## Milestone 10: verification, pull request and review

Outcome: a reviewed pull request that waits for the owner.

- [ ] **10.1 Full verification.** Every command above from a clean copy, plus GOOGLE,
  every acceptance criterion and the requirements table. After: 9.2. Covers AC-1 to
  AC-9.
- [ ] **10.2 Pull request.** With the content listed in `AGENTS.md`. After: 10.1.
- [ ] **10.3 Independent review.** Fix confirmed findings test-first and repeat until no
  Critical or High finding is open. Repeat 9.2 if a fix can change the speed.
  After: 10.2.

## Milestone 11: report and slides

Outcome: documents ready to send. They stay out of this repository.

- [ ] **11.1 Report.** PDF, English, at most 3 A4 pages. After: 10.3.
- [ ] **11.2 Slides.** PDF, editable PowerPoint and Obsidian friendly Markdown, with new
  images and few words. After: 11.1.
- [ ] **11.3 Final report to the owner.** Results, evidence, limitations and Definition
  of Done status. After: 11.2.
