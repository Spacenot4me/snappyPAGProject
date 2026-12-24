# Instructions for agents and developers

## Project

A program that compresses and decompresses one file with several MPI processes,
using Google's Snappy codec, plus a local web page and a benchmark. This
repository is a copy of [google/snappy](https://github.com/google/snappy). Our own
code goes into `parallel/`.

| File | Role |
| --- | --- |
| [specs.md](specs.md) | Source of truth for approved requirements. |
| [plan.md](plan.md) | Tasks, their order, tests and verification commands. |
| [Progress.md](Progress.md) | Current state, evidence, decisions and next steps. |

When resuming work, read `Progress.md`, then the current task in `plan.md`, then
the requirements it names.

## Approval gates

- No production code before the owner approves `specs.md` and `plan.md`.
- Never expand or reduce the scope silently. Stop and ask when a decision changes
  approved scope, architecture or constraints.
- Never merge a pull request without the owner's approval.

## Repository structure

- `parallel/`: all code of this project. `plan.md` shows the layout inside it.
- `third_party/googletest`: test framework, a git submodule.
- Everything else, including the root `CMakeLists.txt`, `README.md` and
  `testdata/`, belongs to Google and **must not change**. The exceptions are the
  five project documents and `.github/workflows/parallel.yml`.

## Commands

Set up Ubuntu or WSL:

```sh
sudo apt install build-essential cmake openmpi-bin libopenmpi-dev clang-format
git submodule update --init
```

Google's own tests, available now:

```sh
cmake -S . -B build/google && cmake --build build/google -j
build/google/snappy_unittest
```

Python packages for the tests and tools, in a virtual environment:

```sh
python3 -m venv parallel/.venv && . parallel/.venv/bin/activate
pip install -r parallel/requirements-dev.txt
```

The commands for our code are in the table at the top of `plan.md`. They work once
the task named beside each one is done. When one starts to work, keep that table
and `parallel/README.md` correct.

Open MPI refuses to run as root. In a throwaway container only, set
`OMPI_ALLOW_RUN_AS_ROOT=1` and `OMPI_ALLOW_RUN_AS_ROOT_CONFIRM=1`.

## Test Immutability Policy (Mandatory)

* Once a test has been written, it becomes immutable without the owner's explicit permission.
* Never modify, delete, disable, skip, rename, or comment out an existing test without the owner's approval.
* Never change assertions, expected values, tolerances, fixtures, mocks, or test inputs without the owner's approval.
* Never modify testing configurations to bypass failing tests.
* If a test fails, fix the implementation, not the test.
* If you believe a test is incorrect, explain why, provide supporting evidence, propose the exact changes, and wait for the owner's explicit approval.
* You may add new tests without permission, provided they do not alter existing tests or their behavior.
* These restrictions apply to all agents, including independent review subagents.
* No exceptions, including during refactoring.

**When a test counts as written.** The owner decided that a new test becomes
immutable when it is committed, after it has failed for the expected reason. Until
that commit, mistakes in the new test itself may be corrected.

Google's tests and the files in `parallel/tests/prototype/` are immutable from the
start.

## TDD workflow (Mandatory)

For every feature and bug fix:

1. **Red.** Write a test for the required behaviour. Run it and confirm that it fails
   for the expected reason, not because of a typo or missing tool.
2. Commit the test alone, with the message `test: ... (red)`. It is now immutable.
3. **Green.** Write the minimum code that passes. Run the test, then the related
   existing tests.
4. Commit the code with the message `feat: ...` or `fix: ...`.
5. **Refactor.** Improve the code without changing behaviour. Run the tests again and
   commit separately.
6. Update `Progress.md` with the results you saw.

- Never claim that a test passed without running it.
- If a new test passes at once, show that it can fail before relying on it, and
  record how.
- Push only when the newest commit is green. Red commits stay visible in the history.
- Every test must be green before the project is done, with none skipped or disabled.
- After a failure, rerun only what failed while fixing it. Run the complete suite at
  the end of each milestone.

## Architecture and algorithm rules

- Independent chunks of at most 64 KiB of original data, in standard Snappy framing.
- Batch `k` belongs to rank `k mod P`. Rank 0 also works, and it alone writes output.
- Memory for file data must not grow with the file size, except in `--in-memory` mode.
- Do not copy or change the Snappy codec. Call the library in this repository.
- Keep code that needs no MPI (checksums, frames, dividing work, options) in separate
  units that can be tested without MPI.
- Every error on any rank must end all ranks with a failing exit code. No hangs.
- Starting processes is the launcher's job. The web page and the benchmark use it and
  never build their own `mpirun` command.
- Do not add OpenMP, CUDA, dictionary overlap or parallel output writing. `specs.md`
  excludes them.
- Correctness comes before speed. Measure before claiming that a change is faster.

## Coding conventions

- C++17 in Google style. Format our files with `clang-format --style=Google`. Python is
  formatted and checked with `ruff`.
- Our code compiles without warnings. Warnings are errors for our targets only.
- Prefer small functions and the standard library. Add a dependency only when `specs.md`
  names it or the owner agrees.
- Comments explain why, not what. Keep them short.
- Never pass user input through a shell.

## Git and pull requests

- Work on a feature branch, never directly on `main`. Keep commits small.
- Never rewrite pushed history.
- Pull request 1 is a prototype. Leave it open and unmerged. Reuse a piece only when a
  new test requires it.
- Do not commit measurements of other machines as final results, secrets, build output,
  the report or the slides. This repository is public.
- Before opening the pull request, run the full verification in `plan.md` milestone 10
  and fill in this table with evidence:
  `| Requirement ID | Expected behavior | Verification | Result | Evidence |`.
  Report checks that could not be run.
- The pull request contains: summary, implemented requirements, architectural decisions,
  algorithms, test results, benchmark results, known limitations, instructions to
  reproduce, and the Definition of Done checklist.

## Independent review

After the pull request is opened, a separate reviewer with a fresh context examines it.

- Give the reviewer only `specs.md`, `AGENTS.md`, the source, the tests and the diff. Do
  not give your own conclusions or say that the code is correct.
- The reviewer checks correctness, complexity, compliance, missing requirements, edge
  cases, test quality, races and deadlocks, bottlenecks, maintainability, documentation,
  unnecessary complexity and regressions, and runs the tests independently.
- Each finding has a severity (Critical, High, Medium or Low), file and line, problem,
  evidence, impact and recommended correction.
- Check each finding yourself. Fix confirmed ones test-first, push, verify and ask for
  another independent review. Continue until no Critical or High finding is open, and
  record the rest in `Progress.md`.
- If no independent reviewer is available, say so. A self-review does not replace it.

## Documents

- `specs.md` changes only with the owner's approval.
- Tick a box in `plan.md` only when its tests are green.
- Update `Progress.md` after every task, with results that were actually seen.
- When behaviour changes, update the documents in the same commit.
- Do not write calendar dates as limits in any project document.
