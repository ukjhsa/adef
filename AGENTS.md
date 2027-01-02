# ADEF Repository Engineering Guide

Concise repository-level invariants and workflow commands for working in ADEF.

## Where to Look First

- **Project map** (subsystems, algorithm-to-code mapping, component registration checklist, test index): [`doc/architecture.md`](doc/architecture.md)
- **Supported algorithms & paper references**: [`doc/algorithms.md`](doc/algorithms.md)
- **Detailed architecture & design notes**: [`doc/documentation.md`](doc/documentation.md)
- **Public API contracts & JSON schemas**: header files directly under [`include/`](include)

Integration branch is `develop`. Repository-facing documentation, code comments, error messages, commit messages, and pull request descriptions are written in English.

## Canonical Build & Local Verification

- **Unified local verification** (runs in an isolated temp directory without modifying git state or existing `build/` folders):
  ```sh
  # Full pre-PR gate: configure, build, CTest, Python unit tests, config check, and working-tree parity
  python3 scripts/verify_local.py

  # Fast iteration loop (skips parity; still runs JSON config/registry consistency check)
  python3 scripts/verify_local.py --quick

  # Standalone JSON configuration & PrototypeManager registry consistency check
  python3 scripts/verify_configs.py

  # Reuse a CMake preset and enforce CI warning strictness
  python3 scripts/verify_local.py --preset ninja-release --warnings-as-errors
  python3 scripts/verify_local.py --preset debug-asan-ubsan --quick
  ```
- **Standard CMake presets** ([`CMakePresets.json`](CMakePresets.json), requires CMake >= 4.4; manual `cmake -B build` remains supported for CMake >= 3.15):
  - `release`, `debug`, `debug-asan-ubsan` (non-MSVC GCC/Clang static build), plus `ninja-release`, `ninja-debug`, `ninja-debug-asan-ubsan`.
  - Single-command workflow: `cmake --workflow --preset release` (or `--preset ninja-release`).
- **Adding C++ tests**: register new suites in root [`CMakeLists.txt`](CMakeLists.txt) via `adef_add_cpp_test(<name> [NEEDS_SOURCE_DIR] [TIMEOUT <sec>])` so warning flags, sanitizer propagation, output directory, and default `120` s timeouts stay uniform.
- **Adding framework components**: follow the Extension & Registration Checklist in [`doc/architecture.md`](doc/architecture.md#4-extension--registration-checklist) (`include/`, `src/CMakeLists.txt`, `src/adef.cpp`, `CMakeLists.txt`, `example/`, `doc/algorithms.md`).

## Numerical & RNG Parity Invariants

- **Preserve `BIT-EXACT` parity on untouched algorithms**: refactors and non-behavioral changes must keep floating-point evaluation order and `Random` draw order unchanged across all built-in configs (`config.json` and `example/*.json` excluding `example/fully_exp.json`).
- **Declare intentional behavior changes explicitly**: pull requests default to `Parity-Allow-Changed: none` (see [`.github/PULL_REQUEST_TEMPLATE.md`](.github/PULL_REQUEST_TEMPLATE.md)). When a change intentionally alters specific algorithm outputs, list only those config IDs in the PR description (`Parity-Allow-Changed: SaNSDE, SDE` or `Parity-Allow-Changed: all` for framework-wide changes) and pass matching `--allow-changed` locally. All unlisted configs remain strictly enforced as `BIT-EXACT` by [`.github/workflows/parity-check.yml`](.github/workflows/parity-check.yml).
- **Avoid brittle cross-STL random snapshots in CTest**: C++ `<random>` distributions (`std::uniform_int_distribution`, `std::uniform_real_distribution`, `std::normal_distribution`, `std::cauchy_distribution`) vary across `libstdc++`, `libc++`, and MSVC STL. Do not hardcode exact distribution sample snapshots in cross-platform CTest suites; assert same-platform determinism, JSON-vs-direct-C++ equivalence, structural/range invariants, or use deterministic `Random` test doubles. Use `scripts/verify_parity.py` for same-toolchain bit-exact comparison against `merge-base`.

## Code & Public API Documentation Conventions

- **Contract-only Doxygen comments in `include/`**: document only guarantees not inferable from signatures (thrown exceptions, preconditions, ownership/cloning semantics, required `Repository::parameters()` keys, and concise JSON configuration keys/defaults). Do not add boilerplate comments or duplicate [`doc/documentation.md`](doc/documentation.md) or [`doc/architecture.md`](doc/architecture.md).
- **Self-documenting implementation (`include/` and `src/`)**: prefer clear naming and cohesive decomposition over explanatory "what" comments. Keep non-Doxygen comments only for irreplaceable external *why* rationale (e.g., cross-phase lifecycle invariants, IEEE-754 edge cases, or STL caveats), limited to a single line.

## Change Summaries & Verification Notes

- Cite only **actually executed commands and observed outcomes** in change summaries and PR `Verification` sections (e.g., exact command lines, CTest and Python `unittest` counts, parity verdict, and `Parity-Allow-Changed` scope).
- Clearly label any check not run locally (such as MSVC CI verification when developing on another toolchain).
