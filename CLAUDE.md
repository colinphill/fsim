<!-- SPDX-License-Identifier: Apache-2.0 -->
# fsim project rules

These rules come from the project owner. They apply to every change, by people and by agents.

## Design

- **One source of truth.** Each fact (an array's index range, the declaration a name denotes, an object's storage,
  a type's width, ...) is computed by one function or table, and every consumer asks it. Do not add a second path
  that covers some cases, or a second copy of a rule in another file. A fix goes into the single source of truth;
  if there is none, create it and delete the duplicates first. Before writing a fix, find every other place that
  answers the same question. `scripts/check_single_deciders.py` counts each fact's deciders per file; the counts only
  go down.
- **The standard decides.** IEEE 1076 (VHDL), IEEE 1800 (SystemVerilog) and the other standards' texts decide
  behavior, over what other simulators do. Read the text before matching another tool. No non-standard extensions.
- **Most-correct option**, even when it is more work. Fix the root cause, never one case of it.
- **Generated code calls runtime helpers only on genuine slow paths.** A feature is complete only when it works in
  the native kernel.
- **No name or spelling matching** where a typed identity exists; no linear scans where an index can answer.
- **A declaration used by one .cpp stays in that .cpp.**
- **Format changes reject old artifacts** with a regenerate error; no migration paths.

## Code size and structure

- **Files stay reviewable.** A source file under `src/` or `include/fsim/` holds at most 5,000 lines. A file already
  larger may shrink but never grow: its size is its ceiling, and ceilings are only lowered
  (`scripts/check_source_file_sizes.py`). A file shrinks by deleting code (a duplicate rule, dead code) or by moving
  a responsibility into its own component, never by joining lines, shortening or removing comments, or other
  reformatting.
- **New logic goes into a component with its own interface,** not into another member function of the elaboration
  `Lowerer` class (`src/elaboration/lowerer_internal.hpp`). The number of its members may only go down; types and
  data members declared inside it (in nested records too) count as members, and no field is made `mutable` so that
  `const` functions can write it.
- **Code moves only to give it a real boundary.** Splitting a file without separating its responsibility adds
  churn and removes no duplicate path; each move proves that no behavior changed.

## Test corpus

- **At most 1,000 VHDL/SystemVerilog test files** (the target; the existing tests are being consolidated). A new
  regression check goes into the existing test file for its topic and language edition, as one more assertion whose
  message names what it checks. A new file only for a new topic, or for a test whose purpose depends on the design's
  structure (scheduling, grouping, kernel fast paths, save/restart, foreign interfaces).
  `scripts/check_test_corpus_size.py` holds the count to a ceiling that only goes down.
- Error tests share files too: several expected diagnostics per analysis or elaboration file; run-time error cases
  selected by top-level unit (or by a generic or define) in one file per topic.
- Merging existing tests into topic files is approved, as long as no coverage is lost: every merged check must fail
  when its assertion is broken, observe the same values as the original test, and still fail on each build the
  original failed on. Changing what a test expects still needs the owner's approval.

## Code analysis

- **Use the code index** (the codebase-memory MCP server, where it is set up). Find functions, callers, callees and
  definitions with the codebase-memory MCP tools (`search_graph`, `trace_path`, `get_code_snippet`, `query_graph`),
  not by grepping files. Use text search only for literal strings, comments and non-code files, or where the index
  reports a gap.
- **Reindex after changes:** run `index_repository` (mode `fast`) after every batch of source edits, and after a
  pull, rebase or worktree switch, before relying on the index again.

## Correctness

- **Measure before fixing.** Confirm a cause with a probe, trace or profile; no "suspected" fixes. A fix that did
  not work is rolled back, not stacked on.
- **Refusing is better than a wrong value.** A change that makes a previously refused design run must prove the
  result right (a test with known answers or a generated oracle).
- **Self-checks are independent.** A verify-mode check derives its answer from the standard and the source data,
  never by calling or copying the rule it checks. Every self-check has a guard test that corrupts the checked data
  and shows the check fires. Changes to self-checks are reported to the owner.
- **Never game a check.** Never relabel, re-key, exempt or known-list a failing check: fix the behavior or leave it
  failing.
- **Every failure found is recorded and scheduled.**

## Tests

- New tests are welcome, as checks in their topic's file (see Test corpus). Editing what an existing test checks
  needs the owner's approval.
- A new fixture must fail on the build before the fix, where that applies; a fast-path fixture must fail with the
  fast path broken.
- Tests and measurements run in fresh workspaces. Performance comparisons are interleaved A/B runs of installed
  builds, report memory (RSS) too, and apply to SystemVerilog as well as VHDL.

## Process

- Verify every change on the debug build before building the release version.
- Batch several changes per build; full suites before a gate; an independent audit of every unpushed commit
  before the gate; push only after a passing gate, and start a new gate only after the previous CI has finished.
- Freeze before a push: only regression fixes and what the pre-push checks find.
- Do not create or change files in the tree while a gate or test suite runs.
- Keep the tree clean: remove old build trees, artifacts and temporary directories after each push.
