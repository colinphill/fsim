<!-- SPDX-License-Identifier: Apache-2.0 -->
# fsim project rules

These rules come from the project owner. They apply to every change, by people and by agents.

## Design

- **One source of truth.** Each fact (an array's index range, the declaration a name denotes, an object's storage,
  a type's width, ...) is computed by one function or table, and every consumer asks it. Do not add a second path
  that covers some cases, or a second copy of a rule in another file. A fix goes into the single source of truth;
  if there is none, create it and delete the duplicates first. Before writing a fix, find every other place that
  answers the same question.
- **The standard decides.** IEEE 1076 (VHDL), IEEE 1800 (SystemVerilog) and the other standards' texts decide
  behavior, over what other simulators do. Read the text before matching another tool. No non-standard extensions.
- **Most-correct option**, even when it is more work. Fix the root cause, never one case of it.
- **Generated code calls runtime helpers only on genuine slow paths.** A feature is complete only when it works in
  the native kernel.
- **No name or spelling matching** where a typed identity exists; no linear scans where an index can answer.
- **A declaration used by one .cpp stays in that .cpp.**
- **Format changes reject old artifacts** with a regenerate error; no migration paths.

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

- New tests are welcome. Editing an existing test needs the owner's approval.
- A new fixture must fail on the build before the fix, where that applies; a fast-path fixture must fail with the
  fast path broken.
- Tests and measurements run in fresh workspaces. Performance comparisons are interleaved A/B runs of installed
  builds, report memory (RSS) too, and apply to SystemVerilog as well as VHDL.

## Process

- Batch several changes per build; full suites before a gate; an independent audit of every unpushed commit
  before the gate; push only after a passing gate, and start a new gate only after the previous CI has finished.
- Freeze before a push: only regression fixes and what the pre-push checks find.
- Do not create or change files in the tree while a gate or test suite runs.
- Keep the tree clean: remove old build trees, artifacts and temporary directories after each push.
