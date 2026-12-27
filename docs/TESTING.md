# Testing Strategy

Status: foundation stage. The harness described here exists and is
exercised by two tests; the module-specific suites arrive with their
milestones.

## 1. Principles

1. **Business logic is tested without infrastructure.** Grading rules,
   answer-key parsing, and recognition decisions are pure functions over
   value types — they must be testable with only a compiler and CTest.
2. **Images are fixtures, not mocks.** Imaging/recognition tests use
   checked-in fixture images plus *synthetically generated* sheets
   (rendered by a small helper from a layout description), giving exact
   ground truth and coverage of edge cases (skew, noise, ambiguous
   marks).
3. **The UI is smoke-tested, not unit-tested.** Qt Widgets code is kept
   thin (views delegate to modules); manual test checklists cover the
   workflows. A Qt Test-based GUI smoke test may be added later if
   regressions justify it.
4. **Every bug fix lands with a regression test** that fails before the
   fix.

## 2. Harness

- Tests are **plain C++ executables** using the dependency-free header
  `tests/support/TestMacros.hpp` (self-registering `EXAM_TEST_CASE`
  functions, `EXPECT_TRUE` / `EXPECT_EQ` macros) and registered with
  CTest.
- Rationale: the highest-value suites (grading, key parsing) target code
  with no Qt/OpenCV dependencies, so the harness deliberately requires
  nothing but a C++17 compiler. This also keeps the suite runnable in
  minimal CI images.
- Trade-off: no fixtures/parameterized tests/death tests. If the suite
  outgrows the macros, the agreed upgrade path is **GoogleTest via
  vcpkg** (or **Qt Test**, already implied by Qt). Migration is
  mechanical because tests are small executables; this swap requires a
  new dependency and therefore explicit approval.
- Conventions:
  - Target names: `test_<module>_<topic>` (e.g. `test_core_version`).
  - CTest names: `<module>.<topic>` (e.g. `core.version`).
  - One executable per topic keeps link times and failure isolation
    good; shared helpers go in `tests/support/`.

## 3. Test levels by module

| Module        | Level                | What is verified                                                       |
|---------------|----------------------|------------------------------------------------------------------------|
| `core`        | unit                 | value-type invariants, version plumbing (exists today)                 |
| `grading`     | unit (exhaustive)   | single/multi-choice scoring, partial credit, wrong/blank/multiple marks, points arithmetic, tie-breaks in summary |
| `imaging`     | integration (fixtures) | deskew accuracy on synthetic skew, corner detection, layout detection on good/degraded sheets |
| `recognition` | integration (fixtures) | marked vs blank bubbles, threshold margins, ambiguous marks flagged, model inference against golden labels |
| `capture`     | unit + manual        | file import (formats, ordering); camera: manual checklist (device enumeration, frame grab) |
| `storage`     | integration          | schema round-trip: save → reopen → equal values; migration of schema versions |
| `export`      | unit                 | CSV quoting (commas, quotes, newlines, unicode), column order, empty results |
| `ui`/`app`    | manual checklist     | workflow walkthroughs; kept in `docs/` when added                      |

Performance smoke test (M4+): processing one 12 MP sheet through
imaging + geometry recognition in < 2 s on the reference machine.

## 4. Running the tests

```bash
# Windows (from repo root, after configuring once)
cmake --preset windows-msvc
ctest --preset windows-msvc-release

# Linux
cmake --preset linux-debug
ctest --preset linux-debug

# Any platform, verbose single test
ctest --test-dir out/build/<preset> -R core.version --output-on-failure
```

## 5. Continuous integration (planned, not set up)

- GitHub Actions on `windows-latest`: configure + build + ctest with
  the `windows-msvc` preset and vcpkg manifest, dependency cache on the
  vcpkg binary cache. Added together with M2 (when the vcpkg manifest
  lands) so the pipeline tests something meaningful.
- Optional later: `ubuntu-latest` job running the dependency-free
  `core`/`grading` suites to guard Linux portability of domain logic.

## 6. Current suite

| CTest name         | Executable              | Verifies                                        |
|--------------------|-------------------------|-------------------------------------------------|
| `core.version`     | `test_core_version`     | version string/number match the CMake project version |
| `support.framework`| `test_support_framework` | the test harness itself: failure counting, macro evaluation order |
