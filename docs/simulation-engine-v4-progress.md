<!-- SPDX-License-Identifier: Apache-2.0 -->

# fsim engine v4: progress log

This is a running record of the migration in
[simulation-engine-v4-plan.md](simulation-engine-v4-plan.md): what has been built, how it maps
to the plan's phases, the latest measurements, and what comes next. The newest entries are at
the top of §4. Nothing here is committed yet unless a commit is named.

## 1. Targets

| Goal | Verilog (`original_throughput`) | Mixed (`mixed_throughput`) |
|---|---:|---:|
| Contract | ≤15 s median total Wall, with Verilog ≤1.05× mixed | ≤15 s |
| D6 "industry-leading" (≥3× faster than xsim) | ≤ about 5.6 s total | ≤ about 4.6 s total |
| Plan budget (§4) | ≤6 s total, ≤2 s simulation loop | the same |

Every target also requires exact Vivado parity on the deterministic round-2 fixtures (13
`THRU`/`STIM_SUMMARY` lines) and HDL report parity with the reference engine.

## 2. Current status (2026-10-07)

**2026-10-25 (Stage D, retirement bundles 1-2):** the legacy per-process LLVM JIT
is deleted from the non-test code (`src/compiler/llvm_jit*`, `src/compiler/llvm/`,
the `application_executor*` services, the app-layer JIT setup block and AOT
receipts). `--engine compiled` is an alias of v4; `fsim_compiler` holds only
`static_kernel_codegen.cpp`. The region/frontier runtime (bundle 3) is still
present but unreachable. The numbers below predate the removal.

Paired qualification `v4-p1-pair-10071004` (7 pairs, CPU 9, fresh caches, frozen
candidate `.local-artifacts/v4cand-p1-10071004`) against the HEAD control:

| Case | Leg | Compile | Elaborate | Setup + simulation | Total |
|---|---|---:|---:|---:|---:|
| Verilog | v4 | 0.59 | 2.85 | **2.95** | **6.38** |
| Verilog | HEAD | 0.64 | 5.60 | 24.82 | 31.21 |
| Mixed | v4 | 1.13 | 2.85 | **3.30** | **7.27** |
| Mixed | HEAD | 1.23 | 3.20 | 20.85 | 25.33 |

Phase 1 exits with these numbers. D6 (about 5.6 s and 4.6 s totals) is still open.
**D6 throughput criterion met.** Two paired campaigns after the D6 work (§4) each time
xsim in the same session:

| Campaign | Mixed fsim / xsim | Speedup | Verilog fsim / xsim | Speedup |
|---|---:|---:|---:|---:|
| `v4-d6a-pair-1007` | 4.73 s / 15.62 s | 3.31× | 4.59 s / 19.54 s | 4.26× |
| `v4-d6b-pair-1007` | 4.82 s / 15.10 s | 3.13× | 4.94 s / 18.63 s | 3.77× |

The xsim figures are the preflight's single samples; the fsim figures are medians of 7
pairs.
- **Correction (corpus run).** With 3 xsim samples per case (`v4-corpus-1007`, below),
  mixed_throughput's xsim median is 12.82 s. Against it, the D6 candidate reaches only
  2.85× (4.50 s), not 3.13×. The single 15.10 s preflight sample overstated the margin.

**D6 on the corpus (`v4-corpus-1007`, frozen candidate `v4cand-d6b-1007`).** These are
`perf_campaign.py` runs, 3 samples each, CPU 9, `FSIM_STATIC_KERNEL=1`. All ten cases
pass stimulus parity against Vivado.

| Case | fsim | xsim | Speedup |
|---|---:|---:|---:|
| original_throughput | 4.43 s | 15.80 s | 3.57× |
| mixed_throughput | 4.50 s | 12.82 s | 2.85× |
| codex (6 cases) | 2.93–3.13 s | 8.74–9.89 s | 2.92–3.31× |
| mixed_codec | 19.54 s | 25.05 s | 1.28× |
| original_codec | 30.90 s | 27.64 s | 0.89× |

D6 is therefore **not met on the corpus**: the codec cases miss widely, and
mixed_throughput and three codex cases sit just under 3×. Work in progress is logged
in §4 (2026-10-07: corpus).
- **Same-session comparison.** The second campaign ran on a slower VM: the HEAD control
  took 5–7% longer. Comparing against xsim timed in the same session removes that drift.
- **Earlier targets.** The 5.6 s and 4.6 s targets assumed 16.9 s and 13.8 s for xsim;
  the campaigns measure 15.1–19.5 s.
- **Open: D6's second clause** (simulation within 2× of a 2-state cycle-based
  reference) is **measured and not met** (§4, 2026-10-07 Verilator reference).
  - Verilator 5.052 runs the Verilog throughput fixture in 0.30 s.
  - fsim's simulate phase takes 2.65 s, 8.8× Verilator; its run phase alone takes
    1.67 s, 5.5×.
  - The owner deferred the clause to Phase 6 on 2026-10-07. Until then, D6 is the
    first clause on the corpus.
  - The wider corpus is not assembled yet. The older table below records the
    2026-10-06 state.

### 2026-10-06 (late) state

Times are fresh-workspace runs on CPU 9 in seconds, kernel on (`FSIM_STATIC_KERNEL=1`),
without profiling. `FSIM_PROFILE_KERNEL` adds about 25% to the run phase and
`FSIM_PROFILE_PHASES` inflates elaboration, so neither is used for timing. Repeated runs
delete `.fsim/cache/llvm-native` first: a warm native cache for the testbench saves about
0.9 s and is not allowed under the fresh-cache protocol (`r37-analysis/tools/rep.py` does
this). Wall times on this VM drift by 5–10% over hours, so small changes are judged by
instruction counts (`perf stat -e instructions:u`).

| Phase | Verilog: HEAD | Verilog: v4 | Mixed: HEAD | Mixed: v4 |
|---|---:|---:|---:|---:|
| Compile | 0.87 | 0.89 | 1.54 | 1.6–1.7 |
| Elaborate | 5.6 | **3.7** | 3.1 | **3.1** |
| Simulate (wall) | ≈11.5 | **≈9.6** | 21.5 | **≈8.9–9.5** |
| **Total** | **≈18** | **≈14.2** | **≈26** | **≈13.6–14.4** |

Elaboration on Verilog went from 55.8G instructions (HEAD) to 29.6G, with the snapshot
byte-identical.

**Test suite.** 37 tests fail on the committed HEAD build as well. They are the
same-named failures, built from the exported HEAD tree with tests, and include the
scheduling witnesses, the native region route tests, the closure audits and
`windows-llvm-contract`. The one failure new to the working tree,
`fsim.native-path-io` (the kernel perf map bypassed `support::native_fs`), is fixed.

### Phase exit criteria

A phase is committed when it meets the plan's exit criteria (owner, 2026-10-06: one commit
per completed phase).

| Phase | Exit criteria (plan §7) | Status |
|---|---|---|
| 0 Contract, harness, corpus | contract approved, harness running, baselines recorded | partial: the `FSIM_KERNEL_VERIFY` replay harness and parity scripts exist; contract doc and corpus not yet |
| 1 Verilog slice | exact parity, simulation ≤3 s, total ≤10 s | **met** on 2026-10-07 (paired run `v4-p1-pair-10071004`): Verilog setup and simulation 2.95 s, total 6.38 s; mixed total 7.27 s; Verilog/mixed 0.88; both transcripts identical to the reference engine, Vivado preflight passed |
| 2 VHDL and mixed | mixed parity, Verilog within 5% of mixed, `rs-vhdl` parity | **met** on 2026-10-06 (paired run below): mixed parity; `rs-vhdl` parity on every testbench that elaborates (5 of 8; the other 3 fail elaboration on HEAD too); Verilog/mixed 1.005 |
| 3 Front-end time | both throughput cases ≤15 s median (paired protocol) | **met** on 2026-10-06 (paired run below): Verilog 13.47 s, mixed 12.80 s |

## 3. Mapping to the plan

| Plan item | State | Where |
|---|---|---|
| §3.2 Verilog: levelized Active evaluation, NBA commit | done | `src/runtime/simir_static_kernel.cpp` |
| §3.2 VHDL: exact deltas | done (one kernel round = one delta, and one host delta at mixed boundaries) | same, `vhdl_` mode |
| §3.2 VHDL: delta-depth collapsing, as-if | not started | — |
| §3.3 Supernodes/partitions, dirty bits | Verilog only: per-instance partitions, level buckets | `build_partitions` |
| §3.4 Narrow native values, 4-state dual-rail | done (KIR) | `simir_static_kernel_ir.hpp`, `simir_kernel_word_ops.hpp` |
| §3.4 Logic9 internal to `std_logic` | done: dual-rail words, 'U' shadow masks, and deoptimization for W/L/H/'-' | `simir_static_kernel_compiled.cpp` |
| §3.4 Wide values without copy-on-write | partial: field reads from wide slots; wide registers still go through the reference evaluator | |
| §3.5 Contiguous signal arena | done (kernel-owned signals) | kernel `arena_` |
| §3.6 Hidden nets readable on demand (D3) | done (`materialize`) | `prepare_signal_observation` hook |
| §3.7 Generated code per canonical template, not per process | done (LLVM, about 740 templates for mixed) | `src/compiler/static_kernel_codegen.cpp` |
| Phase 0 harness: frozen-oracle comparison | partly done: `FSIM_KERNEL_VERIFY` replays every compiled VHDL run on the reference evaluator | §4 |
| D5 whole-design fallback | done (planner disables the kernel with a reason) | `elaborated_design_static_kernel.cpp` |

## 4. Log

### 2026-11-21: Gate BD2 build E1: structural HIR and anchors, scan-free lookups (V8), compile-time loop labels and homographs (sweeps `e1b2v`, frozen `e1b2`)

E1 is the first build of gate BD2. It adds the structural HIR fields the later builds read (construct denotations, loop targets, statement predefined operations, association conversions, the nested formal-subelement marker, alias-target and conversion anchors; VHDL HIR schema 28) and the STANDARD catalog rows the 2019 text has (DIRECTION, FILE_OPEN_STATE, FILE_ORIGIN_KIND, READ_WRITE_MODE, TO_BSTRING aliases). It also carries the V8 fix folded in by the owner after the gate BD push: no lookup over a design-sized table is a linear scan.

**Contents:**
- **Scan-free lookups:** `CompiledDesign` record positions stay valid across in-place HIR writes (currency = table storage + size + structure generation; a grown table is caught up, a moved or shrunk one re-indexed, never searched); `Hir::find_*` through dense id indexes; every primary whole-table loop over design-sized tables in semantic, elaboration, the static-kernel planner and the app (six worker rounds) answered from an index in `CompiledDesign::LookupIndexContent` (superset index + the old predicate, table order). Writers of key fields report `note_structure_changed`. `FSIM_VERIFY_LOOKUP_INDEXES=1` compares cached indexes with a fresh build after every unreported change and aborts on a difference; `fsim.semantic.verify-lookup-guard` checks that it does.
- **Analysis:** `exit L` / `next L` naming no enclosing loop = FSIM-VHDL-NAME-001, unlabeled exit/next outside a loop = new FSIM-VHDL-LOOP-001 at compile (10.11/10.12); same-region non-overloadable homographs = FSIM-VHDL-NAME-004 at compile (12.3); a component name with more than one visible candidate after 12.3/12.4 ranking = VHCOMP-002 (no profile pick); formals matched by declaration id, linker formals by interned symbol, structural formal parts (no unmarked single-choice conversion), a user DEALLOCATE is not the implicit one, block/generate labels as actuals rejected by their construct denotation.
- **Build #1 regressions (fixed in one incremental build):** an unused hub index keyed on a type mark's analysis-stored selection went stale in every design with an access type to a user type (verify-mode abort: 11 ctests, nvc 19, vests 65); the native-path and run-state classification checks; the guard test's `cmake -E env` wrapper.

**Changed results (each accepted by the owner):** loop labels at compile (NAME-001 / LOOP-001); unmatched_overload_top VHCOMP-012 -> BIND-019 and same-region duplicate components removed from tests; d7_duplicate_variable and vests tc2632 = NAME-004 (was ELAB-053); strict matches (formals by id, no unmarked single-choice conversion, user DEALLOCATE, READ/WRITE/FLUSH first-actual heuristic deleted, linker formals by symbol); tests asserting on unreported in-place writes now report them (guard test added); nvc issue494 no longer falsely rejected at elaboration (VHFILE-005), it fails at run time as expected (5.5.2); vests tc1899 adds VHNAME-015; fixtures t35-t47 (t36/t38 rewritten: 'POS needs a type prefix; t42 = FSIM-FE-VHSTD-003); scan-conversion edges (identity-checked find_unit, class parameters through the body scope, extended identifiers case-sensitive per 15.4.3, ordered nested-handle copies, a missing SV modport is an internal error instead of undefined behaviour).

**Verification** (Release, frozen `e1b2`): ctest with `FSIM_VERIFY_LOOKUP_INDEXES=1` -LE uvm 2384/2384, -L uvm green; five corpora in verify mode, 0 aborts:

| Suite | d8gg passed / total | e1b2v passed / total |
|---|---:|---:|
| ivtest | 2621 / 2911 | 2621 / 2911 |
| nvc | 1253 / 1482 | 1253 / 1482 |
| sv-tests | 1496 / 1497 | 1496 / 1497 |
| vests | 3660 / 3665 | 3660 / 3665 |
| vhdl-compliance | 63 / 72 | 63 / 72 |

Diagnostic codes equal d8gg except the three accepted cases above.

**V8 (compile instructions, Release, `ab.py`):** mixed_codec 16.37G (d8g) -> 8.31G (bbg3 3.80G), TOTAL 72.28G -> 59.26G (bbg3 48.20G). Profile of the rest: 20% the per-lookup currency check (compares every table's storage, also for VHDL-only lookups; owner: first item of E2), 17% VhdlResolution (deleted in E6), about 17% the analysis-rule Validator. REGRESSION vs d8g on the SystemVerilog-only cases: codex 6.11G -> 6.59G (+7.9%, wall 0.90 -> 1.00 s; bbg3 6.27G), original 1.28G -> 1.38G (+7.8%); profile: eager builds of every hub index (`build_lookup_indexes` + `build_extended_lookup_indexes`, about 4%) and the currency check (about 2%). E2 acceptance: every V8 case at or below d8g.

**Next (owner 11-21):** E2 starts with the cheaper currency check and a verify-mode shadow of the old whole-table loop at every site converted in E1 (old answer vs new, abort with the site), proven by E2's verify ctest and corpora; then E2's own items (real fixed/float/VITAL/Synopsys sources).

### 2026-11-21: Gate BD closed: VHDL analysis at compile time (names, types, rules), precompiled standard libraries, SystemVerilog lookup through symbols, gate-run fixes (`0ae0b2ba` .. D8, sweeps `d8gg`, `d8gga`)

Gate BD makes `fsim compile` analyze VHDL: names (12.1-12.4), expression types (9.3, 12.5) and the analysis rules are decided once at compile and stored; elaboration reads the stored results (strict: a missing stored result in an analyzed unit is an internal error) instead of resolving by spelling. The owner extended the plan's 8+1 builds to 11+1 (D2 split into D2, D2-sites-2, D2b; D4 into D4a/D4b) and granted the D8 gate-run builds 11 to 17 (d8a..d8g). Items the gate did not finish are in gate BD2 (owner 11-21: no item is cut to BE, every item lands in its scheduled build E1..E9).

**Contents:**
- **D1 (`0ae0b2ba`):** identifiers interned once by both lexers (`support::SymbolId`: case-folded for VHDL 15.4, exact for SystemVerilog 5.6); `Unit::analyzed` stamp, cross-library anchors `{library unit, declaration ordinal}` rebound by position at link; `StandardDeclaration` generated from the STANDARD catalog with edition gating; TIME'VALUE; kernel strings are fsim-defined (no generated code reads library layouts).
- **D2 (`75f29c2e`), D2-sites-2 (`13d75ab7`):** STD and IEEE (std_logic_1164, numeric_std/bit, the 2008 `_unsigned` packages, math_real, textio, env) are real declarations, compiled at build time per edition (1987..2019) into managed libraries (`share/fsim/lib/<cache>/vhdl-<edition>/{std,ieee}`) and mapped read-only in every workspace; native bodies bind through generated intrinsic ids, and about 600 spelling sites read the native identity. 1993/2002 STD_LOGIC_VECTOR is a distinct type; 1987 TEXTIO has ENDLINE.
- **D2b (`89c6f4a3`):** UVM 1.2 and 2020.3.1 precompiled as library `uvm`, mapped by `compile.sv.uvm_release` (default 2020.3.1, `none` for no library), loaded only when a source names `uvm_pkg`; a source package `uvm_pkg` beside a mapped release is FSIM-UVM-LIBRARY-001.
- **D3 (`04b57942`):** name analysis through region symbol tables: visibility, hiding, homographs, use clauses and expanded names; FSIM-VHDL-NAME-001/002/003 at compile.
- **D4a (`11f85cb9`), D4b (`d64b9d77`):** expression typing (complete-context overload resolution, universal operands, implicit operations per edition, attributes, named associations); FSIM-VHDL-TYPE-001/002/003 at compile; `Expression::type` is the one stored type.
- **D5 (`7390c58f`):** SystemVerilog HIR builders look names up through scope symbol indexes; `C::T` through the enclosing class body (8.25.1).
- **D6' (`0c6490d8`):** elaboration and specialization read stored names, picks and type marks; stored selections are anchored through object projection; strict by default (exemptions by recorded reason: names through package instances, members of projected packages, BD2 V4).
- **D7 (`48c9d61a`):** the analysis rules run at compile on every analyzed architecture (Validator analysis mode: no rule decided from a generic's value, an actual or unknown bounds), replacing the elaborate-each-architecture check and its whitelist; range direction stored once in the HIR; a package body replacement no longer obsoletes the package's users (13.5).
- **D8 (this commit, builds 11 to 17):** the D8 gate run of d7 found 88 sweep losses vs `bc7g` and 17 cocotb losses introduced in D2..D5 (build-to-build replays had hidden them); all but the clifton pair were legal sources. Fixed in the typing (bounds, universal ranges, conversions in formal parts, expanded operator names, aliases, generic-type results, 2019 TO_STRING and file literals, a 25 GB compile runaway), the name analysis (synthesized declarations, copied nodes, late use clauses, nested packages, protected body regions), and elaboration (NUMERIC_STD "="/"/=" of different widths had been folded to a constant since D2, the 1164 logical length check, widths, conversions, label prefixes). Every procedure call now uses the compile-time 12.5 pick: the legacy link pass had discarded the typing's procedure picks (nvc issue801). 51 new `tests/fixtures/compliance/d8_*` fixtures, one per root cause. Rule from D8: every corpus replay also compares against the last pushed gate baseline.

**Changed results (each accepted by the owner):** listed per commit (D2-sites-2, D2b, D3, D4a reviewed 11-20; D6', D7, D8 asked before their commits). D8: strict TYPE-002 for one-argument `std.env.to_string(trec)` (2019 5.3.3.3 vs STD.ENV, an LRM defect; nvc issue1381, stdenv1, stdenv5, vhdl-compliance tb_011 excluded); vests clifton `input'range'left` pair excluded (16.2); nvc gensub7, vhdl-compliance tb_099, FILE_OPEN_STATE objects and d8_formal_part_overload deferred to BD2 with held fixtures; BIND-056 skipped for types named through package instances / interface packages (restored in BD2 E3); library name as operand = TYPE-001; dynamic_width pins ELAB-HIR-001; vests tc3006 accepted at compile (D7 c1).

**Gate run** (frozen archive `d8g`): ctest -LE uvm 2370/2370, -L uvm 120/120; targeted replay of the build-16/17 targets first (issue801, issue881, synopsys3, tc154, tc145, tc1905, three fixtures), proven beforehand on a debug-symbol scratch copy (owner 11-21: prove before any build). Sweep `d8gg` vs `bc7g`: no unexplained new failure (only the accepted cases above); vs `d7g` 83 fixed. AOT `d8gga` equals `d8gg` in every suite. Crash audit: bounds22/23 only (pre-existing in bc7). cocotb 2.1 and master, Verilog and VHDL, all pass, +0 -0 against `bc7`. collapse_fuzz 200 seeds, 0 failures, 4183 kept. Windows syntax sweep 1650 TUs, 0 failures.

**Results:** frozen archive `d8g`, BASE `bc7g`/`bc7ga` (AOT `d8gga` is identical to `d8gg`).

| Suite | bc7g passed / in scope | d8gg passed / in scope | Excluded (d8gg) |
|---|---:|---:|---:|
| ivtest | 2621 / 2621 | 2621 / 2621 | 290 |
| nvc | 1257 / 1257 | 1253 / 1254 | 228 |
| sv-tests | 1496 / 1496 | 1496 / 1496 | 1 |
| verilator | 2069 / 2069 | 2069 / 2069 | 346 |
| vests | 3663 / 3663 | 3660 / 3661 | 4 |
| vhdl-compliance | 65 / 65 | 63 / 64 | 8 |

Against bc7g: nvc has three new exclusions (the TO_STRING ruling) and one failure, gensub7 (BD2 E4); vests has two new exclusions (clifton) and one failure, tc3006 (D7 c1, accepted); vhdl-compliance has one new exclusion (tb_011) and one failure, tb_099 (BD2 E8).

**Next:** gate BD2 (E1..E9 + R: structural HIR and anchors, real fixed/float/VITAL/Synopsys sources, generic-instance re-analysis, package-body analysis, V6 for instances, implicit dereference and the operator enum, residue), then BE, BF; D6 last.

### 2026-11-18: Gate BC closed: observer hooks on demand, FST and VCD per the LRM, typed system routines, kernel coverage, string formatting, monitors and sampled values, covergroup options, assertion instance callbacks, cached frame environment, gate-run fixes (`ca246c86` .. `45556185`, sweeps `bc7g`, `bc7ga`)

Gate BC closes under the closure plan of 11-18: the gate ends at block S, and blocks V (VHDL analysis pass), H (occurrence table) and U (UVM as generated code) become gates BD, BE and BF. A finding outside the gate's items is logged in `.local-artifacts/followups/next-gate-found.md` with a probe and not fixed, unless this gate caused it. The 24 commits after checkpoint TA (`c6284ae7`) are below; the plan's five builds plus two the owner granted for the gate-run losses (builds 6 and 7).

**Contents:**
- **Deep nesting (`ca246c86`, `45556185`):** every recursive statement walk after parsing, and every step that recurses per expression operand, continues on a fresh stack segment (`support::with_stack`, fibers on Windows): the parser's `parse_expression`, the class resolver's `resolve_expression`, `lower_hir_expression` and the HIR queries it calls (width, domain, signedness, scalar kind, constant integer, string checks, value type). A 1000-deep nesting of each statement form and a 1500-level `?:` chain compile, elaborate and simulate (the 512-level chains of ivtest `br_gh330` and verilator `t_math_cond_huge` had overflowed the 8 MB stack at elaborate). A name declared twice in one scope with different kinds is FSIM-SV-SEM-478 (3.13), and child instances get every elaboration rule with their own parameters.
- **Constraints (`b458d070`):** constraint names bind where they are declared (8.14, 18.5) and with-clause names in the randomized handle's static class (18.7), lowered to exact run-time keys.
- **Observer hooks on demand (`e285967b`, `a763f670`, `1d9426d8`):** kernels, debug-point kernels included, compile without statement-start write flushes and VHDL variable-store reports; the writers of watched signals and owners of hooked variables are re-JIT in one parallel batch when an observer attaches (owner, 11-17). Container value references are indexed by signal.
- **Waveforms (`3bdd77a6`, `5c8c9fd8`, `f63a4aa9`, `f48f7b6f`, `0877427f`, `2945ed05`):** an instance inside a VHDL generate is no trace root of its own; FST writes value changes in several blocks (any trace length) and stores std_logic as libfst symbols (owner, 11-17); VCD and FST names and block scopes agree; `$dumpvars` takes the run trace's object filter (21.7.2.2); VCD and FST `$var` follow each SystemVerilog object's kind (21.7.2.1), VHDL signals stay `wire`.
- **Typed system routines and results (`a2b76920`, `04372388`, `5b66d211`, `07b9eab2`):** a system task or function is resolved once into `support::SystemTf` (20.1, 21.1) and readers take it from the call; system function and built-in method results carry their clause's type, so typeless mailbox messages of any call have it (15.4.9). `$simtime`, `$srandom` and `$get_inst_coverage` are removed (not IEEE 1800-2023; owner, 11-17).
- **Kernel instructions for more members (`13d0a8a3`, `72b6c500`, `07b9eab2`, `0877427f`, `30dde80b`):** code coverage counts through `KOp::coverage` on every tier; string formatting (`$sformatf`, VHDL TextIO WRITE, `'IMAGE`/`'VALUE`, TO_HSTRING) calls the reference's pure routines; `$monitor` no longer hosts the signals it prints; real arithmetic gives the host's default NaN; the kernel owns the Preponed values and clocked histories of the signals its members sample (16.5.1, 16.9.3).
- **Covergroups (`2945ed05`, `ae8c20e1`):** instance options per instance (19.7), procedural option reads and writes, coverage per 19.11 with no goal scaling (owner, 11-18), coverpoint and cross queries through an instance and `cg::cp::` (19.9), type options per Table 19-3.
- **Assertions, SDF, arrays, VHDL STRING (`3ec7e356`):** VPI `cbAssertionStart`/`Success`/`Failure` on sequence and property instances (39.4.2), per-bit SDF retime, sparse kernel arrays, any with-expression in locators, VHDL STRING values in shaped storage (F114).
- **Frame environment (`dda2dff0`, `f8ce0abc`, item 102):** each kernel member run copies one cached template of its frame's environment, refreshed when `Impl::kernel_environment_revision` moves; every input bumps it (plusargs, assertion-start binding, the fork spawn filter, each coverage mutator, a run-state load, net-delay grafts, debug-local hooks and a value-change watch attached mid-run). Item 102 closes at the level reached (D6 3.30x geomean, 3.36x minimum simulate; owner, 11-18); the rest is a later performance item, and D6 runs once at the end of all gates (owner).
- **Gate-run fixes (`45556185`, builds 6 and 7):**
  - Parallel kernel domains: a delayed write a lane logs is a domain effect, so the leader's merge delivers it, and a partition with gated members stays on the leader after a re-plan. Both were reachable with `FSIM_KERNEL_THREADS=4` alone (`vpi-gate-split` lost delayed gate outputs); new tests `vpi-gate-split-mt` and `vpi-gate-split-batches`.
  - `FSIM_KERNEL_VERIFY` replays hooked VHDL variable stores at the instruction's own operation (this also corrects hooked compiled VHDL members in generic mode or after a deopt), keeps every variable the callbacks deposit or force, and starts from the exact registers ('U' and weak masks).
  - `C::T` with the unadorned class name is T itself in C (8.25.1), resolved from the parser's name components; the owner counts its identifier comparison as name matching, so it is to be reworked through declaration ids (next-gate list). A dotted name's receiver keeps the parser's class selection, so `C#(1)::v.x` reads `C#(1)`'s `v` (a wrong value since `0877427f`).
  - VHDL: an empty string literal is a null STRING 1 to 0 (9.3.2), a STRING object held as text is assigned and compared as text, an unconstrained constant takes its bounds from its value (5.3.2.2).
  - Corpus runner: `$simtime` is an Icarus system task extension, out of scope like `$abstime`.

**Changed results (each accepted by the owner):** verilator `t_enum_size` (6.19), `t_func_complex`, `t_func_complex_noinl`, `t_queue_back` (13.5.2) and `t_tri_select_eqcase` (order-dependent; already excluded at TA) are out of scope under strict LRM rules; the 12 ivtest cases that call `$simtime` are out of scope. The covergroup and coverage value changes are listed in `2945ed05` and `ae8c20e1`.

**Gate run** (frozen archive `bc7`, `45556185`): ct4 strict, verify and mt4 2275/2275; ct4 normal 2272/2275 with `fsim.application.systemc_matrix_hierarchy_2` aborted and its two dependents not run: the application test fixture names its temporary directory from the steady clock only, so two parallel test processes can share one and the first to finish removes it (passes on three reruns; fixed in the next gate's first build). cocotb 2.1 and master, Verilog and VHDL, all pass, +0 -0 against `bbg3`. collapse_fuzz 200 seeds, 0 failures. Census: planned equals admitted in every suite, JIT and AOT. Against `bc5` (the first gate run) the sweeps gain the seven fixed cases (ivtest `br_gh330`, verilator `t_math_cond_huge`, `t_class_extern2`, `t_virtual_interface_gen_for_ref`, nvc `access3`, vests `tc987`, `tc988`) and lose none; JIT and AOT agree.

**Cleanup:** removed the build-4 trial archives `.local-artifacts/fsim-archive/bc4p` and `bc4x1`..`bc4x4`, and the build-6 worker worktrees `/home/colin/projects/fsim-wt-bc6-{a,b,c,d}` (A, B and D merged with every added line present; C's rejected specializer change kept as `.local-artifacts/followups/bc6-worker-c-specializer-rejected.patch`).

**Results:** frozen archive `bc7`, BASE `bcTA2g`/`bcTA2ga` (AOT `bc7ga` is identical to `bc7g`).

| Suite | bcTA2g passed / in scope | bc7g passed / in scope | Excluded (bc7g) |
|---|---:|---:|---:|
| ivtest | 2633 / 2633 | 2621 / 2621 | 290 |
| nvc | 1257 / 1257 | 1257 / 1257 | 225 |
| sv-tests | 1496 / 1496 | 1496 / 1496 | 1 |
| verilator | 2073 / 2073 | 2069 / 2069 | 346 |
| vests | 3663 / 3663 | 3663 / 3663 | 2 |
| vhdl-compliance | 65 / 65 | 65 / 65 | 7 |

### 2026-11-17: Gate BC checkpoint TA: native kernel containers, strings, random draws and real math, typed markers and identities, typed built-in methods, huge VPI memories, streaming unpack, typed patterns and block typedefs, debugger scopes, typedef aliases, mailboxes of any type, associative reads, loop variables, random stability (`d9609b05` .. `8bb3d234`, sweeps `bcTA2g`, `bcTA2ga`)

This is checkpoint TA of gate BC (plan `.local-artifacts/followups/gate-bc-plan-1114.md`). It covers the 30 commits after checkpoint T's `35a54585` (`d9609b05` .. `c70b7380`) and the uncommitted change for item 92 (objects created by class services are seeded from the calling thread, IEEE 1800-2023 18.14.1). It closes items 56-57, 59 (kernel containers, strings, random draws, bit counts, real math and bit streams; the items' remaining stages stay open), 58, 60-68, 71, 73-76, 78-81, 83-89, 91 and 92 in code. Items 69, 70 and 72 are in progress or partly closed by these commits, and item 90 (hierarchical references to mailboxes and semaphores) stays open as a stage of block H. The Found entries F38-F72 are on the Found list; F38, F39, F36 and F40-F72 are fixed in these commits except where the plan says otherwise.

**Contents:**
- **Native kernel containers, strings, random draws and real math (items 56, 59, F40, F41):** the static kernel compiles, with dedicated KOps and generated code and no `KOp::generic`:
  - queues, dynamic arrays and associative arrays with integral and string keys, and sparse fixed arrays (7.5-7.10), with the methods, whole-array compare, select, reductions, ordering and locators;
  - string registers and string methods, containers of strings, and string variables (6.16);
  - bit streams through queues and arrays (11.4.14);
  - random draws and shuffle, `$countones`/`$countbits`/`$onehot*` and plusargs;
  - real, shortreal and time arithmetic and the math functions (libm, as the reference calls it). Time rounds away from zero, `$rtoi` truncates, unknown bits read as zero in a real context.
  - F40 and F41 are fixed on the way: a suspended thread's string registers survive save/restart, and `FSIM_KERNEL_VERIFY` replays a thread resuming inside a callable with its frame part.
- **Retired scripts (item 57):** the V1-V3 qualification scripts and their ctests are deleted; the schema freeze composition check replaces `fsim.v3-schema-freeze`.
- **Integer string conversions and streaming unpack (items 61, 62, 65, 66; F42, F44, F47, F48):**
  - `atoi`, `atohex`, `atooct` and `atobin` are integers, so they are signed as operands (6.16.9-6.16.11).
  - A variable-size streaming unpack target takes all the remaining bits (11.4.14.4). A partial last element is an error in both engines, including the kernel's `take_container` (`DynFailure stream_partial`), and at elaboration with constant widths (FSIM-ELAB-SVSTREAM-003; 11.4.14.4, 6.24.3). A streaming-concatenation source unpacks its whole bit stream (11.4.14.3).
- **Huge VPI memories and native string NBAs (items 63, 64; F45, F46):** the 65,536-word descriptor cap is gone; words of a fixed memory have no object until one is needed and read and deposit in place. Zero-delay inertial puts to words are queued as (memory, index, value) in one batch per time slot, with cancellation of earlier puts (38.34). A 16M-word memory walks with about 129 MB resident; a 16M-word fill takes about 13 s and 1.1 GB. A nonblocking assignment to a string variable is a native kernel op (`StrOp write_object_nba`).
- **Typed markers and generated-object origins (item 60 and its Found rows):** constraint items, class method hooks, VHDL aggregate choices, SVA monitor calls, DPI call identities (C name, phase, context, argument types), interface receivers, static storage keys, predefined VHDL types, call actual roles, configuration, aggregate and specparam identities, gate driver slots and `GeneratedObjectOrigin` replace spelled `@...`/`$...`/`__fsim_` text in names, keys and node text. VPI hides generated objects by typed origin and keeps the same set of objects as before.
- **Process methods (items 67, 68; F49, F50):** `process` methods (9.7) apply to any expression whose static type is `std::process` (function and class-method results, popped queue elements, handle members); `status().name()` uses the 9.7 state names; concurrent kills in randomize keep one pending state per process. The non-LRM `completed()` is removed (an error like any unknown member) with its runtime operation `ProcessCompleted` (owner 11-16).
- **Shared header units (no item number, found by the lead):** a package in a header that separately compiled sources include is one package (26.2). Each unit records a digest of its tokens, directive context and defining file; the linker keeps one copy and the workspace catalog (version 5) lets several objects own copies of equal digest. Differing copies are refused at compile.
- **Typed built-in method calls (items 69, 70):** a method call on a string, enumeration, array, associative array or queue is resolved once into a `BuiltinMethod` (6.16, 6.19.5, 7.5-7.12), and the lowerer, specialization, constraint lowering and hierarchy read it from the call. Debug and VPI frame locals carry their callable and role (argument, result, local); a process debug local is kept per declaration and named-scope path, not per displayed name (F60).
- **Typed patterns and block typedefs (items 72-75; F53-F56):** a typed assignment pattern `T'{...}` (10.9) has the type its name selects from its scope and is rebound when linked, like a typedef or class reference. A typedef declared in a procedural block or function names one type, so a typed pattern assigns to the variable and a block enumeration declares its literals once (6.18, 6.19). `$bits` of a typed pattern is its type's width (20.6.2).
- **Debugger scopes (items 70, 79; F60, F61):** a debug local carries the named scopes enclosing it and its simple name, so an escaped name containing a period is one scope or variable (5.6.1). Each unnamed block, fork or loop that declares something is its own debugger scope named `$unnamed_<n>`, counted among its parent's such scopes in source order (owner 11-16). VPI naming is unchanged (9.3.5, 23.6).
- **Scope roles, no placeholder names (items 76, 82; F57, F64):** a semantic scope records `Scope::role` (named, unnamed block, unnamed fork, loop region, case-matches pattern variables, unlabeled process), and the lowerer, hierarchy builder, resolver, VHDL validation and VHPI read the role instead of the placeholder names.
- **Typedef aliases (item 78; F59):** a typedef that renames a type with nothing of its own is that type (6.18, 6.22.1 a): `TypeForm::alias`; structures assign to and from their aliases, an enumeration's alias has its methods, VPI typespecs keep the typedef chain (37.25).
- **Unit legality and `$typename` (items 80, 81, 83; F62, F63, F65):** the unit legality checks run for every instance's unit as that instance specializes it, once per class of equal specializations; a type parameter's actual types the unit's variables (6.20.3), so a value of another type assigned to a variable bound to an unpacked structure is rejected in every assignment-like context (10.8, 6.22.3). `$typename` of a typedef, or of a type parameter bound to one, names the type it declares with its scope (20.6.1).
- **Mailboxes (items 58, 71, 77, 87-89; F24, F52, F58, F66-F69):**
  - A typeless mailbox (15.4) carries messages of any type with their 6.22.2 identity; get, peek and `try_*` into a non-equivalent variable are a run-time error or a negative try result (15.4.5, 15.4.9). The identity is the enumeration type or class specialization with no name in it (15.4.9, 6.22.1, 8.25), and a typedef-name element is the typedef's own type.
  - A structure of packed and scalar members is a bit stream, and arrays, unions and other structures are container messages (`MailboxElementKind::container`) in typed and typeless mailboxes.
  - `vpiMessages` returns every message in order, typeless strings and containers included; an aggregate message has no one value (37.33 detail 4, 37.26 detail 1, 38.15).
  - Semaphore and mailbox methods resolve once to a typed `BuiltinMethod` with the receiver first, and discarded calls (`void'`, 13.4.1) lower to the same operation (15.3, 15.4).
- **VPI class-property arrays (item 85, F38):** a multi-dimensional fixed array property is presented one dimension at a time, and a descending range keeps its declared bounds (37.18).
- **Associative reads and loop variables (items 84, 86; F36, F39):**
  - A read of a nonexistent associative-array entry, or with an x/z index, returns the Table 7-1 default (x for a 4-state element) with a warning, and an x/z index write is ignored with a warning (7.8.6), in the interpreter, the kernel bytecode and the native code. An update statement's own element is allocated first (7.8.7).
  - A SystemVerilog for-loop variable is an ordinary variable its body may assign (12.7.1): such a loop takes the run-time loop path. FSIM-ELAB-074 is now only the VHDL rule (10.10).
- **Random stability (items 91, 92; F71, F72; 18.14.1):**
  - Each static process and static initializer takes the value of its instance's or package's initialization generator, indexed by its rank in declaration order. Every initialization generator takes the default seed, so all instances draw alike.
  - A forked thread is seeded with its parent's next value, and an object with the creating thread's value only. Randomize, randc and solver streams are named by position, not by class text (which carries the unit digest).
  - Item 92 (uncommitted): while a class allocate, method or static-method service runs for a thread (both engines, the kernel through the access boundary), the object takes the thread's next two values, drawn only when an object is created. That covers a shallow copy `new h`, objects created in methods, static factories and constructor-created members. An object created outside every thread takes the root's own `unthreaded` stream by ordinal, with no class text. The `sv_random_stability` fixture gains the shallow-copy check; it failed on the bcT16 build and passes on both engines now.

- **Checkpoint TA sweep losses (F73-F80; items 93-98, fixes of items 79 and 83):** the first TA sweeps on `bcTA` lost 44 cases (17 sv-tests, 26 verilator, 1 ivtest; the same in AOT mode). The commit after `1422d567` fixes them all:
  - Debugger scope names (fix of item 79, F73): an assertion's action block is copied to each outcome of its evaluator, so two copies of one source block shared a debugger path (`duplicate SimIR debug-local name '$unnamed_1.act.x'`; every UVM assertion case using `uvm_error`). Unnamed scopes are numbered per nearest scope of the path, each copy of a named scope gets a holder level of its own, and the error now names the duplicate.
  - Per-instance validation (fix of item 83, F74): a child instance's specialization was checked with every rule of the root validator, without its interface-port bindings (25.10) and inside generate arms its decided conditions leave out (27.5). A child is now checked for type compatibility only (6.22.3, 10.8, 10.9; the item 83 rule), and `SpecializedHirUnit::unselected_generates()` records the arms the validator skips, at the root too.
  - Item 93 (F75; 18.5.10, 18.12): a sampled domain offers uniform draws beside probe values (range ends, zero, all ones, single bits, low masks), and the implicit uniform distribution weighted them alike, so about 2.5% of draws of a constrained 32-bit value were a probe value (`t_rand_undefined_var` drew 0). Draws now weigh 2^20 against 1 for a probe (class `randomize` and `std::randomize`, only where no `dist` and no size applies), passed to the solver as per-value `value_weights`; 3000 calls run in 9.0 s (9.8 s before).
  - Item 94 (F76; 11.4.14.3): a stream assigned to a queue or dynamic array resizes it to the fewest elements as wide as the stream and zero-fills the last one; item 65's partial-element error stays for casts and unpack. Both engines, the kernel through the `stream_to_container` operand.
  - Item 95 (F77; 10.9.2): a `type: value` key also sets members of that type nested in member structures and arrays.
  - Item 96 (F78; 6.18, 9.7): process methods on elements of arrays of a typedef of `process`.
  - Item 97 (F79; 13.3.2, 25.3): a static interface task called through an interface port (directly or from a module task called by path) uses the connected instance's static formals; since `a05cfbc2` the key used the port path, so its formals fell back to frame locals and nonblocking writes to them were rejected.
  - Item 98 (F80): the parser's statement recursion and the procedural-assertion extraction walk continue on fresh stack segments (`support::with_stack`); compile had overflowed at about 190 nested `if` statements (20 KB frames). Deeper nesting still overflows later walks (item 99, open).

**Results:** see the table below (frozen archive `bcTA2`, BASE `bcT4g`/`bcT4ga`).

| Suite | bcT4g passed / in scope | bcTA2g passed / in scope | Excluded (bcTA2g) |
|---|---:|---:|---:|
| ivtest | 2633 / 2633 | 2633 / 2633 | 278 |
| nvc | 1257 / 1257 | 1257 / 1257 | 225 |
| sv-tests | 1496 / 1496 | 1496 / 1496 | 1 |
| verilator | 2073 / 2073 | 2073 / 2073 | 342 |
| vests | 3663 / 3663 | 3663 / 3663 | 2 |
| vhdl-compliance | 65 / 65 | 65 / 65 | 7 |
| cocotb 2.1 Verilog | 708 / 708 | 708 / 708 | 1 |
| cocotb 2.1 VHDL | 646 / 646 | 646 / 646 | 1 |
| cocotb master Verilog | 735 / 735 | 735 / 735 | 1 |
| cocotb master VHDL | 666 / 666 | 666 / 666 | 1 |

The first TA sweeps on `bcTA` lost 44 cases (17 sv-tests, 26 verilator, 1 ivtest; the same in AOT mode), fixed by `8bb3d234` above. On `bcTA2` the normal and AOT sweeps (`bcTA2g`, `bcTA2ga`) match `bcT4g`/`bcT4ga` case for case: 0 losses, 0 gains, the same exclusions. cocotb on `bcTA2` in all four configurations: +0 -0 against `bcT4`.

Known gap left by the loss fix (F83, item 101): a child instance is now checked for type compatibility only, so other rules (for example an unknown type, or a sized enum literal whose size differs from the base, 6.19) go unreported inside child modules, as before item 83. The corpus runner wraps every Verilator test in a shell module, so its `t` is a child: t_enum_size and t_static_elab pass only through this gap and become 6.19 exclusions when item 101 restores every rule. Item 102 (F84) tracks the D6 slowdown left after item 1: elaborate on mixed_codec is 79.29G instructions on `bcTA2` against 73.45G on `bag2` (79.89G on `bbg3`; item 1 took `vhdl_name_parts` from 2.07G to 0.77G).

ctest on the tree committed as `8bb3d234`: non-UVM 2094/2094 passed (-j24), UVM 116/116 passed (-j8; a -j16 run was killed for low memory and rerun).

**Changed test assertions (every one, with the reason):**

*Schema pins* (from `35a54585`, the checkpoint T tree; `schema_identity_test`, `application_test_artifact_phases`, `runtime_direct_artifact_rows_test`, `object_artifact_test`, `library_artifact_test`, `compiled_hir_cache_application_test`), from the commits that bumped them (`8c2c1218`, `a05cfbc2`, `79f823c9`, `b0621673`, `29fcbc46`, `89f36fd2`, `02bac56e`, `c70b7380`):
- Compiled HIR (library) 8 -> 14, and the compiled-HIR bundle 8 -> 14, with the matching rejection texts ("compiled-HIR schema 14"). Schemas 8, 9, 10, 11, 12 and 13 join the rejected prior schemas (`prior-compiled-hir-schema-v8` .. `-v13` in `object_artifact_test`; the `.fsimlib` loop is `{0..13, 15}`), and the future schema moves 9 -> 15. `compiled_hir_cache_application_test` pins the same version (9 -> 14).
- Runtime state 128 -> 135, semantic state 6 -> 9, design IR 14 -> 18 (the rejection texts read "found schema 17; required schema 18" and "found schema 3; required schema 18"), SV constraint HIR 34 -> 39, coverage 7 -> 8, VHDL HIR 16 -> 18.
- `workspace_store_test` (`df85192c`): workspace catalog version 4 -> 5. A version-4 catalog (no unit digests) joins version 3 as "recompile", and the tampered-version and foreign-table cases use 5.

In `8c2c1218`, `a05cfbc2` (typed markers; exact marker equality replaces spelling checks, so each is at least as strict):
- `systemverilog_hir_application_test`: `operands[2].text == "@dist-:/"` becomes empty text plus `ExpressionMarker::constraint_dist_divide`.
- `elaborator_expression_test`: the malformed expression sets `marker = inside_range` instead of text `@inside-range`.
- `frontend_statement_tests`, `frontend_statement_tests_part2`: inside-range choices and operands compare empty text plus `ExpressionMarker::inside_range`.
- `frontend_interface_tests`: `$__fsim_sva_tick` becomes `ExpressionMarker::sva_tick`.
- `frontend_vhdl_type_tests`, `frontend_vhdl_type_tests_part2`: aggregate choice texts `"@array"` become empty with `aggregate_choice_markers` equal to `vhdl_array_choice`.
- `frontend_vhdl_time_file_tests`: `nominal_type == "@builtin:time"` becomes `builtin_nominal && nominal_type == "time"`.
- `semantic/compiled_design_test`: the time type mark spells `time` with `builtin_declaration = true`.
- `hir_lowering_application_test`: a DPI call asserts `call_kind == dpi_import`, an empty `method_identity`, `dpi.c_name`, and the typed argument (int, not by reference, no array), instead of `@dpi:dpi_identity_c#i:i`; the DPI service callback gets the call and the actual roles and asserts `dpi.c_name` and no roles.
- `sdf_cell_resolution_test`, `vhdl_configuration_application_test`, `elaborator_sv_hierarchy_test`, `elaborator_vhdl_configuration_test`: the `__configuration` entry of `parameter_identity_values` is the `configuration_identity` field.
- `elaborator_specify_test`, `elaborator_sv_constant_test`: `@specparam:NAME` entries of `parameter_identity_values` are the `specparam_identities` entries named `NAME`.

In `a05cfbc2` (`process::completed()` removed, owner 11-16; item 67):
- `fork_application_test`, `frontend_statement_tests_part2`, `elaborator_fork_test`: `handle.completed()` becomes `status() == FINISHED` (and `|| KILLED` where the old call covered kills).
- REDUCTION: `elaborator_fork_test` drops `assert(has_operation(static_cast<ProcessCompleted*>(nullptr)))`, and `runtime_execution_lifecycle` drops the `ProcessCompleted` operations and the `value(2) == 0`, `value(4) == 1` and `value(6) == 1` checks (the Fork operation indices shift 14 -> 11 and 17 -> 14). The operation no longer exists; the status checks remain. The plan records the owner's 11-16 decision to remove `completed()` (item 67).
- REDUCTION: `semantic/compiled_design_test` drops the `marked_bit_vector_2008` resolution of `"@builtin:std.standard.bit_vector"` (status unique, builtin type `std_standard_bit_vector`). The marked spelling no longer exists (predefined VHDL types are plain names with a builtin flag, item 60); the plain-name resolution assertions of the same test stay. No separate owner approval is recorded for this removal beyond the typed-marker decision of item 60.

In `e5beb09f`, `89f36fd2` (debugger scopes, item 79, owner 11-16):
- `scoped_local_application_test`, `elaborator_process_test`: the unnamed-block local expects `root_scope.$unnamed_1.anonymous` (was `root_scope.$block_<n>.anonymous` by prefix/suffix check), and the unlabeled loop's local `root_scope.$unnamed_2.each.scratch` (was `root_scope.each.scratch`), because each unnamed scope that declares something is a debugger scope.
- `api_test` calls the new `test_lexical_scope_api` and `test_unnamed_scope_api` (added in `api_lexical_scope_test`).

In `3774718e` (item 80, 83):
- `elaborator_specialization_type_test` gains five modules and three checks: a value assigned to a variable of a type parameter bound to a struct, and an illegal nominal assignment in a child module, are rejected with FSIM-ELAB-SVTYPE-004; the matching legal host elaborates.

In `02bac56e`:
- `elaborator_selection_test`: the invalid-loop fixture `invalid_procedural_loops` (for body assigning `lane`, rejected with FSIM-ELAB-074) becomes `assigned_procedural_loops`: it elaborates, has no FSIM-ELAB-074, runs to completion and `passes` is 3 (12.7.1; item 84).
- `runtime_container_tests`: a missing entry of a 4-state associative array reads `PackedLogic4(8, Logic4::x)` (was `value(8, 0)`); 7.8.6, Table 7-1 (item 86).

In `2404e4c9` and `c70b7380`:
- `foreign_vpi_class_containers` (`.sv`, `.expected`, plugin): `grid[2][3]` and `down[4:1]` are added with expected lines for each level, by index, by multi-index, a missing index and a value array (37.18, 38.16; item 85). Extended, not reduced.
- `foreign_vpi_class_sync.expected`: `constraint operand type=vpiRefObj name=x value=5` becomes `value=9`. The pinned randomize value of the object changed because random seeds now follow the creating thread and not the class text (18.14.1; item 91, F71). The assertion pins a value the LRM does not fix, so it moved with the seeding; no output was dropped.

In `d9609b05`:
- `feature_matrix/v3_current_obligations.tsv`: `V3CUR-ABI-002` now names `cmake/CheckSchemaFreezeComposition.cmake` and `fsim.schema-freeze-composition` (was `CheckV3SchemaFreeze` and `fsim.v3-schema-freeze`). `v3_current_required_ctests.txt` lists six ctests added (`fsim.fst-release-audit`, `fsim.resource-portability-contract`, `fsim.sdf-application-release-audit`, `fsim.sdf-vital-release-audit`, `fsim.schema-freeze-composition`, `fsim.v2-input-rejection-ledger`) that now stand in for the retired V1-V3 scripts (item 57).

Working tree (item 92): `tests/fixtures/compliance/sv_random_stability.sv` gains the shallow-copy check (`copy0`/`copy1` made by `new a` from one saved randstate, then `copy0.x == copy1.x && copy0.y == copy1.y`). No other test changes.

Loss-fix commit: new compliance fixtures `sv_assertion_action_block_locals`, `sv_instance_validation_specialized`, `sv_randomize_uniform_samples`, `sv_stream_assign_widen`, `sv_pattern_nested_type_keys`, `sv_process_typedef_receivers`, `sv_interface_port_task_statics`, `sv_deep_statement_nesting` (250 levels); each fails on `bcTA` and passes on both engines. No existing test changes.

REDUCTION summary: no expected output file shrinks. Assertions removed: the `ProcessCompleted` operation and value checks (`elaborator_fork_test`, `runtime_execution_lifecycle`; owner 11-16) and the `@builtin:std.standard.bit_vector` resolution (`semantic/compiled_design_test`; item 60, no separate approval recorded).

*New tests*:
- compliance fixtures: `sv_associative_invalid_index`, `sv_block_typedef_patterns`, `sv_for_assigns_loop_variable`, `sv_kernel_associative_sparse`, `sv_kernel_container_methods`, `sv_kernel_count_bits`, `sv_kernel_queue_dynamic_array`, `sv_kernel_random`, `sv_kernel_real_math`, `sv_kernel_string_containers`, `sv_kernel_string_ops`, `sv_kernel_string_variables`, `sv_mailbox_unpacked_messages`, `sv_process_method_receivers`, `sv_random_stability`, `sv_stream_unpack_resize`, `sv_stream_unpack_stream_source`, `sv_string_conversion_signed`, `sv_string_nonblocking_order`, `sv_sync_method_receivers`, `sv_typedef_alias`, `sv_typeless_mailbox`, `sv_typename_type_parameter`;
- the elaboration error fixture `sv_stream_unpack_partial_element` and the new run-time error fixture kind `runtime_errors` (`run_runtime_error.cmake`) with `sv_stream_unpack_partial_element` and `sv_typeless_mailbox_get_mismatch` (ctests `fsim.runtime-error.*`);
- foreign fixtures `foreign_vpi_huge_memory` (16M words, both engines, inertial fills, cancellation and bridged words) and `foreign_vpi_mailbox_messages`, with plugins;
- `fsim.application.workspace-shared-header` (fixture `workspace_shared_header`);
- `api_lexical_scope_test` (lexical and unnamed scope API) and the five added prior-schema rejection cases in `object_artifact_test`;
- the six ctests of the schema/release audit set listed above.

### 2026-11-15: Gate BC checkpoint T: typed std classes and markers, defparam precedence, statement labels, sparse fixed arrays of any shape and their whole-array operations (`44c0446b`, `7494a1ff`, `2b8a062b`, `2af63b57`, sweeps `bcT4g`, `bcT4ga`)

This is checkpoint T of gate BC (plan `.local-artifacts/followups/gate-bc-plan-1114.md`). The checkpoint T commit `44c0446b` was swept as `bcT` and lost 10 cases per mode. `7494a1ff` fixes them and adds whole-array operations on sparse arrays (item 26). `2b8a062b` updates test assertions that encoded behaviour `7494a1ff` corrected. `2af63b57` fixes a cocotb loss. Items 26 (static kernel, traces and the multi-dimensional class-property VPI view are left), 35 and 43-55 are in code. Items 15, 16, 18-25, 28, 31, 37, 41, 46 and 50-60 stay open. The new findings F33, F34 and F36 are on the Found list for the owner.

**Contents:**
- **Statement labels and for scopes (items 35, 52):** a label names any statement (9.3.5), so a labeled loop names its implicit block. A for loop with several initializers is one for scope with `vpiForInitStmt` (12.7.1).
- **Typed calls, trace root and single-root dumps (items 43-45):** calls carry a typed `CallKind` {user, system}, not a leading `$`. The `__fsim_root` trace scope is a shared typed constant. A single-root VCD records root-relative names as storage aliases only; module variables are no longer dumped twice.
- **std classes and randomize (items 47, 54, 55):** `process`, `mailbox`, `semaphore` and `weak_reference` are known by typed identity. A design declaration of one of these names hides the `std` wildcard import (26.7), and `process` is no reserved word (Table B.1). Scope randomize (18.12) is a typed marker.
- **Constraint typedefs (items 48, 49):** typedef-of-time casts take the resolved built-in width. Constraint typedef casts and bind targets resolve by HIR identity.
- **Defparam precedence (item 53):** a defparam wins over an instance parameter override, and the last defparam wins (23.10).
- **Sparse fixed arrays (item 26):** an unpacked array beyond the dense storage budget is stored sparsely for any rank and for string elements. The background element comes from the initializer's default, keyed initializers work, and the form covers module and class statics. Large automatic arrays are stored sparsely too. Every element of such an array is visible to reductions, locators, ordering, compare, conditional select, streaming, `$readmem`/`$writemem`/`$fread`, `%p`, slices, VPI words and class properties, Tcl `get`/`set`, class and `std::randomize`, DPI string arrays and class HIR execution. Huge arrays have no budget refusals (owner 11-15).
- **LRM fixes found on the way:**
  - An ambiguous `?:` over unpacked arrays gives each mismatched element its Table 7-1 default (11.4.11). It used to merge the elements bit by bit (F31).
  - for and repeat loops beyond the one-million static count run at run time (12.7; F32).
  - `std::randomize` of a signed sub-word array takes its uniform range in signed order (F30).
  - A dense `reverse()` reverses string and nested elements (F29).
  - On v4, `$finish` in a final procedure skips the remaining kernel finals (9.2.3; F28).
- **Checkpoint T sweep losses fixed (F27, F35):**
  - class-handle indices of associative arrays;
  - `break` inside a `foreach` of a constant function;
  - typed pattern keys;
  - randomize element states keyed by their built-in kind;
  - the string index of typedef-element class arrays and container typedefs (the index metadata is now copied with the declarator).
- **Heap settled for the run (cocotb):** when `Interpreter::start` finishes (static initialization and the start-of-simulation callbacks), the executable returns the pages freed so far to the system (`mi_collect(true)`). For the rest of the run it keeps freed pages mapped for reuse (`mi_option_purge_delay = -1`). This goes through a `fsim::support` heap-settle routine that only the executable installs. Before this, mimalloc purged freed pages lazily at arbitrary points of the run, and because its arenas use transparent huge pages, the resident size dropped in 2 MB steps. In the cocotb_suite run one such drop (4.3 MB at checkpoint T; checkpoint S was already at 1.9 MB) fell inside `test_trigger_memory_leak.test_rising_edge_leak`'s reference window, whose limit is 2 MB, and the test failed in master/Verilog. Now every window of that test moves by 64 KiB at most, and the resident size stays flat across timer, edge and value-change windows. This is an owner FYI (queued Q15).

**Results:** see the table below (frozen archive `bcT4`, BASE `bcSg`/`bcSga`).

| Suite | bcSg passed / in scope | bcT4g passed / in scope | Excluded (bcT4g) |
|---|---:|---:|---:|
| ivtest | 2633 / 2633 | 2633 / 2633 | 278 |
| nvc | 1257 / 1257 | 1257 / 1257 | 225 |
| sv-tests | 1496 / 1496 | 1496 / 1496 | 1 |
| verilator | 2073 / 2073 | 2073 / 2073 | 342 |
| vests | 3663 / 3663 | 3663 / 3663 | 2 |
| vhdl-compliance | 65 / 65 | 65 / 65 | 7 |
| cocotb 2.1 Verilog | 708 / 708 | 708 / 708 | 1 |
| cocotb 2.1 VHDL | 646 / 646 | 646 / 646 | 1 |
| cocotb master Verilog | 735 / 735 | 735 / 735 | 1 |
| cocotb master VHDL | 666 / 666 | 666 / 666 | 1 |

The normal sweep matches `bcSg` case for case: no losses and no gains. Checkpoint T's new behaviour is covered by the new fixtures and probes, not by corpus cases. The AOT sweep `bcT4ga` matches `bcSga` suite for suite (0 losses, 0 gains). The first sweep of `44c0446b` (`bcT`) lost 10 cases per mode; `7494a1ff` fixed them (F27). On the committed tree `2af63b57`, the full non-UVM ctest passes 2016/2016 and the UVM label 116/116, and cocotb is +0 -0 against `bcS` in all four configurations. Earlier runs on this checkpoint, before the heap fix, lost `test_rising_edge_leak` in master/Verilog (`bcT2`, `bcT3`). The verilator, sv-tests and constraint subsets were rerun after a guessed randomize change was reverted, with no change. D6 not run (block P).

**Changed test assertions (every one, with the reason):**

In `44c0446b`:
- *Schema pins* (`schema_identity_test`, `application_test_artifact_phases`, `runtime_direct_artifact_rows_test`, `object_artifact_test`, `library_artifact_test`): compiled HIR and bundle 7 -> 8, runtime state 127 -> 128, design IR 13 -> 14, SV constraint HIR 33 -> 34, VHDL HIR 15 -> 16, with the matching rejection texts. These follow the typed markers and kinds in HIR and IR. Schema 7 joins the rejected prior schemas (`prior-compiled-hir-schema-v7`, the `.fsimlib` loop `{0..7, 9}`), and the future schema moves to 9.
- *`elaborator_defparam_test`*: a second defparam of the same parameter used to be rejected with FSIM-ELAB-DEFPARAM-003. It now elaborates: the last defparam wins (23.10; owner 11-15, item 53/F19). The test asserts that `lanes[1]` and `lanes[0]` have the same VALUE identity. FSIM-ELAB-DEFPARAM-003 is retired.
- *Typed markers instead of `@...` text* (exact marker equality, so `starts_with` checks became stricter). These files compare an `ExpressionMarker`, task marker or `aggregate_choice_marker`, plus its argument, instead of a spelling in `text`:
  - frontend tests: `frontend_chandle_tests`, `frontend_class_tests`, `frontend_container_tests`, `frontend_coverage_tests`, `frontend_declaration_tests`, `frontend_generate_output_tests_part2`, `frontend_package_tests`, `frontend_preprocessing_tests`, `frontend_statement_tests`, `frontend_statement_tests_part2`;
  - VHDL frontend tests: `frontend_vhdl_statement_core_tests`, `frontend_vhdl_statement_tests`, `frontend_vhdl_time_file_tests`, `frontend_vhdl_type_tests`, `frontend_vhdl_type_tests_part2`;
  - tests built from HIR: `systemverilog_hir_application_test`, `elaborator_selection_test`, `compiled_design_test` (which also drops its `@vhdl-unspecified:private` spelling setup);
  - casts: these read typed `SystemVerilogBuiltinType` / `SystemVerilogCastTarget` values.
- *`elaborator_hir_lowering_test`*: fixtures set the typed `builtin` next to the type spelling, and the scope-randomize call carries the `sv_std_randomize` marker the frontend sets (18.12).
- *`application_test_classes`*: `nominal_type == "logic"` becomes `builtin == SystemVerilogBuiltinType::logic`. *`elaborator_sv_aggregate_container_test`*: `!element_nominal_type.empty()` becomes `element_nominal_type_id.has_value()`.
- *`foreign_vhpi_stable_mixed`*: extended, not reduced. A vector port `v` is added beside `p`, so the first expected line splits into `#c p ...` and `#c v ...`, and four `v'stable` / `v'quiet` change lines at 12000000 are added. Both ports start from SV static initializers, which are not transactions (6.8, owner 11-15).
- *`foreign_vpi_statements`*: a `paired` task with `for (int a = 0, b = 5; ...)` is added, and each for loop lists its `vpiForInitStmt` assignments. Expected lines are added for both loops (12.7.1, 37.68).
- *New tests*:
  - compliance fixtures `sv_defparam_precedence`, `sv_sparse_fixed_shapes`, `sv_statement_labels` and `sv_std_class_names`;
  - `foreign_vpi_statement_labels` (labeled for and foreach as scopes, 9.3.5, 37.12);
  - `fsim.application.sv-initializer-targets` (interpreter, kernel, verified kernel);
  - resolved, forced and aggregate initializer cases in `runtime_package_static_startup_tests`.

In `7494a1ff` and `2b8a062b`:
- *`elaborator_hir_lowering_test`*: a repeat of 1,000,001 iterations was a rejection test (FSIM-ELAB-073). It now elaborates and runs to completion with `q == "1"`, because a loop of any length is legal (12.7).
- *`elaborator_selection_test`*:
  - `repeat (1000001);` becomes a positive test: it elaborates and runs to completion.
  - The invalid-loop fixture drops its 1,000,001-iteration for loop, which is now legal, and checks FSIM-ELAB-074 alone. That rejection is itself on the Found list as F36: 12.7.1 allows a for body to assign its loop variable.
- *`elaborator_function_test`*: `merged_fixed = 1'bx ? f(8'h50) : f(8'h58)` expects every element all X (`bval == 0xff`, the Table 7-1 default for `logic [7:0]`); it was the bitwise merge (`bval == 0x08`). 11.4.11.
- *`sv_function_application_test`*: element 1 of an ambiguous `?:` over `byte` arrays (52 versus 99) expects 0, the Table 7-1 default for `byte`, in the value table, the returned array and the VCD (`b00000000`). It was the bitwise merge, 32. 11.4.11.
- *`runtime_container_tests`*: the merged element of an ambiguous select expects `XXXXXXXX` (11.4.11).
- *Run-state classification*: `interp.impl finish_in_final` is scratch (S). A `$finish` in a final procedure sets it and ends the run, so it is false at every save point; the save audit checks it idle.
- *New fixture content*: `sv_sparse_fixed_shapes` covers whole-array operations on two `int [0:2^25-1]` arrays, an ambiguous select over `logic [3:0] [0:2^24-1]` arrays, and an automatic `int [0:2^26-1]`.

**Windows:** no mingw syntax sweep at this checkpoint; it runs only at the final commit of the full closure gate (owner 11-15).

### 2026-11-15: Gate BC checkpoint S: block S (part 1 in 3cba265e, part 2 here), VPI statement and scope model, static initializers, typed markers (this commit, sweeps `bcSg`, `bcSga`)

This commit is checkpoint S of gate BC (plan `.local-artifacts/followups/gate-bc-plan-1114.md`; owner decisions in memory `gate-bc-decisions-1114`). Part 1 (3cba265e, committed without a sweep and pushed together with this commit) held items 2-9, 11-14 and 27; this commit adds the rest of the block S work done so far and carries the sweep and cocotb results for both parts. Items 15, 16, 18-26, 28, 31, 33b, 35-37 and 41 stay open for the next builds of the gate; findings made after 11-15 are on the plan's Found list for the owner (F1-F10).

**Contents:**
- **VPI statement and scope model (items 30, 38):** `vpiExpectStmt` keeps the expect statement through frontend, SV HIR and codec (37.73; property spec, pass and else statements, the generated monitor hidden from statement walks); match patterns are typed expression kinds (`vpiAnyPattern`, `vpiTaggedPattern`, `vpiStructPattern`, 37.72), `if (e matches p)` stays an if with a `vpiMatchOp` condition, and pattern bind variables are declarations of a match scope per case item (12.6); procedural concurrent assertions are reached from their scope, not the statement walk (16.14.6, 37.12); generated SVA objects are hidden by a typed synthesized flag. A procedure's `vpiStmt` is its begin-end; an unnamed begin/fork that declares items is a scope object, as are for and foreach loops (37.12 details 1-3); strict naming (owner 11-14): an unnamed scope and everything in it has no `vpiFullName` and is not found by name (9.3.5, 6.21), loop variables of unlabeled loops included (owner-accepted 11-15). Hierarchical references into a block under an unnamed scope are errors (`fsim.elaboration-error.unnamed_scope_hierarchical`). Module, interface, program and generate type parameters are `vpiTypeParameter` objects with param assigns (37.28; item 38). One record type for every `vpiParamAssign` form (item 10; kept before block H with its path keys, H3b swaps the keys).
- **Unnamed-scope variables and static initializers (items 30(e2b), 33):** variables of unnamed begin/fork blocks get static storage signals like named-block statics (owner 11-14). Static variable declaration initializers run once, before any initial or always procedure, in a typed startup phase `ProcessStartupPhase::declaration_initializer`, ahead of `cbStartOfSimulation` (6.8, 6.21, 10.5, 38.36.3). An initializer write is initialization, not a transaction (owner 11-15): no event and no VHDL transaction for a plain target on both engines (`foreign_vhpi_stable_mixed`); resolved, forced and aggregate-alias targets still take the committed write and are open as item 33b (next build). Block-static string targets take integral concatenations (11.4.12, 6.16; `br_gh800`), and a locator method initializes a block-static queue (7.12.1; `t_array_query_with`).
- **Traces, debugger and Tcl (items 32, 39, 40):** VCD/FST dumps, debugger name tables, Tcl `get_signals` and `Simulation::find_signal` hold only objects with hierarchical names (21.7.2.3); unnamed-block statics are debugger `locals`. No `__fsim.uvm.activity.*` variable is dumped (21.7; owner 11-15, expected-trace drops approved; `trace_format` checks the five design variables exactly and reads the FST state values with `fst_reader`, a frame that does not shrink is stored raw). `std::randomize` enum domains use declared literal values at any width.
- **Typed markers and codecs (items 17, 29, 34):** in-band display markers are typed operations (concurrent-assertion outcome, assertion and coverage control, scope tasks); user system-task call sites are a typed operation; hand-written codec field lists are structural with enum range checks.
- **Kernel, mixed designs (cocotb):** a VHDL reader woken by a host write applied in a scheduler update phase (a VHPI propagating deposit) resumes in the next activation, the cycle of that update (1076-2019 14.7.5.3 c), d)); the mixed kernel held it one delta more, so after part 1's import-cycle stamping (item 27 D4) `rising_edge(clk)` was already false when the process ran (cocotb `examples/mixed_language`, VHDL top, both versions). `vhpi_get_time` reports 0 cycles before the first simulation cycle (vhpiCbStartOfSimulation; nvc `vhpi6`).

**Behaviour change (strict 6.8):** verilator `t_tri_select_eqcase` initializes `logic c = 1'bz === a[2]` from a net whose declaration assignment has not run yet when static initializers execute; the LRM leaves that order open, and the harness classes the case as order-dependent (skip).

**Results:** see the table below (frozen archive `bcS`, BASE `bbg3g`/`bbg3ga`).

| Suite | bbg3g passed / in scope | bcSg passed / in scope | Excluded (bcSg) |
|---|---:|---:|---:|
| ivtest | 2633 / 2633 | 2633 / 2633 | 278 |
| nvc | 1254 / 1257 | 1257 / 1257 | 225 |
| sv-tests | 1495 / 1495 | 1496 / 1496 | 1 |
| verilator | 2072 / 2072 | 2073 / 2073 | 342 |
| vests | 3662 / 3663 | 3663 / 3663 | 2 |
| vhdl-compliance | 65 / 65 | 65 / 65 | 7 |
| cocotb 2.1 Verilog | 708 / 708 | 708 / 708 | 1 |
| cocotb 2.1 VHDL | 646 / 646 | 646 / 646 | 1 |
| cocotb master Verilog | 735 / 735 | 735 / 735 | 1 |
| cocotb master VHDL | 666 / 666 | 666 / 666 | 1 |

Gains: nvc `issue1428`, `issue810`, `vests45`; sv-tests `chapter-16/16.2--assert0-uvm`; verilator `t_interface_array_virtual`, `t_interface_dearray`; vests `billowitch/compliant/tc1747`. The one change from pass is the owner-accepted `t_tri_select_eqcase` (order-dependent skip, above). The AOT sweep `bcSga` matches suite for suite against `bbg3ga` (0 losses, the same gains). Targeted ctest (wide regex, `vhpi` added): 1841/1841. D6 not run (owner 11-15: D6 runs when the performance regression is attacked, block P).

**Changed test assertions (every one, with the reason):**
- *Schema pins* (`schema_identity_test`, `application_test_artifact_phases`, `runtime_direct_artifact_rows_test`, `object_artifact_test`, `library_artifact_test`): runtime state 126 -> 127, design IR 12 -> 13, compiled HIR / bundle 6 -> 7, SV constraint HIR 32 -> 33, with the matching rejection texts. Schema 6 is added to the rejected prior schemas (`prior-compiled-hir-schema-v6`, the `.fsimlib` loop), and the future schema moves to 8.
- *`application_test_cli_trace`*: the VCD check that the `__fsim.uvm.activity` scope and its seven variables are present is inverted: no `__fsim` or `activity` scope is written (owner 11-15). The FST frame check `stored < uncompressed` becomes `<=`: a frame that does not shrink is stored raw, and this design's frame is now small enough not to compress.
- *`trace_format_application_test`*: strengthened. `check_fst` takes the exact handle count (it was `>= 4`): 5 for the typed design, 1 for the logic9 design. The header variable count is `== 5` (it was `>= 12`, which counted the activity variables). The "no `xxx` bytes" check is replaced by decoding the FST with `fst_reader` and requiring every recorded `state_value` payload to be `010` (BUSY).
- *`application_test_simulation`*: the debugger value table gains `Z101` and `XZ10`, the static variables `local_copy` and `assignment_local` of two unnamed blocks (6.21).
- *`application_test_non_project_cli`, `time_application_test`*: scalar-surface counts 7 -> 9. The two extra are the initial block's static variables `real_out` and `handle_out` (`time_out` holds x bits, so it has no scalar value).
- *`sv_container_application_test`*: container objects 20 -> 32. The 12 extra are unnamed-block statics: 7 in the top's initial block, and 2 and 3 in the generated children.
- *`random_application_test`*: the 137-bit `wide`, `wide_immediate` and `wide_only` locals are declared `automatic`, so the test still exercises the automatic wide-randomize path it was written for. The static form is covered by the sweep cases.
- *`compiled_hir_cache_application_test`*: the pending-attempt marker is now a typed `SvaMarker` (pending kind, a replayed action with generated text), not an `output_text` prefix. The malformed case now clears the generated-text action's source span and expects "compiled-HIR generated source-name text has invalid provenance". It is still a rejection test, of the typed form.
- *`frontend_interface_tests`*: the call-region marker is matched as `StatementKind::SvaMarker` with kind `call_region` (it was a `Display` text prefix).
- *`frontend_statement_tests`*: the case-matches check reads typed pattern kinds (`is_pattern(expr, kind)`) with the same structure: wildcard, bind, tagged, structure, guard.
- *`runtime_vpi_object_tests`*: the object-kind count ends at `TypeParameter`, the new last kind (it was `NamedEventArray`).
- *`foreign_vpi_virtual_params`*: a param assign made by named association prints `(named)` (`vpiConnByName`, 37.28); one expected line changes.
- *`foreign_vhpi_stable_mixed.expected`*: drops `p'quiet change value=0 at 0` / `value=1 at 0`. An SV static initializer is not a transaction on the VHDL port (owner-approved 11-15).
- *`elaborator_process_test`*:
  - Process 5's ordering check is `WaitFor` before `WriteBlocking`; the copy is now a static-storage write, not a `CopyRegister`.
  - The invalid-force fixture declares `automatic logic [3:0] local_value`, so SVFORCE-002 (force of an automatic variable, 10.6.2) is still tested. A new positive test forces the static form (`force 4'h5`, write `4'h0`; `q == "0101"`).
  - `local_variables` now finds the ordinary process, requires `debug_locals.empty()`, and checks that the first `WriteBlocking`'s storage signal reads `1` after the run (`q == "1"`). The assertion that a declaration-initializer process exists is removed: a constant initializer is the variable's initial value, so no process is made.
- *`elaborator_hir_lowering_test`*: `add_local` marks the record `Lifetime::automatic`, so `DynamicInsert` and the other register paths are still exercised.
- *`elaborator_sv_container_test`*: the initial-block locals of `container_lowering` (`key`, `located`, `locations`, `query_result`, `preserved`, `fresh`) and of `static_slices` (`located`, `locations`) are declared `automatic`. This keeps the counts (6, 5) and the process-register checks (`container_register_count`, `debug_container_locals`, selected-slice register types) meaning what they were written for.
- *Duplicate local variable*: FSIM-ELAB-053 is still reported, now by a code fix. Static storage for unnamed-block variables had turned the error into HIR-001 naming `$block_1.duplicate`, so `materialize_compiled_systemverilog_static_storage` now rejects a second declaration of a name in the same scope with FSIM-ELAB-053. The test is unchanged.
- *New tests*: `foreign_vpi_param_assigns`, `foreign_vpi_static_initializers`, the `unnamed_scope_hierarchical_reference` elaboration-error fixture, and added cases in `foreign_vpi_statements` and `foreign_vpi_extends_args`.

**Windows:** no mingw syntax sweep at this checkpoint; owner 11-15: it runs only at the final commit of the full closure gate.

### 2026-11-13: Gate BB: conformance rows, class methods in the kernel, kernel coverage of VHDL resolution and signal history, nettypes, recursive SVA, provided-type identity (`94069b8b`, sweeps `bbg3g`, `bbg3ga`)

This commit holds gate BB of the 11-09 backlog split (workers bb1-bb7 and their follow-up rounds, then the lead alone after 11-12; list and decisions in `.local-artifacts/followups/backlog-gates-1109.md`): the remaining foreign-interface conformance rows, #188, kernel coverage (af1), #183 and the class executor lowered into the kernel. Everything except the unscheduled large items was closed in this gate (owner 11-12); the items the owner could not be asked about while away were deferred and are listed under Backlog.

**Contents:**
- **Foreign interfaces, VPI (bb1, bb1s, bb1u, bb1v; lead):**
  - Table 20-8 control-task callbacks (strict reading); assertion labels are no longer implicit nets (6.10); `vpiMatchItem` (16.10, 37.54); `cbDisable` on left blocks (block_exit probe-only point); generate clocking blocks, shared-name generate else, anonymous struct member scope; `vpiDefaultDisableIff`; `default_decay_time` (`FSIM-SV-PP-057`, `vpiDefDecayTime` infinite = `vpiUndefined`); virtual interface variables in packages and generate blocks (25.9, A.2.2.1; were `FSIM-FE-PARSE-254`, `PARSE-387`, `SEM-411`), `vpiExpr` of a virtual interface variable, `fsim.foreign.vpi-virtual-more`; `vpiParamAssign` of an interface typespec lists all parameters, defaults included; static initialization completes before `cbStartOfSimulation` (38.36.3, 6.21); select drivers (bit/part select handles) and primitives rows; cast typespec resolved at elaboration through the 26.3 resolver, keyed by HIR cast id (`vpi-cast-types`), no name compare in the VPI layer.
  - Expressions and values: streaming as `vpiOperation` (`vpiStreamLROp`/`vpiStreamRLOp`; operand list is the slice size first, an omitted size is the default 1 of 11.4.14.2), struct member select as a member object, `++`/`--` values, operation-over-select values, call-result selects, stateful system function values (kernel `call_results`, same instruction counts with the option off), `$dist_*` and RandomKind result types, reference objects (37.15), no name properties for selects of call results (37.59, 37.19); `fsim.foreign.vpi-expr-rows`. A user function call in procedural code is not a constant-expression context (13.4.3): elaboration does not fold it (rows 83/86 decision).
  - Frames and statements: host class-executor frames get full automatics (`vpi_iterate(vpiAutomatics)`, `vpi_get_value`, `vpi_put_value` `vpiNoDelay` while the frame is live, 37.43) on both engines, class-method `vpiStmt`/`vpiOrigin`/`cbStmt`, executor and lowered runtime calls report call points, `vpiSize` of a class variable undefined (37.17 detail 9); the kernel's debug defined-register analysis uses `debug_reached_pc` (formals at `cbStartOfFrame`). Frames of inlined calls, `vpiOrigin` by call-site identity (`find_call_at`, no name search), callee of user task/function calls from an elaborator record (per specialization, like `vpi_let_uses`), the name of a hierarchical function call as written (`a.twice`), nettype resolution frames (`vpiOrigin` is the net; the hidden resolver thread is not a design thread, so a resolver frame has no `vpiThread`). Tests `vpi-frames-host`, `vpi-frames-host-noprobe` (UVM 1.2), `vpi-frames-class`, `vpi-frames-nettype`; `fsim_add_foreign_conformance_test` takes `UVM_ROOT`.
  - Classes and checkers: `cbValueChange` on class properties fires exactly from the property-write hook for integral and real properties (37.33); on class-handle, string, queue, dynamic and associative properties, and on any string, dynamic array, queue or associative array of any scope, it is refused with a 38.36.1 error (register returns NULL; the `vpi-model` and `vpi-listop-strings` watch lines of those are dropped, owner-approved), while `cbSizeChange` on strings keeps its polling (37.17 detail 14); watches on elements of class array properties are exact (container-change hook after each kernel write-back, `Simulation::watch_class_container` refcount, a `when_watched` `ClassPropertyContainerWrite` after each change of a method's cached `this` array). Class array property descriptors carry the array default so `new` creates the elements (8.7). Class parameters per specialization including body localparams (`Kind::body_parameter`; row 124). Checker declaration objects are N-A (the LRM defines no checker VPI object, clauses 37-39, Annex K); checker-expanded `inst$prop` declarations are hidden from `vpiPropertyDecl`/`vpiSequenceDecl` iteration, the property instance returns the expanded declaration under its source name (37.53), and the expanded assertions publish as `top.u_chk.ca`. Process-to-assertion linking is a recorded identity: the frontend process keeps its directive, the HIR projection stores its OriginId on `sv::Process`, and `ProcessOccurrence` copies it; the name-segment comparisons are gone. Class property typespecs are recorded per class specialization (type-parameter specializations record none; no fallback lookup).
  - Events: an element of an event array declared in a named generate block and named hierarchically from outside it (`@(g.ge[8])`, `g.ge[k].triggered`, 23.6) resolves through the array's hierarchical path (it was `FSIM-ELAB-SVEVENT-001`/`SVEVENT-008`; compliance fixture `sv_event_array_generate_name`); automatic event put triggers (38.34), event arrays (language, typedef `event`, `vpiNamedEventArray` published from the declaration, put to an unused element creates and triggers it), `vpiWith` of locators, `$bits`, system function arguments over automatics, frame-local binding by resolved declaration; ACC inout intermodule path (16.2.4). Package variables are VPI objects. ACC row 364 closed (N-A by owner 11-05); DPI row 225 call position.
  - Twin observation hooks and journaling (ad7), memoized callable reads (ad8 4d); rows 110/133/135 closed.
  - Last rows (closed 11-13 after the gate run was stopped): class methods have `vpiIODecl`, `vpiReturn` and `vpiStmt` in the class model (row 129); the constructor's `bus = s;` of 37.29 example 2 in both views: from the class defn the property and the formal are `vpiVirtualInterfaceVar`s with an `SBus` typespec and no actual, inside the call `new(s2)` (simulate `--foreign-probes`) the formal is the frame's automatic and the property the constructed object's, both with `vpiActual` `top.s2` (a class method frame binds its receiver register, `FrameLocalBinding::receiver`, debug local `<m>.@receiver@...` hidden from the debugger and API listings; row 122); `$fdisplay`/`$fwrite` keep their arguments as written, an empty argument a `vpiNullOp` operation (37.42 detail 8), and a `for` loop's declared variable is a variable object whose scope is the loop (37.12 detail 2; row 136); `vhpiReset` outside the simulation phase, initialization included, is an error (row 251); `acc_handle_datapath` (1364-2001 23.42; row 363); a path terminal's `vpiExpr` is the terminal as the path declares it (no `$actual_<port>` adapter). ACC strings share one sequential buffer (1364-2001 22.9; each `acc_fetch_*` overwrote the last before). Rows 43/47/54/122/124/125/129/135/136/251/363 done; rows 85 (`cbReclaimObj`) and 104 (sequence/property instance callbacks) stay partial with the backlog.
- **Foreign interfaces, VHPI (bb2, bb2s, bb2t, bb2u; lead):** rows 330, 296, 323 (empty/if/case generate occurrences; case-generate label parser fix; an empty for-generate is no object; by-name of an unindexed for-generate is NULL, strict 23.22/19.4.2), rows 293/295 driver transaction and value-change callbacks per driver bit range on both engines (`fsim.foreign.vhpi-driver-callbacks`; `StaticKernel::driver_value` fixes one-cycle-lagging v4 driver values, time-zero transaction fix), rows 264/266 variable force and value-change (store-time restore), row 246 (call site to frame-local-set identity through `Process::call_frames`, outer-activation read and deposit, concurrent procedure-call frame, wide saved deposits without a 64-bit cap), unprotected shared variable immediate deposit, init-phase `vhpiReset`. A guarded driver a null transaction disconnected has no value (1076-2019 14.7.2): `vhpi_get_value` on it is an error and going off is no `vhpiCbValueChange` (`vhpiCbTransaction` still fires). Variable forces are saved like signal forces (activation-scoped forces of call variables, 22.5.2); compiled VHDL member variables are saved; `vhpi_remove_cb` counts watches. On mixed kernels the first activation splits (init, EndOfInit/StartOfSim safe point, first-cycle commit; 14.7.5.2, 21.3.7.5/6), so `StartOfSimulation` reads the same values with or without a foreign library. Capability claim Connectivity (#109). `foreign_vhpi_statements.expected` `force=1` -> `force=0` (the field prints `vhpi_put_value`'s return code; the force now succeeds).
- **Conformance document and capability claims:** `docs/foreign-interface-conformance.md` rows closed by the items above include cbStmt, frame callbacks and frames/threads (done); rows 73 (cap removed), 83/84/86/104-adjacent, 110, 121 (package struct params), 122-137 as listed in the rows' text; the rows' text cites the owner decisions.
- **Classes and UVM (bb3, bb5, bb5s, bb5t, bb7, bb7s, bb7t, bb7v; lead):**
  - Executor-run class methods are lowered into the kernel (owner 11-10): `pre_randomize`/`post_randomize` as generated callbacks (18.6.1), module-path wrong results (`$cast` enum, automatic real/int initializers, `$sampled` of automatics), `$typename` per 20.6.1, generate and instance classes, module-parameter-reading callbacks, type-parameter member calls, interface-class overrides, late-materialized specializations; every remaining executor fallback is `FSIM-ELAB-HIR-001` (user-class constructor chain not lowered; UVM-derived methods except `hir_uvm_method_runs_in_host`, which now keeps only "body calls a non-`@` library static"; randomize callbacks of UVM-derived classes are lowered; process narrowing tolerates only UVM library functions). Executor invocation counter is 0 on every non-UVM fixture and on the UVM flows.
  - Specialization identity: instance-dependent specializations by value-carrying binding (synthetic constant pool, ids >= 0x40000000, persisted as kind+text), real class value parameters (exact bit pattern), block-level imports (A.2.1.3, 26.3), `C#(N)` inside `sub#(3)`/`sub#(5)` keeps its own N (8.25, 23.2.2), `registry#(2,item)` equals `registry#(2)` (6.22.1, 8.25), per-specialization virtual slot tables, method defaults resolved in class scope (13.5.3), class-static containers written by static initializers and class-static sparse arrays, class typedef scope through imports and libraries, `C #(Q)` with `Q = dbl(5)` prints 10 (was 1). The linker pass `resolve_linked_systemverilog_types` rebinds the type targets the per-object projection dropped; the trailing-name fallbacks are deleted. Static calls name their specialization everywhere, and the `static_method()`/unique-wrapper fallbacks are removed.
  - UVM: user methods of UVM-derived classes, UVM-derived constructors, library statics, phase callbacks and factory overrides in lowered `create` run as generated code (`uvm-constructors`, `uvm-factory-overrides`), `create("")` gives `new()` for objects (1800.2 8.2.4.2.1), registry create by specialization, native phase/TLM services call phase methods as generated code through a dormant dispatch process by virtual slot (fixtures use the real 1800.2 signatures), `uvm_factory::get` on 2020.3.1, `req.convert2string()` through an inherited type-parameter property. The registry's static `get` is answered natively (`UvmRole::registry_get`, `@uvm-registry-get:` intrinsic; `C::type_id::get()`, `uvm_object_registry#(C,"C")::get()`), and a class of a source-set package is visible through `import pkg::*` in the compiled environment (module-level `C::type_id::create/get` was "unsupported call expression"); `uvm_user_functions.expected` gains `scale=12 type=base_item/derived_item` and `registry=111`. Every UVM-layer identity and name check is a recorded library-class role table, recorded when the governed library is compiled by source digest, with a `UvmRole` per natively served method (`src/frontend/uvm_roles.cpp`, `uvm_api_methods.hpp`); `uvm_pkg` compiled without `--uvm-release` is an ordinary user package. UVM 1.2 printers and knobs run `new` (the lowerer's native path is limited to `uvm_object`-derived library classes) and a library-class property in a `$display` argument binds (`FSIM-SV-CLASS-012` before); `uvm-printer-kinds` (tree, line, user-derived tree printer; one expected for both releases; the 1.2 line printer prints on one line); the UVM native printer reads fields by exact declaring-class identity. `class-sync` and `frames-assign` expected files updated for the lowered paths.
  - `native_cache_statistics()` is real (codegen counters; the warm-run asserts of about 15 tests count only with an `--aot` index and are made non-vacuous). #188 UVM run state in the save file was already done in AF/AG; embedder `std::function` state keeps its refusal (owner Q1).
  - Frontend and linker structure: `implicit_type` set structurally at construction, linker skip list, `hir_walk_hierarchical_name` shared walk (`$root.`, callee-first per 23.8, escaped names and indices), class property resolution by exact identity (`::name` suffix fallbacks removed), escaped `.` identifier fixture.
- **Kernel coverage and VHDL resolution (bb4, bb4s, bb4t, bb4u):**
  - User resolution functions compile to kernel resolver code (resolver programs, `Slot::user`, `resolve_user_slot` per update phase, `resolver_inputs_` cache): `logic4` and `logic9` (`user_resolved`, `user_resolved_nine`), inout ports of user-resolved type through driving-mirror split (14.7.3.2-3; looped before with `FSIM-RUN-DELTA-0001`), whole, slice, element and nested 2/3-level split formals as kernel wires (level-ordered settle, deepest-first same-step transactions, `(rank,id)` order on both engines), conversions on user-resolved formals (`VHCONV-003` was integer alias of an external name), guarded user-resolved signals (`guarded_user_register`, `guarded_user_bus`, `guarded_user_split(_many)`; dynamic variant by driving drivers, no cap), zero-driver bus value evaluated at elaboration (`VhdlSignalResolver::null_value`), a std_logic null source on all engines.
  - Guarded signals (11.6, 14.7.2, 10.5.2.2, 14.7.5.3): disconnection as the no-driver source, an unguarded target in a guarded block keeps its value (11.6 d), reconnection on a non-null transaction, pending nulls deleted, same-cycle nulls resolved once; an explicit `null` in a concurrent signal assignment is `FSIM-ELAB-VHDLGUARD-004` for every form (strict 11.6; `FSIM-ELAB-UNSUPPORTED-025` retired), a null on an unguarded target is `FSIM-ELAB-VHDLGUARD-003`, and a partly-null composite source is `FSIM-RUN-VHDLNULL-001` (14.7.3.2; `partial_null_source`). Fixtures use bus ports, process-held registers and implicit-null disconnects with LRM-derived expectations (`core_mixed`, `elaborator_vhdl_concurrent_test`, nothing dropped).
  - Disjoint slice drivers and undriven elements keep their value (14.7.3.2 e); pure-VHDL std_logic with several driver processes and undriven VHDL and SystemVerilog signals are kernel-owned; `register_width` (>1,400-bit std_logic inouts) no longer keeps processes off the kernel; staged SystemVerilog Active updates keyed by host process in statement order remove the t=0 tri glitch (4.9.1, 4.7). Census owned 498/531 -> 536/564 signals, fully owned cases 66 -> 91.
  - Signal history is kernel-owned: `'EVENT`, `'ACTIVE`, `'LAST_EVENT`, `'LAST_ACTIVE`, `'LAST_VALUE` (hidden `<sig>'last_value` slots invisible to traces, VPI, VHPI), `rising_edge`/`falling_edge` inline, `S'DELAYED`, `'STABLE`/`'QUIET`, `S'TRANSACTION` as a resolver signal in the update commit (16.2.4, 14.7.5.2); a deposit counts as a transaction (14.7.3.1); `wait on s'transaction` and `process (s'transaction)` resume on every transaction (11.3, 14.7.3.1; the sensitivity was lowered as events of S before). New `history_*`, `transaction_wait` fixtures, `fsim.application.inline-ops-history-transaction`; `run_state::kernel_version` 3 -> 4. The `expressions` checks are rewritten (owner 11-11): `transaction_sensitive` = 4 resumes each seeing a flip, `redundant_transaction` = equal to the start after 4 flips, `single_transaction` = differs from the start after 1 flip (expected `0` -> `1`, same check, now defined because 16.2.4 leaves the initial value undefined).
  - VHDL values on a mixed kernel: first mixed round commits in the generic phase after the SystemVerilog regions (see VHPI).
- **Nettypes (6.6.7, 6.7.3; lead):** a nettype's function runs as a resolver program on a dynamic array of its drivers, any body, any data type (`ResolutionKind::sv_user_first` removed, `vhdl_user_function` renamed `user_function`); packed 4/2-state, real, struct and unpacked-array data types; module, package, `$unit` and class-static resolution functions; undriven nets (the function over an empty array); ports; arrays of nettype nets including real and struct elements (per-element driver regions on the bridge signal); kernel-owned (`published_nettype_value`, `aggregate_read` leaves, `user_function` alias families, undriven nets). A net starts at the data type's default (x for logic, 0 for 2-state, 0.0 for real), not z; the resolution function's guaranteed time-zero call is an ordinary Active-region update, so the change from the default is a value-change event for `@(w)`, `$monitor` and `cbValueChange` (owner 11-13); `initialize_vhdl_resolutions` skips nettype resolvers and queues them for the first update commit. `FSIM-ELAB-SVNETTYPE-004` is now "resolver program could not be lowered" (the retained-forms gate is gone), new `FSIM-ELAB-SVNETTYPE-006` for several drivers on a net of a nettype without a resolution function, `003` checks the profile by the 6.22.1 type match. Asserts changed `ZZZZZZZZ` -> `XXXXXXXX` (`nettype_execution` `port_actual`) and `ZZZZ` -> `XXXX` (`output_actual_net_top` `custom_actual`). Fixed on the way: interpreter restart re-queued the t=0 updates; kernel nettype commit skipped `apply_force` and `vhdl_resolved_values` (release returned a stale value) and notified readers before the force restore; VPI force/release of an element of a net array was refused and a real element force converted the value to an integer pattern (`Interpreter::container_bridge_signal`; row 69; the `fsim.application.vpi` net-word force assertion ReadOnly -> forced/released, owner-approved). Tests `fsim.systemverilog.nettype.*` (23 cases x 2 engines), `vpi-nettype-put`, `save-restart.nettype`, and an `elaborator_types_test` case for `SVNETTYPE-006`.
- **SVA (lead):**
  - Recursive properties are generated kernel code (`sva_native_plan` back edges: lazy instances by node, tail forwarding with the nonvacuous floor, local rebinding; no attempt merging, owner 11-13); host tail forwarding in recursive plans only, `FSIM_KERNEL_SVA_CHECK` parity with the host monitor; fixtures `sv_sva_recursive_properties.sv`, `assertion_recursive`. `FSIM-SVA-002` and the refused forms closed in the work list: expect with locals, multiclock property initializers (16.13.7), items on empty-match subsequences, aborts/disables/clocks reading locals, local inout/output formals, string and real locals (per-site string table in the monitor process, both engines, save/restart; `assertion_local_types`).
  - Sequence endpoints (16.9.11, 16.16 e/f): `sv_sva_sequence_endpoints.sv` (the endpoint fixture uses `f(a, clk)`); `FSIM-SV-SEM-474` (16.16 e/f), `FSIM-SV-SEM-475`, `FSIM-SV-SEM-476` (event instance that names no sequence), `FSIM-SV-SEM-477`; clock declaration forms (`sv_sva_clock_declaration_forms.sv`).
  - Sequence, property and let declarations in packages, `$unit` and generate blocks; those of a package are imported across parse groups and from compiled libraries (the compiled declarations are re-parsed from HIR header and body tokens, and their source files are recorded in the importer's model with the library's digest; `workspace-application` case `package-sequence-import`, `PS 9 9 9` / `PS 0 0 9`).
  - `%t` of an unknown time prints as `%d` letters, padded (`sv_display_unknown_time.sv`, owner-confirmed 11-13).
- **VHDL typing (bb6, bb6s, bb6t, bb6u):** one provided-type identity pass from analysis: no spelling checks for compiler-provided types (`named_type_key`, `character_position`, evaluator integer/natural/time/boolean, array families); `PKG-009` on expanded `STD.STANDARD` prefixes, `VHARRAYSEL-006`/`VHASSIGN-001` with a user `boolean`; STD_ULOGIC positions 0..8 in the evaluator; CHARACTER-typed generate conditions, choices and generic actuals (10.10); generic-type implicit operations (MINIMUM/MAXIMUM/TO_STRING, 5.8.3) redeclared by the actual; BIT overloads of `To_X01`/`To_X01Z`/`To_UX01`/`To_01` return the STD_ULOGIC subtypes (vendored `std_logic_1164` 209-222); scalar 1164 logic calls fold at elaboration, vector overloads fold with the body bounds; string-literal constant index and bounds `0 to n-1`; an unqualified string literal is not typed by its characters (9.3.2) and `to_x01("01XZ")` is an ambiguity (`VHENUM-004`, 12.5); qualified type mark stamped at analysis by resolved declaration; file open kind by static position (`VHFILE-004` on constants); `READLINE`/`WRITELINE`/`TEE` need `STD.TEXTIO.TEXT` (16.4, 5.5.1; fixture sources use `text`, expected unchanged); case over user array types with string choices (10.9); fixed caps and sole-candidate fallbacks removed (visiting 64, enum 64, generate scopes and iterations, literal depth); after `VHLOOP-001` no expansion. Generic type actuals: a same-file package instance is expanded by the parser as text (`subtype T is sfixed`), so the effective subtype carries the compiler-owned family mark and its provided type (issue843 `float32`); generic-map type actuals get their mark completed where the map is written (`CompiledDesignResolver::complete_vhdl_type_actual`); the integral fold knows predefined bound attributes and STANDARD scalar names are scalar operands when the design overloads an operator (issue810 `PRODS_RANGE'left + clog2(n)`); a subtype whose own range does not fold is reported instead of taking its base type's range (regression from earlier in this gate: issue810 laid out a 2^33-bit signal); constant-element fold reads only constants whose bounds their declaration gives, plus function results and the active call frame; 13.4.3 outside-variable check applies to variables declared outside the active function. Schema `kVhdlHirStateSchema` 13 -> 15.
- **Mixed-standard sources and vendored libraries (bbv, bbx):** UVM 1.2 (960 files) and 2020.3.1 (326) ship byte-for-byte in `third_party/uvm-*/kit` (`FSIM_UVM_SOURCE_MODE=VENDORED` default), the Synopsys IEEE files verbatim in `third_party/synopsys-ieee` with notice, and derived 1987/1993/2002/2008 IEEE package trees generated from the 2019 sources by `scripts/derive_ieee_packages.py` with a rewrites table (`scripts/vhdl_ieee_rewrites.tsv`), strict analysis checks and a pinned name-agreement ledger (`RunIeeeNameAgreement.cmake`); VHDL-2008 element resolution (6.3) and 1993 `end` kind keywords (2.2/2.5/2.6) are gated in older standards (`FSIM-FE-VHSTD-003`), so 1987-mode fixtures use `end <name>;` (sources only, no expected output touched). The READMEs state the IEEE-derived, Synopsys and 2019 files are for reference only.
- **Scheduling, verify and Tcl (lead):** `FSIM_KERNEL_VERIFY` checks compiled SystemVerilog always members (`verified_member_runs` was 0); its replay keeps a force's or assign's held bits on a slot it writes (the replay's state is the one the run continues with; `pli-acc-force` took the driver's value), and an activation of a process whose variables a debug or foreign interface watches or forces is not replayed (its callbacks run inside the activation; `verify_skipped reason=variable_hooks`, decided per activation; follow-up: replay recorded callback effects); plain-v4 Tcl `value_change` and VPI `cbValueChange` report every write instead of the last value per activation (`fsim.application.tcl-debugger_owned_signals` owned-writes case, three engines): a watched-signal test at statement starts whose statement can store a signal (program DebugPoints, `CompiledBody::statement_starts`; cached kernel image stays usable); indexed SimIR event op for dynamic event-array dispatch (O(1)); NBA to automatic locals, static block-local variables and package initializers: NBA to string elements and whole elements (struct, pattern, container sources, nested forms; `WriteContainerObjectString`), NBA to elements of static procedural containers (legal) and `FSIM-SV-SEM-397` for automatic ones (10.4.2), SEM-063 only for time controls, redundant `SVASSIGN-001` removed, `SVCONTAINER-009` lifted for NBA to an associative-array int element (the elaborator test asserts it lowers), package real/shortreal/realtime/parameter real by declaration kind (raw bits printed before), signal-aliased array and struct package initializers, package object initializers as startup actions, module-scope variable-reading initializers.
- **Configurations (33.x):** every selected liblist (cell or instance clause) is inherited downward and an inherited liblist beats `default liblist` (33.4.1.5; `sv_hierarchy` config gains `cell monitor use work.monitor;`, checks unchanged); config rules select interface cells (33.2.1, 33.4.1.3-6). Escaped identifiers keep the terminating space in internal hierarchy paths (`top.\w.b .l2`); `%m`, VPI and trace names change (changed expected outputs listed in the commit report).
- **Build, tooling and hygiene (lead):**
  - `cmake/CTestMetadata.cmake` parses `ctest --show-only=json-v1` once and cuts per-test objects (fail-closed): `v3-installed-archive-required-set` 487 -> 11 s, `build-resources` 436 -> 4 s, `resource-domain-validator-selftest` 425 -> 9 s, `gate-migration-negative-probes` 133 -> 23 s. ccache: tree-path `-D` defines scoped to their sources (658 of 2581 compile edges carried them target-wide; 31 of 1267 still do); `CMAKE_CXX_SCAN_FOR_MODULES` OFF by default; schema constants moved to `include/fsim/app/artifact_schema.hpp` (88 -> 11 includers; `CheckNestedPortableFreeze`, `CheckPortableObjectFreeze`, `CheckResourcePortabilityContract` repointed); #202 include hygiene closed: clang-include-cleaner over 760 files, `simir_interpreter.hpp` split from `simir.hpp`, `simir_hooks.hpp`, `simir_ids.hpp`, `built_project.hpp`, `elaborator.hpp` forward-declares `CompiledDesign` (HIR fan-out 467 -> 401 objects; object code compared identical apart from `__LINE__`/path noise; one side-effect include restored); `FsimTestWorkspace.cmake`; ctest per-run folders `fsim-<test>-<hex>` removed by the test on success (guarded delete under the build's tests directory; kept on failure); the sdf-vital, mixed-standard, scope-task and foreign-conformance runners, which reused a fixed build-tree workspace (objects an earlier in-gate binary wrote there failed later runs with `FSIM-ART-0013`), now make a per-run folder `fsim-<group>-<case>-<hex>` (`fsim_test_case_workspace`) and remove it on every passing exit.
  - Fixes: Windows `stack_growth.cpp` `GetCurrentThreadStackLimits` under LLVM-MinGW (`_WIN32_WINNT` 0x0602); `LiveService::class_members_` is a `std::deque` (use-after-free of a reference into a reallocating vector: `fsim.foreign.vpi-class-containers` failed on Linux Debug CI, valgrind invalid reads 12 -> 0); `run_inline_ops` quoting already in gate BA. Lead rule slips and owner-approved deletions are in `.local-artifacts/followups/backlog-gates-1109.md`.
  - Workspace compile: an object whose dependency fingerprint no longer matches its provider, or that depends on a unit the compile replaces, is left out of the compile environment (elaboration still refuses it, `FSIM-WS-002`). String-fold is not applied to procedural calls (no procedural fold).
- **Schemas (gate BA commit -> this commit):** runtime state 108 -> 126, semantic state 5 -> 6, DesignIR 8 -> 12, compiled-HIR bundle and library compiled-HIR 3 -> 6, SystemVerilog HIR (`kSystemVerilogConstraintHirStateSchema`) 24 -> 32, class specialization state (`FSIMSVCS`) 1 -> 5, VHDL HIR 13 -> 15, `run_state::kernel_version` 3 -> 4; coverage 7 and UVM state 3 unchanged. Every bump is pinned where the schema checklist lists it; artifacts and libraries of an older schema are refused at load and need a recompile (libraries compiled by in-gate development binaries before the `registry_get` role was added need one too; the compiled-HIR number already moved this gate, so no extra bump).
- **Catalog:** 3035 -> 3045 codes: `FSIM-SVA-002`, `FSIM-ELAB-SVNETTYPE-006`, `FSIM-ELAB-VHDLGUARD-003`, `FSIM-ELAB-VHDLGUARD-004`, `FSIM-RUN-VHDLNULL-001`, `FSIM-SV-PP-057`, `FSIM-SV-SEM-474`, `FSIM-SV-SEM-475`, `FSIM-SV-SEM-476`, `FSIM-SV-SEM-477` (`FSIM-ELAB-UNSUPPORTED-025` moved to the compat list). The count tokens of the Uvm, Verilog and VhdlPsl closure audits and the `elaborator_types_test` pin follow (the SVNETTYPE-006 pins were missed at 3044 and fixed at the gate run).
- **#183 idle plug-in cost on asrt:** the idle observer looked up `std::map<string> vpi_assertion_handles` by hierarchical process name per outcome (idle +12% instructions, +19% CPU: 275.0G vs 245.0G instructions, 25.63 s vs 21.55 s); lookup is by process id (`vpi_process_assertions`), unordered maps, a `count()` fast path and one lock after the first outcome: idle +2.4% instructions.

**Gate (archive `bbg3`, run 10):** runs 1-9 found the regressions fixed in this gate: 71 sweep losses on `bbg1` (provided-type identity, constructors now lowered, generic type actuals, fixed in builds n1-n2), a `fsim.elaboration` assertion from the declared-bounds fold (`qualified_generate`, run 8), and on `bbg2` an AOT kernel image that restored 0 of 893 templates (the body codec dropped `statement_starts` and `variable_stores`, which are part of the template key; `kernel_image_lanes` now checks `restored=N of=N`).
- **ct4:** 2086/2086 in normal, strict, verify and mt4.
- **Sweeps `bbg3g` and `bbg3ga` against `bag2g` and `bag2ga`:** 4 losses in each mode, all deferred to the owner (Backlog): nvc `issue810` (now `FSIM-ELAB-VHQUAL-002` in 0.2 s; bag2 never reached it), nvc `issue1428` (the first time-0 cycle's delta number seen through VHPI, an owner decision), nvc `vests45` and vests `tc1747` (the implicit GUARD signal is updated one delta late, 14.7.4; bag2 never reached that branch). verilator +2: `t_sys_fmonitor` and `t_interface_array_class_new`, both out of scope and still excluded, now run to the end (the second should be refused, Backlog).
- **cocotb against `bag2`:** +0 -0 in all four configurations.
- **Census:** the same 4 losses in both modes; host=0 for every admitted case. **`collapse_fuzz` seeds 1-200:** 0 failures. **vgate:** not run (its script, `session-1029/vgate.sh`, no longer exists).
- **UVM 1.2 kit examples:** 0/15 end to end on bag2 and on this build (Backlog).
- **D6 campaign `bbg3-g5`** (`perf.sh`, 3 samples, CPU 9, ASLR off, xsim timed in the same session, after `compact.sh`): geomean e2e 3.26× (`bag2-g5`: 3.56×); minimum simulate speedup 3.30× on mixed_codec (`bag2-g5`: 3.57×). Both floors hold. fsim e2e grew 3-15% per case. On mixed_codec, `perf stat` instructions grew 8.8% in elaborate (73.7G -> 80.2G) and 5.5% in simulate (26.9G -> 28.3G). The largest single elaborate item is `vhdl_name_parts` (+1.6G), reached through `vhdl_denotes_provided_package_member` once per row of the provided-member table; the rest is spread (the kernel image is 14% larger with statement starts and variable stores).

| Case | fsim e2e | xsim e2e | e2e × | fsim sim | xsim sim | sim × | bag2-g5 sim × | bag2-g5 fsim e2e | Peak RSS MB (bag2-g5 → bbg3-g5) |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| original_codec | 13.93 | 28.83 | 2.07 | 2.23 | 7.45 | 3.33 | 3.67 | 13.48 | 2272 → 2422 |
| original_throughput | 5.60 | 16.58 | 2.96 | 1.38 | 7.60 | 5.50 | 5.71 | 5.20 | 1032 → 1046 |
| mixed_codec | 10.64 | 25.39 | 2.39 | 1.98 | 6.55 | 3.30 | 3.57 | 9.64 | 1388 → 1439 |
| mixed_throughput | 4.93 | 12.90 | 2.62 | 1.48 | 6.05 | 4.08 | 4.42 | 4.47 | 582 → 577 |
| codex_reference_mode0_frames1 | 2.47 | 9.49 | 3.85 | 0.13 | 3.89 | 30.55 | 30.71 | 2.21 | 310 → 314 |
| codex_reference_mode0_frames2 | 2.42 | 9.49 | 3.93 | 0.13 | 3.84 | 30.19 | 30.92 | 2.32 | 312 → 312 |
| codex_reference_mode1_frames1 | 2.57 | 10.29 | 4.01 | 0.13 | 3.89 | 30.63 | 30.62 | 2.32 | 312 → 322 |
| codex_reference_mode1_frames2 | 2.52 | 10.19 | 4.04 | 0.13 | 3.94 | 30.84 | 31.00 | 2.37 | 314 → 322 |
| codex_throughput_default | 2.67 | 10.24 | 3.84 | 0.23 | 3.99 | 17.46 | 22.56 | 2.36 | 316 → 329 |
| codex_throughput_direct_syndrome | 2.37 | 8.94 | 3.78 | 0.18 | 3.94 | 22.24 | 22.29 | 2.21 | 310 → 311 |

| Suite | bag2g passed / in scope | bbg3g passed / in scope | Excluded (bbg3g) |
|---|---:|---:|---:|
| ivtest | 2633 / 2633 | 2633 / 2633 | 278 |
| nvc | 1257 / 1257 | 1254 / 1257 | 225 |
| sv-tests | 1495 / 1495 | 1495 / 1495 | 2 |
| verilator | 2070 / 2070 | 2072 / 2072 | 343 |
| vests | 3663 / 3663 | 3662 / 3663 | 2 |
| vhdl-compliance | 65 / 65 | 65 / 65 | 7 |
| cocotb 2.1 Verilog | 708 / 708 | 708 / 708 | 1 |
| cocotb 2.1 VHDL | 646 / 646 | 646 / 646 | 1 |
| cocotb master Verilog | 735 / 735 | 735 / 735 | 1 |
| cocotb master VHDL | 666 / 666 | 666 / 666 | 1 |

**Backlog (left open, to the next gate):** UVM library methods that no native service owns run as generated code (owner 11-13, large: `uvm_tlm_fifo` put/get and `uvm_event` wait_trigger reach the host class executor as tasks, `uvm_callbacks::add`/`uvm_report_cb::add` reach `uvm_callbacks::m_is_for_me`, whose return the executor cannot run; `FSIM-RUN-0002` now names the method); VHDL analysis pass (name, overload and type resolution of every statement at compile; replaces `check_vhdl_analysis_elaboration` and `FSIM_NO_ANALYSIS_ELABORATION`; enables per-standard gating of 2008 predefined names and analysis of the real IEEE/Synopsys files); kernel-owned sampled state for assertion members (`sampled_*_logic9_mixed` holds 28 host signals, wide sampled signals); SVA outcome reporting as structured kernel events (about one third of asrt no-library time is host text-payload outcome handling); `cbReclaimObj` class-heap collector (8.29); row 104 callbacks on sequence/property instances; row 362 ACC inout `acc_handle_path` input end; `$sampled` of class properties after t0 (Preponed snapshots of host methods; 16.5.1 diagnostic kept); ad8 4a per-bit retime under whole-port split (late split graft; in-flight transactions timing 38.32); R2 linker dedup of identical package copies; elaborate peak RSS +2-4% since ae4; `fsim.application.run_test` of a module-scoped UVM test class runs no phase (class specializations with a non-empty `generate_environment` are skipped by the UVM phase dispatch); row 250 (reset replay of `vhpi_create` and SystemC, `FSIM-SAVE-0018`) and row 246 remainder for frames without probes plus dynamic elaboration; `vhpi_create`d foreign drivers beyond fixed programs and the count-at-run-time resolver program; typedef'd `event` in `hierarchy_sv_declarations.cpp` spelling check and `@(g.ge[8])` where not covered above; config rules and the `uvm_phase_tlm` in-process API build time (132/84 s); `ElaboratedDesign` and `CompiledDesign` pimpl boxing (#206/#207: 86 more objects for 2040 use rewrites); `hir_class_derives_from_uvm` spelling site; `nominal_type` spelling as the last declaration-kind fallback; `vpi_types.hpp` `param_assigns` field dropped; class-static arrays beyond the 16M budget; `vpiParamAssign` remainder; the pre-existing stale-header case: two objects compiled from different contents of a shared header that declares items (localparam etc.), then compiling a third file that includes it, fails with `FSIM-ART-HIR-001` at compile instead of `FSIM-WS-002` at elaboration (repro: a.sv and b.sv include inc.svh with a localparam; compile a, compile b, edit inc.svh, compile a); the uninitialised-value report in `Interpreter::Impl::capture_signal_change_origin` (valgrind, Release, not located); verify replay of variable-hooked activations (record the callbacks' register effects in the compiled run and apply them at the same store in the replay, then drop the `variable_hooks` skip); class defn member full names use `.` after the class (`pk::Xactor.bus`) where 37.10 detail 5 asks for `::` (registry-wide rename). VHDL: issue810 `complex'(re => ..., im => ...)` of a record of an unconstrained generic type (`FSIM-ELAB-VHQUAL-002`, 9.3.3.3); a scalar subtype whose range needs a run-time function starts its signals at INTEGER'LOW (pre-existing); a function-local variable leaking into architecture-level name lookup (`VHACCESS-033`, pre-existing); `x : in sfixed` port with a constrained actual (`HIR-001`, pre-existing); vests45/tc1747 GUARD update cycle and nvc issue1428 first-cycle delta count (owner decisions). UVM 1.2 kit examples: 0/15 end to end on bag2 and on this build (4 now stop at elaboration, since the class executor fallback is gone). Strictness: a lowered constructor call now accepts an array of interface instances for a virtual-interface array formal (Verilator `t_interface_array_class_new` passes, still excluded); 25.9 allows assignment only from an interface instance, a virtual interface or `null`, so this needs a refusal. std_logic_arith UNSIGNED/SIGNED get their own provided-type identities but operand checks still label them as numeric_std's (per-package roots). D6: `vhdl_denotes_provided_package_member` splits the name once per provided-member row (about 50 per `resolve_vhdl_provided_type` and lowerer `family_of_mark` call), +1.6G of the +7.1G elaborate instructions on mixed_codec; a reject-only suffix check comes first next gate.

### 2026-11-09: Gate BA: known gaps, verify replay gaps, SVA local variables and asynchronous aborts, NBA execution order, VHDL literal context (this commit, sweeps `bag2g`, `bag2ga`)

This commit holds gate BA of the 11-09 backlog split (Opus workers ba1-ba6 and their follow-up rounds; list and decisions in `.local-artifacts/followups/backlog-gates-1109.md`): the agc2 known gaps, the `FSIM_KERNEL_VERIFY` replay gaps and the wave AF/AG leftovers. Design notes for SVA local variables and the shared automata are in the Wave AF section at the end of this file. Gate BB (conformance rows, #188, kernel coverage, #183) follows.

**Contents:**
- **Classes and UVM (ba1):** a static call on a parameterized-class specialization keeps the specialization (IEEE 1800-2023 8.25.1): static methods, static task statements, `new` in the target's specialization, static value-container element writes and lowered `$cast` across specializations (schema 108). API flows always prepare the compiled SystemVerilog environment, and UVM 2020.3.1 tears down its sequence roles while the interpreter lives, so both `uvm_phase_tlm` tests pass; the runner checks that `elaborate --aot` writes the kernel cache and the warm run reuses it. Named 4-state types start X (Table 6-7), 2-state executor locals and property writes no longer keep X/Z; a failing class callback around `randomize()` is `FSIM-RUN-0002` with exit 1 instead of `randomize()==0`, and the class executor runs immediate assertions (16.3, 20.11) and the small pure expression kinds; `fsim.application.classes` expectations corrected to the LRM values (`randomize()` 1, hooks 99).
- **VPI, VHDL literals and containers (ba2):** `typedef parrtype [2:1] parrtype2` keeps the outer typedef name (37.25; `vpi-model` passes). VHDL character and intrinsic literals fold by type context and resolver identity (12.3, 12.5), not by spelling or object order; BOOLEAN, BIT, STD_ULOGIC, CHARACTER and declared-enumeration loop parameters are typed per 10.10; scalar `T'VALUE` has the base type's width (16.2.2). VPI memory words under v4 and debug (registry deadlock, word `cbValueChange`, net-array word deposit, 38.34/38.36.1); Tcl writes of queues, dynamic and associative arrays (7.8, default kept by 7.9.11); `$sformatf` with array queries (no silent skips); container declaration initializers (`'{default: v}`) and the associative default in the artifact codec (schema 108).
- **Verify replay (ba3):** the five agc2 replay gaps are closed with no comparison removed: private frame restores and `FileScan` targets are in the generic record, the host store is the mirror oracle for host writes mirrored into kernel slots (with a direct multi-driver fixture), kind-2 element NBAs into slot-held memories are recorded in the slot/bit form their commit applies, and native units stay on under verify.
- **VHDL frames and mixed regions (ba4):**
  - Strings, containers (lines, reference-format values) and private arrays in recursive VHDL frames no longer keep the process off the kernel (`not_compiled:recursive_frame_storage` is left only for a static-tier member, which holds no such registers): the push and pop of such a frame (`frame_push`/`frame_pop` sub 1) save and restore them through the runtime, which owns them (`StaticKernel::frame_storage`, a `library:` helper), as a frame without registers on the thread's frames, merged into the reference's frames on a deoptimization; test `inline-ops-recursive-storage`.
  - A VHDL signal fed by a SystemVerilog port no longer shows an in-between SystemVerilog value on v4 (`MIX vhdl region=0001` before `0011`). The interpreter's rule is fsim's one rule: a delta's generic phases start only once its SystemVerilog regions are empty. The kernel queued its deferred VHDL round into the generic Active batch it was running in (so it ran before the host's NBA updates) and moved waiting `#0` work to the next delta; now the round waits in the delta's generic Inactive queue (`Scheduler::generic_phase_after_systemverilog`), `#0` work resumes in a host Inactive task of the same delta, and commits of SystemVerilog-woken VHDL writes wait too. Witness `mixed_region_port` (scheduling witnesses, interpreter and v4); S16 and cross-language-semantics.md "Time and phase lattice".
  - Follow-up (ba4c): the round's wait made the kernel's VHDL processes the edge resumes run after the host's nonblocking updates of the same delta, so a VHDL flop on a SystemVerilog flop's output (an unresolved VHDL signal the SystemVerilog `output reg` drives, cocotb `mixed_language`) read the new value: no one-cycle lag on v4 and `--engine debug` (`bag1`). A round in a task of a generic queue now runs at once, as the reference runs the delta's VHDL processes in its generic Active batch ahead of the SystemVerilog work the batch queues (IEEE 1076-2019 14.7.5.3), and only its update phase waits for that work in the generic Inactive queue (`vhdl_update_waits_for_host`, `Scheduler::generic_queue_executing`); a round of an activation outside a generic queue still waits whole. Witness `mixed_clocked_port` (VHDL top; scheduling witnesses, interpreter and v4), which also checks the reverse direction (a SystemVerilog flop on a VHDL flop's output, right on `agc2` and `bag1`).
- **SVA (ba5, ba5b-g; ba5f):**
  - Multiclocked property roots (16.13): the else branch of a multiclocked if/else starts at the if's start point (F.3.4.3.4); implies/iff leading clocks are the union of the operands'. SVA clock identity is the resolved expression, not its spelling; `@(cb)` is cb's event (16.16, 14.13).
  - Assertion control: one control word per assertion; `$assertcontrol` levels, scope lists, assertion and directive types, Lock/Unlock; immediate, deferred and fallback directives obey controls; vacuous pass actions after `$assertvacuousoff` (20.11); unique/unique0/priority if violations with the 12.4.2.1 pending queue (`FSIM-ELAB-SVASSERT-005`).
  - `disable iff` reads current values through a hidden net and disables a running attempt at the rise (`cbAssertionDisabledEvaluation`); asynchronous `accept_on`/`reject_on`, `$sampled`/`.triggered` disable conditions and expect with `disable iff` act at the next existing time slot, with no new time slots (16.12, 16.17).
  - Properties with local variables (16.10) and 16.11 call match items run on the automaton in both engines (plan sva5, memo request/answer replay); the old fallback evaluator and its 64-slot cap are gone (`FSIM-SV-SEM-200`); no inferable clock is `FSIM-SV-SEM-472` (16.14.6, 16.16). The native emitter compiles one automaton per distinct plan for the whole design, cached under AOT: on 40 directives with locals at 2M time units, native 12.09 s against the host tick's 18.80 s (34.08 s before).
  - `$rose`, `$fell`, `$stable` and `$changed` with an explicit clocking event, read in a time step that is not a tick of that clock (procedural code, an assertion of another clock), compare the time step's sampled value with the sample of the most recent strictly prior tick (IEEE 1800-2023 16.9.3), both engines; they used to return the value of the last tick. The kernel reads the Preponed words (`KOp::sva_sampled_load` y = 1 + the offset in `sampled_value_words`) when the ring's last sample is not of this time step. In the SystemVerilog domain the four functions on a VHDL std_logic net compare the values SystemVerilog reads (the 21.2.1.3 / UG900 mapping of the mixed contract: 'H' to '1', 'L' to '0' is no change; strength is not part of the value), at ticks and between them, both engines and generated code, and so do the comparing global clocking functions (`$steady_gclk`, `$changing_gclk`, `$rising_gclk`, `$falling_gclk`, 16.9.4; host reads in the kernel; fixture `sampled_gclk_logic9`); VHDL-domain and PSL readers keep comparing the nine codes. Fixtures `sampled_between_ticks` and `sampled_between_ticks_logic9` (plus `-strict`).
  - The clocks of a multiclocked SVA plan report their ticks through hidden tick bits their clock processes set (`<prefix>_ck<k>`), read with current values in the tick, as the single-clock guard does; the events and their triggered state (host-only, `tier:not_compiled:operation`) are gone, so multiclock asynchronous aborts and disable conditions with value change functions act between the ticks in generated code (IEEE 1800-2023 16.13, 16.12.14, 16.12). A procedural assertion's enable is consumed by a process of its own when the monitor clears the leading clock's tick bit (16.14.6.2): the monitor reads sampled values, in which the bit is never set. expect statements take asynchronous aborts and a disable condition that reads a variable of the procedure (16.17): their monitor waits on a tick bit and a wake bit too. A sampled value function without a clocking argument in the guards of a singly clocked monitor with a simple clock gets the clock written out (16.9.3), so its read is a kernel read of the history, not `generic:ReadSignal`. The inline-ops harness now unescapes `A\;B` list arguments, so every entry of `FSIM_KERNEL_ENV` and the `FSIM_FORBID_*` lists applies (the `-strict` variants' `FSIM_V4_STRICT=1` and the `SvaOperation;ReadSignal` forbids were inert before). Fixtures `assertion_multiclock_abort`, `assertion_expect_abort`, `assertion_procedural_abort`, `assertion_inferred_clock` (plus `-strict`); the multiclock tests also forbid the not-compiled tiers and generic SVA reads.
  - `$past`, `$rose`, `$fell`, `$stable` and `$changed` without a clocking argument in a `disable iff` condition, a `default disable iff` condition or a clock expression (`@(...)`) of an assertion, sequence or property are an error, `FSIM-SV-SEM-473`, not an inferred clock (IEEE 1800-2023 16.9.3, 16.12, 16.15); `$sampled` stays legal there. No fixture or corpus case used the inferred form. Frontend tests for the three places plus an explicitly clocked positive case.
- **Scheduling and debug (ba6):** one NBA execution-order key across host and kernel NBAs (4.6 b): host-signal NBAs, `->>`, nonblocking string writes and host-kept array NBAs go through the kernel's NBA queue; v4 publishes earlier outputs before a slot rewrite in one batch. Library-API simulations take the debug plan and are kernel-owned (`host_signals` removed, #195). Owner 11-09 "Sort + LRM order": the switched tests compare a (time, delta, object)-ordered log with exact per-signal histories plus a same-writer order check (4.6 a/b; `signal_change_writer`). `fsim tcl --engine` and `simulate.engine` are honoured; an explicit `--engine` wins. Hook and service times under kernel time warp read the kernel's time (covergroup traces, `$readmem` reports, coverage run time). Element NBAs of dynamic, queue and associative arrays are `FSIM-ELAB-SVASSIGN-001` under SV-2023 (10.4.2), and NBAs to automatic block locals `FSIM-SV-SEM-397`.
- **Fixed after the first gate archive (`bag1`):**
  - cocotb examples/mixed_language (VHDL top): a VHDL flop on a SystemVerilog flop's output read the SystemVerilog nonblocking value in the same delta on v4 and debug (ba4c; details under ba4); witness `mixed_clocked_port` checks both directions.
  - Programs (24.3.1): every continuous assignment of a program was dropped since the HIR handoff, and a top-level program with any assignment failed with `FSIM-ELAB-SVPROGRAM-001`; with gate BA's hidden disable and abort nets, `default disable iff` in a program never disabled (verilator t_default_disable_iff_scope). Program continuous assignments run in the Reactive region; the drivers of an assertion's hidden disable and abort nets run in the Active region, as in design code (ba5j). Tests `inline-ops-assertion-program-disable`, `inline-ops-assertion-program-root` (plus `-strict`).
  - An invalid run-time `$assertcontrol` control_type or a negative levels argument is a warning and the call has no effect (20.11 lists the valid values and requires no error; 21.7.1.2); it was a run error (ba5j; test `inline-ops-assertion-control-type-warning`).
  - A generic type's operators denote the actual type's own operations (IEEE 1076-2019 6.5.3.1, 12.3, 4.9), whatever the instantiating unit's use clauses make visible; agc2 found the user `"="` only through a use clause that leaked into the generic package's lookup, which gate BA's visibility fix removed (ba2i; nvc gentype6; test `vhdl-generic-type-operators`).
  - Corpus exclusions: verilator t_assert_cover and t_assert_cover_off added (the disable condition reads current values from the attempt's start in Observed, so the cover's `$stop` runs; 16.12, 16.6, 4.4.2); t_bitsel_concat removed (1800-2023 A.8.4 allows a select of a function call, and fsim now lowers it) and t_sequence_intersect_varlen removed (its count 84 follows from the 16.12.2 failure time and the 16.12 current-value disable).
- **Tools:** `run_inline_ops.cmake` unescapes list arguments, so every `FSIM_KERNEL_ENV` and `FSIM_FORBID_*` entry applies (the `-strict` variants were inert before). The SystemC compiler test locates sources through `FSIM_TEST_SOURCE_ROOT` (ccache `base_dir` makes `__FILE__` relative). Catalog 3035 codes.

**Gate (archive `bag2`):**
- **ct4 (`r2o`):** strict, verify and mt4 1729/1729; normal 1728/1729, the one failure `run-state-classification` (the new `assertion_control_sources` member had no row). After the row and its `FSIM_RS_IDLE` save check (`r2p`), the save, restart, reset, run-state, classification and assertion-control tests pass 110/110. The agc2 known gaps (`uvm_phase_tlm`, `vpi-model`) and the verify replay gaps pass in every variant.
- **Sweeps `bag2g` and `bag2ga` against `agc2g` and `agc2ga`:** 0 losses in all six suites. verilator: +2 (`t_bitsel_concat`, `t_sequence_intersect_varlen`, exclusions removed, now passing) and 2 newly excluded cases, `t_assert_cover` and `t_assert_cover_off`, whose gold expects no `$stop` from a cover disabled by a condition the same edge's NBA clears (16.12: the disable condition reads current values in the Observed region; see the exclusion text). The first archive `bag1` had 5 verilator and 1 cocotb loss, all fixed above.
- **cocotb against `agc2`:** +0 -0 in all four configurations.
- **Census:** 0 losses in both modes; host=0 for every admitted case; `kernel_deopts` 0 cases. Hosted only verilator t_wait_order WaitOrder (as agc2).
- **vgate:** rc 0. **`collapse_fuzz` seeds 1-200:** 0 failures.
- **D6 campaign `bag2-g5`** (`perf.sh`, 3 samples, CPU 9, ASLR off, xsim timed in the same session, after `compact.sh`): geomean e2e 3.56× (`ae4-g5`: 3.57×); minimum simulate speedup 3.57× on mixed_codec (`ae4-g5`: 3.53× on original_codec). Both floors hold. original_codec's elaborate median was 10.91 s in the campaign (ae4-g5 8.95 s); an original_codec-only A/B under the same protocol gives agc2 9.30-9.45 s and bag2 9.45-9.55 s, so this gate adds about 0.15 s and the rest is the AF/AG waves (agc2 had no D6) plus campaign noise on the first case. codex_throughput simulate is 0.18 s against 0.27 s (SVA automaton as generated code, agc2).

| Case | fsim e2e | xsim e2e | e2e × | fsim sim | xsim sim | sim × | ae4-g5 sim × | Peak RSS MB (ae4-g5 → bag2-g5) |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| original_codec | 13.48 | 30.43 | 2.26 | 2.08 | 7.65 | 3.67 | 3.53 | 2188 → 2272 |
| original_throughput | 5.20 | 16.53 | 3.18 | 1.33 | 7.60 | 5.71 | 5.44 | 993 → 1032 |
| mixed_codec | 9.64 | 25.18 | 2.61 | 1.83 | 6.55 | 3.57 | 3.55 | 1354 → 1387 |
| mixed_throughput | 4.47 | 12.79 | 2.86 | 1.38 | 6.09 | 4.42 | 4.42 | 561 → 581 |
| codex_reference_mode0_frames1 | 2.21 | 9.59 | 4.33 | 0.13 | 3.89 | 30.71 | 30.67 | 312 → 309 |
| codex_reference_mode0_frames2 | 2.32 | 9.64 | 4.16 | 0.13 | 3.94 | 30.92 | 30.69 | 312 → 311 |
| codex_reference_mode1_frames1 | 2.32 | 10.34 | 4.46 | 0.13 | 3.89 | 30.62 | 30.67 | 312 → 311 |
| codex_reference_mode1_frames2 | 2.37 | 10.34 | 4.37 | 0.13 | 3.94 | 31.00 | 30.75 | 312 → 313 |
| codex_throughput_default | 2.36 | 10.29 | 4.35 | 0.18 | 3.99 | 22.56 | 14.32 | 310 → 316 |
| codex_throughput_direct_syndrome | 2.21 | 8.93 | 4.03 | 0.18 | 3.94 | 22.29 | 14.28 | 306 → 309 |

The peak RSS is the maximum over all phases (elaborate on these cases); elaborate peaks grew 2-4% since ae4 on the large cases (backlog: measure per wave).

| Suite | agc2g passed / in scope | bag2g passed / in scope | Excluded (bag2g) |
|---|---:|---:|---:|
| ivtest | 2633 / 2633 | 2633 / 2633 | 278 |
| nvc | 1257 / 1257 | 1257 / 1257 | 225 |
| sv-tests | 1495 / 1495 | 1495 / 1495 | 2 |
| verilator | 2070 / 2070 | 2070 / 2070 | 345 |
| vests | 3663 / 3663 | 3663 / 3663 | 2 |
| vhdl-compliance | 65 / 65 | 65 / 65 | 7 |
| cocotb 2.1 Verilog | 708 / 708 | 708 / 708 | 1 |
| cocotb 2.1 VHDL | 646 / 646 | 646 / 646 | 1 |
| cocotb master Verilog | 735 / 735 | 735 / 735 | 1 |
| cocotb master VHDL | 666 / 666 | 666 / 666 | 1 |

**Backlog (found in this gate, to gate BB):** the class-executor gap table (`.local-artifacts/followups/ba1e-executor-gaps.md`); still-refused SVA forms (expect with locals, multiclock property initializers 16.13.7, items on empty-match subsequences, aborts/disables/clocks reading locals, local inout/output formals, `vpiMatchItem`); variable-reading container initializers; class-static containers written by static initializers; string-array element NBAs (SVCONTAINER-009), function NBAs to static variables (SEM-063), static block-local NBAs; one resolver identity for every compiler-provided VHDL type (remaining spelling checks, PKG-009 on expanded STD.STANDARD prefixes, VHARRAYSEL-006 on a user `boolean`); integral evaluator BIT positions; linker dedup of identical package copies; plain-v4 Tcl `value_change` coalescing; SV always blocks not replayed under verify; `native_cache_statistics()` stub; multi-driver tri glitches at t=0 under v4/debug; Table 20-8 VPI control-task callbacks; plus the gate BB list (conformance rows, #188, af1 kernel coverage, #183).

### 2026-11-09: Wave AF/AG close gate: SVA automaton as generated code, VHDL overload resolution, binding conversions, depth caps removed, conformance rows (`0797462d`, `e623f196`, sweeps `agc2g`, `agc2ga`)

This commit holds everything since `61314b3e`: the backlog wave AF (workers af1-af6) and the conformance and follow-up wave AG (ag1-ag8, cap1, cap2), under the 11-09 scope freeze after round 12, and the fixes for the agc1 sweep regressions. Design notes for the SVA automaton are in the Wave AF section at the end of this file.

**Contents:**
- **SVA (#186 follow-ups, af6):** each directive's attempt automaton is generated code (`SvaAutomatonEmitter`): sequences with joins, `throughout`, `first_match`, property trees, started-list kinds, any consequent, multiclocked plans, per-instance bounds; only a malformed plan keeps the host tick. Kernel reads of wide, Logic9 and global-clocking sampled values. `FSIM_KERNEL_SVA_CHECK=1` checks each generated tick against `sva::Monitor`.
- **VHDL (af1, af2, af3, af5):**
  - Overload resolution is strict IEEE 1076-2019 12.5 for every literal in every context; a literal that fits several overloads is `FSIM-ELAB-VHENUM-004`. One STANDARD catalog (`src/semantic/vhdl_standard_catalog`) serves the resolver and VHPI.
  - ieee `resolved`, numeric_std `std_match` (all overloads, with the body's warning) and `find_leftmost`/`find_rightmost`; `to_hstring`/`to_ostring` give 'X' for a partly-Z nibble.
  - An inertial rewrite of a multi-bit scalar with pending transactions is decided per whole transaction (10.5.2.2 step 3), both engines. Delayed and transport writes of compiled VHDL processes are kernel projected waveforms (`KOp::net_delay` sub 1).
  - Wide dynamic-index writes into resolved slots (`WriteProjectedDynamicSlice`) and wide dynamic stores compile as word loops above 8 chunks; the 20,000-operation expansion cap is removed.
  - Binding indications: port-map and formal conversions get a real intermediate signal per component port (7.3.2.2); generic maps follow the LRM; an unassociated local port is `FSIM-ELAB-VHCOMP-017`. Chained formal designators parse (6.5.7.1). Dormant foreign-architecture drivers (DesignIR 8).
  - Recursive subprograms with formals and locals get compiled frames on a growable heap call stack (`NativeCallStack`; strings, containers and private arrays in recursive VHDL frames are `not_compiled:recursive_frame_storage`, backlog).
- **Fixed caps (cap1, cap2, owner 11-09):** depth caps are removed (constant-function recursion, class call depth, instance depth, VHDL folding frames, PSL/Tcl/SVA/comment nesting); deep recursion runs on a switched stack (`support::with_stack`); non-termination is caught by step and work budgets only. Audit: `.local-artifacts/followups/fixed-caps-audit-1109.md`.
- **SystemVerilog and UVM (af4):** the UVM 1.2 separate-library flow elaborates; `uvm_top` and the other package handles bind to the native services' handles under 1.2 and 2020.3.1; UVM 1.2 save/restart/reset variants; a design class the specializer drops is always an error, fixed at its source. Forward `typedef class X;` completed by a parameterized typedef (6.18, 8.27).
- **Foreign interfaces (ag1-ag8):** VPI array-var class properties (`vpiArrayVar`, 37.17/37.33) with element handles, `vpi_get/put_value_array` on fixed-size arrays; VHPI binding and conversion objects, uniform component-instance ports, row 246 debug locals (`frame_locals`), PostAnalysis audit; library-API simulations without a run access plan keep host signals (`host_signals`, #195 split) while `--engine debug` stays kernel-owned.
- **Tools:** `simulate.engine` config key (`--engine` wins). `FSIM_KERNEL_VERIFY` replays compiled SystemVerilog thread activations (af3); see the replay gaps below.
- **agc1 sweep regressions fixed (before agc2):**
  - nvc conv12, conv16, elab14, elab19, elab22, issue405, issue714, issue1074, issue1094: a matured kernel projected transaction did not reach wired formals or conversions; `follow_slot_update` now propagates it as `commit_round` does (14.7.3.3).
  - vests tc744, nvc vests41: a behavioral thread's jump into its expanded family accesses was mapped to the end of the body (`map_target`).
  - nvc ieee16: logic9 registers reached the real/math payload through the generic bridge (`numeric_register`).
  - nvc wait12: a postponed process's delayed write had no timer armed after a region run (`run_hosted_region`).
  - ivtest sv_export5, sv_ps_method1, sv_ps_method3, verilator t_package_verb, t_static_init_pkg_order: package name initializers.
  - verilator 69 and sv-tests 18 SVA cases in the AOT sweep: the body cache did not serialize `sva_plans` (bodies magic v11).
  - Regression fixture `tests/fixtures/vhdl/behavioral_process/kernel_paths.vhd` covers the four kernel paths; each part fails on agc1.

**Gate (archive `agc2`):**
- **ct4:** normal 1639/1643, strict 1638/1643, verify 1630/1643, mt4 1639/1643. Known gaps in every variant: `uvm_phase_tlm` x2 (static calls on a parameterized-class specialization lose the specialization, 8.25.1; owner 11-09 backlog) and `vpi-model` x2 (`parrtype2` typedef name; owner 11-09 backlog). Verify and strict: the replay gaps below.
- **Sweeps `agc2g` and `agc2ga`:** 0 losses and 0 gains against `ae4g` and `ae4ga` in all six suites.
- **cocotb against `ae4`:** +0 -0 in all four configurations.
- **Census:** 0 losses in both modes; host=0 for every admitted case; `kernel_deopts` 0 cases (ae4: 2 / 11). Hosted only verilator t_wait_order WaitOrder (as ae4).
- **vgate:** rc 0. **`collapse_fuzz` seeds 1-200:** 0 failures.
- **D6:** skipped at this gate (owner 11-09); `ae4-g5` stays the last campaign. Simulate peak RSS on original_throughput (no library, same workspace recipe): agc1 677-684 MB, sd1 717-731 MB, ae4 779-797 MB, so the ae4 +54 MB is gone; not re-measured under D6 conditions.

| Suite | ae4g passed / in scope | agc2g passed / in scope | Excluded (agc2g) |
|---|---:|---:|---:|
| ivtest | 2633 / 2633 | 2633 / 2633 | 278 |
| nvc | 1257 / 1257 | 1257 / 1257 | 225 |
| sv-tests | 1495 / 1495 | 1495 / 1495 | 2 |
| verilator | 2070 / 2070 | 2070 / 2070 | 345 |
| vests | 3663 / 3663 | 3663 / 3663 | 2 |
| vhdl-compliance | 65 / 65 | 65 / 65 | 7 |
| cocotb 2.1 Verilog | 708 / 708 | 708 / 708 | 1 |
| cocotb 2.1 VHDL | 646 / 646 | 646 / 646 | 1 |
| cocotb master Verilog | 735 / 735 | 735 / 735 | 1 |
| cocotb master VHDL | 666 / 666 | 666 / 666 | 1 |

**Verify thread-replay gaps (backlog, 11-09 freeze).** Nine tests fail only under `FSIM_KERNEL_VERIFY`, and `inline-ops-sampled-logic9` only under strict with its own verify step. After a side review asked for per-case proof, each was traced; none shows a wrong compiled value (`.local-artifacts/followups/verify-thread-replay-gaps-1109.md`):
- A private frame's array restore at `CallableFramePop` is not in the generic record (`sv_mutable_index_callable_fold_batch58`).
- A host write the compiled run mirrors into a kernel slot is only recorded by the reference (`sv_language_details_batch51`, cmos; both sides make the same host write).
- `FileScan` (`$sscanf`, `$fscanf`, `$value$plusargs`) signal and host targets are not in the generic record, so the reference reads stale values (`sv_sscanf_*`, `sv_sformat_packed_output_batch58`, `static-kernel-behavioral`, `plusargs`); the tests check the scanned values themselves and the compiled run passes them.
- `verify_writes` reads a kind-2 entry (an unpacked-array element NBA, indexed into `nba_`) as a kind-1 pending write and crashes (`systemverilog-scheduling-witnesses`, `static-kernel-image`, fixed_array_write at O2).
- Verify switches native units off, so hosted assertion processes run on the interpreter, which strict refuses (`inline-ops-sampled-logic9`).
- The verify messages now name the first differing word with both values, the operation type, and whether the host writes agree (message text only; built after `agc2`).

**Backlog (found in this wave, not regressions):** the SV->VHDL extra in-between value on v4 (ag5, `sv_region_leaf`); multiclocked non-sequence roots stay refused; kernel-order replay for library-API simulations; strings, containers and private arrays in recursive VHDL frames; UVM state in the save file (#188); #183 idle plug-in cost.

### 2026-11-08: Wave AE gate: SVA operations in the kernel, wide operations inline, save/restart/reset, conformance rows (this commit, sweeps `ae4g`, `ae4ga`)

This commit holds everything since `bf5d40be`. That is waves Y through AE (#166, #172–#191, #128/#185, #150, #109, #186) under the 11-07 scope freeze (`.local-artifacts/followups/freeze-1107.md`), and the fixes for the ae3 sweep regressions. Design notes for #166 and #186 are in the entries below and in the Wave AC/AD/AE sections at the end of this file.

**Contents:**
- **SVA in the compiled kernel (#186, #182):**
  - Assertion evaluators and region members compile (wave AC).
  - Each directive has one attempt block (`sva::AttemptStorage`) with sampled-history rings (stage 1).
  - New ops `KOp::sva_tick`, `sva_outcome` and `sva_sampled_load` (stage 2).
  - The plan text is now `sva3`, with one span per guard.
  - Stepping is strict (39.5.2): a step at or before the last tick, or on a running attempt, is refused.
  - Attempt-start reports bind when a library first registers `cbAssertionStart`.
- **Wide operations inline (#166):**
  - `KOp::wide_alu` handles all the binary, shift, reduction, select, field and matching families.
  - Above 8 chunks every wide family compiles as an IR word loop (owner 11-08). That covers the ALU families plus load, copy, constant, concat, the slot/shared/resolved stores, moves, memory elements and the part-insert copy.
  - Narrow dynamic extract and part-select are inline.
  - Inline writes now also cover memory element part writes, and dynamic and part writes to resolved slots.
  - A Logic9 value written to a four-state slot collapses its codes.
- **Save, restart and reset (#128, #185):**
  - Commands: `$save`, `$incsave`, `$restart`, `$reset`, `$reset_count`, `$reset_value`; `simulate --save-at/--save-file/--restart`; Tcl `fsim::save` and `fsim::restart`.
  - Foreign lifecycle callbacks: VPI, VHPI and PLI TF.
  - New tables `docs/run-state-classification.tsv` and the check `fsim.run-state-classification`.
  - Refusals: `FSIM-SAVE-0001`–`0022`. UVM state stays refused (#188).
- **Conformance (#150, #109):**
  - VPI: assertion, primitive/UDP, class, clocking, timing-check, delay and frame rows.
  - VHPI: `vhpi_create` and driver rows, the PostAnalysis audit and the capability claim.
  - PLI: ACC delay and TF reason rows.
  - DPI: export dispatch scope and the disable protocol (35.9).
  - `vpi_put_delays` gate, tranif and net splits are journalled, so they survive restart and reset. A split that fails at the safe point reports `FSIM-VPI-SPLIT-001` and the run exits non-zero.
- **Language:**
  - Annex D `$scope`/`$showscopes`/`$showvars`; `$list` is refused.
  - A disable of a block ends the tasks it called (#174, 9.6.2).
  - Deferred assertion actions (#175, 16.4).
  - Per-event `iff` guards (9.4.2.3).
  - Procedural concurrent assertion clock inference (16.14.6).
  - Mixed language standards (#177).
  - Virtual `super.method()` across standards (#178).
  - VHDL subtype `'left` and `'image` (#180).
  - VHDL #191 (below).
- **Memory:**
  - VitalDelay wire-delay fields are boxed (#172).
  - No run-long outcome log for concurrent assertions: events go through the hook and VPI only.

**Behaviour changes against `bf5d40be`:**
- `@(posedge a or negedge b iff g)` binds `g` to `negedge b` only (IEEE 1800-2023 9.4.2.3). It used to guard the whole control.
- A deferred assertion action is null or a single subroutine call (16.4). System tasks count, so `assert #0 (e) else $display(...)` is accepted; a begin-end block is `FSIM-SV-SEM-250`. As a result, ivtest `sv_deferred_assert1` and `sv_deferred_assume1` now run their Icarus-diagnostic gold, which is out of scope. The owner accepted this on 11-08.
- A procedural concurrent assertion needs a clocking event or an inferable clock (16.14.6, `FSIM-SV-SEM-470`, `-471`).
- VHDL units mix only within {1987–2002} or within {2008, 2019} (`FSIM-ART-VHDEP-001`). INTEGER is 64 bits design-wide if any unit is VHDL-2019. SystemVerilog packages and units of different standards mix, and only a differing compatibility profile is refused (`FSIM-FE-STANDARD-003`).
- `$list` is refused (`FSIM-ELAB-SVSCOPE-002`). `$showscopes`/`$showvars` output is fsim-defined, because Annex D gives no format.
- The concurrent assertion outcome accessor is removed, and the log no longer appears in `app.assertions`.

**Fixes for the ae3 sweep regressions against `sd1g`:**
- `t_if_deep`, `t_opt_localize_deep`: `resolve_statement`'s 43 KB frame is split into noinline helpers.
- `br_gh330`, `t_math_cond_huge`: `hir_contains_deferred_assertion` now visits each shared HIR subtree once.
- `nvc/shift2`: compiled narrow `rol` rotated right.
- `pr734`: inline wide ops built each value as one LLVM iN. At 69,120 bits they took 6–40 s to compile; they are now word loops above 8 chunks. 69,120-bit add, or and shift run in 0.02–0.03 s; sd1 takes 0.03 s.
- `t_property_untyped`: an unclocked sampled read had no planned ring. A ring added mid-run moved the layout under the compiled kernel. The plan now keeps rings for unclocked reads. Adding or moving a ring after a compiled kernel binds the layout is an internal error (owner 11-08).
- VHDL #191 (owner 11-08, test unchanged):
  - A process-local constant array with non-literal elements folds when the evaluator gives an in-range value; the whitelist is dropped.
  - The predefined BIT_VECTOR/BOOLEAN_VECTOR logical, shift and `&` operators give their result an index range (IEEE 1076-2008 9.2.2, 9.2.4, 9.2.5), also when STD_LOGIC_1164's operators are visible.
- **Large-width differential tests** at 300, 640, 701, 1,400 and 69,120 bits are identical on the interpreter and v4. They cover a 1,400-bit SV↔VHDL resolved bus, a w=1400 part insert of narrow sources, and memory elements.

**Gate (archive `ae4`):**
- **ct4:** 1529/1530 in normal, strict, verify and mt4. The one failure was `fsim.run-state-classification`, on the two new ring-guard flags. Their rows were added, and the test passes in all four variants.
- **Sweeps `ae4g` and `ae4ga`:** 0 losses against `sd1g` and `sd1ga`, except the two owner-accepted ivtest cases above.
- **cocotb against `sd1`:** +0 −0 in all four configurations. `test_rising_edge_leak`'s ae3 loss was owner-accepted noise (mimalloc purge) and did not recur.
- **Census:** 0 losses in both modes; host=0 for every admitted case. `kernel_deopts` is 2 cases / 11 (sd1 3 / 12).
- **vgate:** rc 0.
- **`collapse_fuzz` seeds 1–200:** 0 failures.

| Suite | sd1g passed / in scope | ae4g passed / in scope | Excluded (ae4g) |
|---|---:|---:|---:|
| ivtest | 2635 / 2635 | 2633 / 2633 | 278 |
| nvc | 1257 / 1257 | 1257 / 1257 | 225 |
| sv-tests | 1495 / 1495 | 1495 / 1495 | 2 |
| verilator | 2070 / 2070 | 2070 / 2070 | 345 |
| vests | 3663 / 3663 | 3663 / 3663 | 2 |
| vhdl-compliance | 65 / 65 | 65 / 65 | 7 |
| cocotb 2.1 Verilog | 708 / 708 | 708 / 708 | 1 |
| cocotb 2.1 VHDL | 646 / 646 | 646 / 646 | 1 |
| cocotb master Verilog | 735 / 735 | 735 / 735 | 1 |
| cocotb master VHDL | 666 / 666 | 666 / 666 | 1 |

**D6 campaign `ae4-g5`** (`perf.sh`, 3 samples, CPU 9, ASLR off, xsim timed in the same session, after `compact.sh`):
- Geomean e2e is 3.57× (`sd1-g5`: 3.59×). The minimum simulate speedup is 3.53× on original_codec (`sd1-g5`: 3.49×). Both floors hold.
- original_throughput's simulate phase is 1.38 s against 1.28 s in `sd1-g5`. In an interleaved A/B (4 rounds, simulate only), sd1 takes 1.29–1.35 s and ae4 1.34–1.37 s. Instructions rise by 0.6%, from 18.486G to 18.600G.

| Case | fsim e2e | xsim e2e | e2e × | fsim sim | xsim sim | sim × | sd1-g5 sim × | Peak RSS MB (sd1-g5 → ae4-g5) |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| original_codec | 11.41 | 28.96 | 2.54 | 2.08 | 7.34 | 3.53 | 3.49 | 2256 → 2188 |
| original_throughput | 5.39 | 16.42 | 3.05 | 1.38 | 7.50 | 5.44 | 5.90 | 1003 → 993 |
| mixed_codec | 9.13 | 24.92 | 2.73 | 1.83 | 6.49 | 3.55 | 3.55 | 1377 → 1354 |
| mixed_throughput | 4.46 | 13.04 | 2.92 | 1.38 | 6.09 | 4.42 | 4.30 | 551 → 561 |
| codex_reference_mode0_frames1 | 2.26 | 9.43 | 4.18 | 0.13 | 3.84 | 30.67 | 30.59 | 309 → 312 |
| codex_reference_mode0_frames2 | 2.26 | 9.43 | 4.17 | 0.12 | 3.84 | 30.69 | 30.69 | 303 → 312 |
| codex_reference_mode1_frames1 | 2.31 | 10.03 | 4.35 | 0.13 | 3.84 | 30.67 | 30.42 | 311 → 312 |
| codex_reference_mode1_frames2 | 2.26 | 9.93 | 4.40 | 0.12 | 3.84 | 30.75 | 30.53 | 305 → 312 |
| codex_throughput_default | 2.41 | 10.08 | 4.19 | 0.27 | 3.94 | 14.32 | 14.25 | 311 → 310 |
| codex_throughput_direct_syndrome | 2.26 | 8.78 | 3.89 | 0.28 | 3.94 | 14.28 | 13.90 | 296 → 306 |

The campaign's peak RSS is the maximum over all phases, which is elaborate on these cases.

**Memory (open; owner 11-08: backlog, investigate at the next gate).** On original_throughput with no library, simulate's peak RSS is 745 MB on sd1 and 799 MB on ae4 (+54 MB, +7%):
- The growth happens at setup: a 1 ns run shows the same peaks.
- mimalloc's statistics: the 1.2 KiB bin grows by 43 MiB (54.8k → 89.8k objects), the 3.5 KiB bin by 13 MiB and the 768 B bin by 6 MiB.
- The 192 B and 320 B bins traded places back: that is #172's boxing of the VitalDelay wire-delay fields.
- The types that grew are not identified. That needs a heap-profiling build without mimalloc, because heaptrack sees no allocations under the static override.
- The sd1 step (665 → 728 MB against fc9b) is open in the same follow-up.

**Assertion-heavy design and idle plug-in (#183, freeze: measure after #186 stage 2).** The design is `asrt` (64 asserts and 64 covers, 200k cycles). The runs are interleaved, 3 rounds on CPU 9, and every output is identical:

| | No library | Idle VPI library | Idle cost | Peak RSS |
|---|---:|---:|---:|---:|
| sd1 | 53.9–56.6 s | 65.7–66.3 s | +11.7 s (1.21×) | 4.88 GB |
| ae4 | 33.1–33.9 s | 45.1–45.8 s | +12.2 s (1.37×) | 153 MB |

#186 stage 2 and the removal of the outcome log make the run 1.6× faster, and peak RSS drops from 4.88 GB to 153 MB. The idle library's absolute cost is unchanged, at about 12 s. It is above the 5% bar, so #183 goes to the backlog with these numbers.

**Backlog (found in this gate, not regressions; sd1 behaves the same):**
- A pure-VHDL std_logic signal with several VHDL driver processes is not kernel-owned. The planner owns a resolved VHDL signal only with one driver per element, and the #164 resolved slots cover sv_wire and SDF multi-source nets only. Follow-up: extend those slots to std_logic resolution over VHDL drivers.
- A VHDL process that drives a 1,400-bit std_logic inout also driven by an SV net is not compiled (`tier:not_compiled:register_width`). As a result, the word-loop paths for queued VHDL resolved-net stores and nine-value net constants above 8 chunks cannot be reached from source in this gate.
- The interpreter path of live DEVICE retiming and live net-delay splits was checked by hand only. ctest covers v4.

### 2026-11-07: SDF net delays and SystemVerilog <-> VHDL ports gate, #149, #152, #164–#171 (commit `bf5d40be`, sweeps `sd1g`, `sd1ga`)

This commit holds the two 11-06 entries below (twelve-transition SDF net delays in the kernel, per-source INTERCONNECT, the VITAL SDF map, two-sided buses, weak values and sources, the LRM port contract) and the 11-07 follow-ups: foreign and HDL writes of group-mode nets, #171 (released nets take their drivers' value), and the faster ctest checks. The owner approved one gate for all of it (11-06).

**Behaviour changes against `b08d0256`:**
- A released SystemVerilog net takes its drivers' value (IEEE 1800-2023 10.6.2), not a value deposited before the force. This affected both engines in `b08d0256` and earlier (#171).
- `std_ulogic'val`, `'succ` and `'pred` returned the low bit of the position: `'val(7)` gave '1', not 'H'. This affected both engines in `b08d0256` and earlier.
- SDF for VITAL VHDL cells must be given at elaborate. `simulate --sdf`, Tcl and the C/C++ sessions reject them with FSIM-SDF-VITAL-008, so cocotb flows pass SDF in `ELAB_ARGS`/`elab_args`.

**Gate (archive `sd1`):**
- **ct4:** 1330/1330 in normal, verify and mt4.
  - Strict had 3 transient failures at -j12, a race on the systemc working directory. They passed when rerun alone.
- **Sweeps `sd1g` and `sd1ga`:** 0 losses against `fc9bg` and `fc9bga`.
- **cocotb against `fc9b`:** +0 −0 in all four configurations.
- **Census:** 0 losses in both modes.
- **vgate:** rc 0.
- **`collapse_fuzz` seeds 1–200:** 0 failures.

| Suite | fc9bg passed / in scope | sd1g passed / in scope | Excluded |
|---|---:|---:|---:|
| ivtest | 2635 / 2635 | 2635 / 2635 | 276 |
| nvc | 1257 / 1257 | 1257 / 1257 | 225 |
| sv-tests | 1495 / 1495 | 1495 / 1495 | 2 |
| verilator | 2070 / 2070 | 2070 / 2070 | 345 |
| vests | 3663 / 3663 | 3663 / 3663 | 2 |
| vhdl-compliance | 65 / 65 | 65 / 65 | 7 |
| cocotb 2.1 Verilog | 708 / 708 | 708 / 708 | 1 |
| cocotb 2.1 VHDL | 646 / 646 | 646 / 646 | 1 |
| cocotb master Verilog | 735 / 735 | 735 / 735 | 1 |
| cocotb master VHDL | 666 / 666 | 666 / 666 | 1 |

**D6 campaign `sd1-g5`** (`perf.sh`, 3 samples, CPU 9, ASLR off, xsim timed in the same session):
- Geomean e2e is 3.59× (`fc9b-g5`: 3.66×). The minimum simulate speedup is 3.49× on original_codec (`fc9b-g5`: 3.55×, mixed_codec). Both floors hold.
- `compact.sh` failed again because sudo asked for a password.
- original_codec e2e is 12.27 s in this campaign against 10.76 s in `fc9b-g5`. That run-to-run drift is in fsim's elaborate time, and an interleaved A/B did not reproduce it (3 rounds, original_codec):

  | | fc9b | sd1 |
  |---|---:|---:|
  | Elaborate wall | 10.7–11.7 s | 10.8–11.6 s |
  | Elaborate instructions | 71.99G | 73.13G (+1.6%) |
  | Simulate wall | 2.88–3.04 s | 2.84–3.36 s |
  | Simulate instructions | 24.60G | 24.72G (+0.5%) |

| Case | fsim e2e | xsim e2e | e2e × | fsim sim | xsim sim | sim × |
|---|---:|---:|---:|---:|---:|---:|
| original_codec | 12.27 | 28.71 | 2.34 | 2.13 | 7.45 | 3.49 |
| original_throughput | 5.19 | 16.17 | 3.11 | 1.28 | 7.55 | 5.90 |
| mixed_codec | 9.28 | 25.18 | 2.71 | 1.83 | 6.50 | 3.55 |
| mixed_throughput | 4.57 | 12.89 | 2.82 | 1.43 | 6.14 | 4.30 |
| codex_reference_mode0_frames1 | 2.16 | 9.28 | 4.30 | 0.13 | 3.84 | 30.59 |
| codex_reference_mode0_frames2 | 2.11 | 9.38 | 4.45 | 0.12 | 3.84 | 30.69 |
| codex_reference_mode1_frames1 | 2.31 | 9.93 | 4.30 | 0.13 | 3.84 | 30.42 |
| codex_reference_mode1_frames2 | 2.31 | 10.13 | 4.39 | 0.13 | 3.84 | 30.53 |
| codex_throughput_default | 2.41 | 10.13 | 4.20 | 0.28 | 3.94 | 14.25 |
| codex_throughput_direct_syndrome | 2.06 | 8.52 | 4.14 | 0.28 | 3.84 | 13.90 |

**Foreign-run cost** (original_throughput, interleaved, CPU 9). Both binaries are above the A-G7 targets in this session. The owner accepted the cost on 2026-11-07.

| | Idle library | Clock watch |
|---|---:|---:|
| `fc9b` | 1.31× | 1.51× |
| `sd1` | 1.36× | 1.55× |

**Memory (open, follow-up).** sd1 uses more memory than fc9b on original_throughput, even with no library loaded:
- Peak RSS rises from 665 to 728 MB, minor faults from 17.7k to 33.4k, and sys time by about 0.06 s.
- mimalloc's statistics show about 245k live objects moving from the ≤192 B bin to the ≤320 B bin, about +30 MB.
- The public `Operation`, `Process` and `Signal` types did not change size. The struct that grew is not identified yet.

### 2026-11-06: SDF interconnect delays with twelve transitions and pulse limits (this commit)

The owner asked for IEEE 1364-2005 16.2.4 in the kernel: twelve transition delays, reject and error limits for each, any number of pending schedules.

- **`WriteNetDelay`** replaces the `WriteInertial`/`WriteInertialSlice` of the SDF copy drivers (`sdf_net_delay_split.cpp`, `add_drivers`). It carries 36 ticks (delays, reject limits, error limits in Table 30-2 order) and an optional bit offset. Runtime schema 102.
- **State.** `Impl::pending_net_delay_writes` (key as `pending_inertial_writes`): per bit a list of pending changes (time, detection time, limits, value) with ascending times, and one scheduler task for each distinct time (cancelled with its last change).
- **Filtering** (`Impl::schedule_net_delay`): a new value `v` compares with the last pending value (else the driver's current bit); a pulse narrower than the reject limit of that pending change removes it and the loop repeats; from the reject to the error limit its value becomes x and `v` follows from x; then `v` is scheduled with the delay of its transition, deleting the pending changes at or after its time. `mature_net_delay` commits the bits due at a time as one slice.
- **Interpreter and kernel** share it: `Impl::PendingNetDelayWrites::change` and `mature` (per-bit pending lists, filtering, wake bookkeeping) are storage-agnostic; the interpreter schedules a scheduler task per wake, the kernel pushes a timer. The first client of kernel-owned delayed updates (family D step 5b): `StaticKernel::net_delay_write` keeps a `NetDelaySite` per member and operation, its maturities are `Timer`s with `net_delay` set in `timers_` (ordered by the writer's process, so they land in its stable order; `collect_timers` matures them before the threads of the step run, `next_timer` and `arm_timer` drop lapsed ones, warp mode needs nothing more), and `net_delay_mature` writes the bits as the member through `write_slot_value`. The target is no longer a host signal (`static_kernel_host_signal`, `host_delayed_writes_`). WriteNetDelay compiles to `KOp::net_delay`, whose generated code calls `fsim_sk_net_delay` directly (no generic instruction); the helper and the operation tier both call `net_delay_write`. A copy with several drivers (per-source groups) is a resolved slot (`several_net_delay_writers` in the planner, `build_fresh`), the plan is v10 (compiled bodies v7 and kernel image v6 after the #168 merge added the weak mask and the 56-byte write record; x8 set v6/v5 with `KOp::net_delay`). Multi-threaded runs: the parallel planner counts `WriteNetDelay` as register-only (its write happens later, through the kernel's timers), so it no longer makes its unit's whole level opaque, and `KOp::net_delay` no longer keeps its unit off the lanes. A worker logs the write as a `LaneOutput::Kind::net_delay` and the leader's replay calls `net_delay_write` at the unit's place in the serial order. The SDF fixture's 1- and 4-thread traces match. A copy with several bit or source drivers stays on the leader, as every resolved slot's writes do. Limits: a driver with a non-default drive strength stays a host member (pre-existing rule), pending changes are not part of save/restart (as before), and a mixed VHDL kernel is not exercised.
- **SDF.** A delval of two or three values `((d) (r) (e))` parses on INTERCONNECT and PORT; `SdfPlannedAnnotation::reject_ticks/error_ticks` (plan schema 5), `SdfNetDelayInfo::reject/error` (twelve each, empty for none).
- **VPI.** `retime_net_load` and the module input port put retime `NetDelayTable` through `Simulation::set_verilog_net_delay_table`; `vpi_get_delays` reads the limits.
- **Test.** `vpi-sdf-delays` gains `ux` (12 distinct delays, x and z transitions) and `up` (pulse dropped, x, passed, three transported changes, per-transition limits); the expectations are derived in the fixture comments.

### 2026-11-06: SystemVerilog <-> VHDL ports under the LRM + mapping contract (#152, this commit)

The owner decided on 2026-11-06 to drop xsim parity for mixed scheduling. No standard orders zero-delay events across languages, and AMD UG900 documents only the value table. The contract is now the LRM port rules plus the logic mapping, and order within a time step is unspecified (`docs/cross-language-semantics.md`). Tests check values at time-step boundaries.

- **Reverted.**
  - B2: xsim's `#0`/timer-wake interleaving across the boundary. It broke 10 ctests, including the cocotb mixed suite and `mixed_vhdl_flop_after_sv_flop`.
  - B1: the split SV/VHDL input-port views. Ports are aliases again, as at b08d0256, and the artifact schema is back to 101.
  - The 11-03 same-pass rule stays.
- **Kept from #152.**
  - `S'STABLE`/`S'QUIET` as process sensitivities (IEEE 1076-2019 16.2.4). Before, `'QUIET` on an SV-driven prefix never returned to TRUE.
  - SystemVerilog reads of a shared std_logic in four states: `%b` prints x for U/W/-.
- **VHDL drivers of SystemVerilog nets** (`register_driver`). A VHDL out/inout driver starts at its port's default (14.7.2), and the default 'U' reads as x. The net's SystemVerilog drivers start at z.
  - A VHDL writer is a generic-domain process with a language standard; fsim's own generic processes carry none, and UDPs carry one but run in the SystemVerilog domain.
  - A driver of some elements starts at z on the others, so per-element drivers of an out vector do not make every bit x (`static-kernel-vhdl`).
  - The first SV driver to register replaces the net's value with its own resolution. The net's elaborated value is therefore kept in `elaborated_net_initial_values` for VHDL drivers that register later; only nets whose value that registration changes get an entry.
  - Before, `wire io; assign io = 1'bz;` on a VHDL inout read z until VHDL assigned it.
- **Cross-language inout (B3).**
  - An inout whose actual resolves in its own language shares that signal. `FSIM-ELAB-BIND-030` now applies only to unresolved actuals.
  - An SV net on a VHDL std_logic inout is promoted to nine values when it is connected (`connect_compiled_boundary_port`), so the VHDL driver keeps its 'L'/'H'/'W'. The sv_wire resolution counts these as weak 0/1/x (owner: an fsim extension of UG900), so a VHDL pull-up yields to an SV 0.
  - Both sides read the resolved net through the table: 'H' reads as '1'. For that reason such a net is neither kernel-owned nor on the identity single-driver routes.
  - **Fast path (#161, owner "make a fast-compiled path for this case").** Timed on 256 VHDL leaves (`io <= 'H' when n = '1' else '0'`) under one SV top: the inout took 50.2 s against 3.4 s for the same leaves with `out` ports, every net on the general path.
    - Elaboration (`hierarchy_resolution.cpp`) returns a promoted net to four states when its only source is one process of the port's instance driving every bit, with no conversion driver. With a single driver the resolution is the mapping alone, which the four-state net applies on the write. That brought the run to 30.2 s, all of it spent in kernel deoptimizations on the 'H' constant.
    - The kernel (`simir_static_kernel_compiled.cpp`) now loads a VHDL constant holding 'H', 'L', 'W' or '-' as its four-state value when the register is only read as the value of writes to four-state slots.
    - `FSIM_KERNEL_VERIFY` compares a run's writes to a four-state slot through the same mapping, since the reference evaluator queues 'H' where the compiled body queues 1. Both commit 1.
    - Result: inout 3.46 s, out 3.46 s (0 deoptimizations). `FSIM_KERNEL_VERIFY` is clean on the benchmark and on both inout fixtures. Targeted ctest (26), the vhdl, mixed-language and static-kernel labels (100) and full ctest (1253/1253) pass.
    - Real two-sided buses (SV and VHDL drivers on one net) still took the general path; #164 below.
  - **Two-sided buses (#164; owner "make the two-sided bus fast path", "You must not leave anything on the slow path", "Resolve bus writes inline in the compiled code").**
    - The planner (`elaborated_design_static_kernel.cpp`, `resolved_net`) owns a nine-value sv_wire net of a mixed VHDL kernel with no conversion driver when every writer is a member with default strength.
    - The kernel gives it a four-state *resolved slot*. The sources follow the slot's planes in the arena (`Slot::net_processes`, four Logic9 code planes each), seeded from the host's driver records at build time and kept in the kernel image.
    - SystemVerilog stores (`store_slot` sub 2/3, and `wide_store` per 64-bit chunk) write their source and resolve the touched words in generated code (`emit_store_net`), with notification as for other stores.
    - VHDL assignments queue inline (narrow, indexed, and wide in chunks). Nine-value constants such as `(others => 'H')` or `"LHW-"` queue as kind 3 writes whose codes sit in the body's constants. `commit_writes` resolves them with a single-word fast path.
    - Publication and materialization commit each source as its own driver. Resolved writers stay serial and outside delta collapse and store forwarding.
    - Timed on 400 µs runs of 16 leaves; the control has the same SV and VHDL drivers on separate nets:

      | design | before (helper calls) | now | control |
      |---|---|---|---|
      | tri (`'0'`/`'Z'` vs SV 1/z) | 6.20 s | 5.15 s | 4.48 s |
      | pull (`'0'`/`'H'` vs SV 0/z) | 7.15 s | 4.76 s | 4.46 s |
      | wide (128-bit, `'0'`/`'H'`) | 7.15 s | 6.91 s | 5.84 s (VHDL only) |

    - Helper calls fell from about 6M to 1 per run (tri, pull); there are 0 deoptimizations. The rest of the time is the resolution itself.
    - Wide keeps about 10.7k calls of the generic `wide_concat` helper. It builds the SV value `{64'h0, 64'h…}`, not the bus write, and is used for every wide concatenation in the kernel.
    - `FSIM_KERNEL_VERIFY` and the interpreter agree on all three designs. Targeted ctest (98) and full ctest (1253/1253) pass.
    - **Covered by #168/x7:** a computed 'H'/'L'/'W'/'-' held in a VHDL register (for example `sda <= sda_int`) no longer deoptimizes: registers carry a weak mask beside the 'U' mask (shadow word `b`, wide mask chunks' `b` words; docs/engine-v4-semantics.md S15), enabled per design (`CompiledBody::weak`), so VHDL without weak elements has unchanged code. Test: `fsim.application.vhdl-weak-values`.
    - **Weak sources (#168, closed 2026-11-06):** `fsim.application.vhdl-weak-sources` passes with std_logic_1164 TextIO for std_ulogic and std_ulogic_vector (IEEE 1076-2008 16.7: READ, OREAD, HREAD, the BREAD/BWRITE aliases, WRITE, OWRITE, HWRITE). A read is one string-source `FileScan` with a nine-value format (`scan_vhdl_logic9` follows the package body: leading whitespace, the `_` rules, the digit tables and the truncation check, the failing character consumed, the target 'U' on failure, and the body's error message without GOOD); OWRITE and HWRITE build the image and then `vhdl_logic9_ostring`/`vhdl_logic9_hstring` (TO_OSTRING/TO_HSTRING). Test `fsim.application.vhdl-std-logic-textio` (interpreter, v4, v4 with `FSIM_KERNEL_VERIFY`, scheduler). Limits: a slice target with run-time bounds and a record-member target stay FSIM-ELAB-VHTEXTIO-004, as for the other radix reads.
    - **Test:** `inout_bus` (a 72-bit net). It covers whole and slice constants with L/H/W/-, a constant at a computed index, computed values, an SV slice across the 64-bit word boundary, an SV bit against weak VHDL values, and VHDL readers.
  - **Owner 2026-11-06 (#165):** the VHDL side must resolve in generated code too (not in `commit_writes`), and helper calls are to be avoided except where absolutely necessary (the `wide_concat` helper included). In progress with worker packages x1 (two-phase next-block resolution) and x2 (inline wide ops). `KOp::wide_concat` is now inline in every mode: `emit_wide_concat` assembles a fourth plane, the weak mask (narrow operands' shadow `b`, wide operands' mask chunk `b` words), when the body carries weak masks, so a weak-mode concatenation no longer calls `call_wide`. The other `call_wide` sites (weak `wide_part_insert` and the generic wide arithmetic) are #166.
  - **Wide arithmetic and logic inline (#166 part B, worker y6, 2026-11-07; built and gated on `ae4`, 2026-11-08).**
    - New `KOp::wide_alu` (family in `offset`: `WideFamily`) covers Binary (every operator but `vhdl_match_equal`: add, subtract, multiply, power, divide, modulus, remainder, compares, bitwise, logical, case/wildcard equality), Shift (logical, arithmetic, rotate; narrow or wide, signed or unsigned amount), UnaryNot, Reduction, ConditionalSelect (IEEE 1800-2023 11.4.11 merge), LogicalNot, LogicalBinary and ConvertToTwoState on chunked wide registers. Generated code loads the chunks into `iN` integers of the register's width (`emit_wide_alu` in `static_kernel_codegen.cpp`), computes the Logic4 planes and the 'U' and weak masks, and stores the chunks; division and power are inline loops. No `KOp::generic` or `call_wide` for these.
    - The bytecode tier (`execute_wide_alu`) runs the same instruction through the reference value functions, so `FSIM_KERNEL_VERIFY` (which compares every register, wide ones as values, with the reference evaluator) covers each new instruction.
    - Chunked storage now includes behavioral threads (`chunked` no longer excludes them; `sync_behavioral_registers` and the boundary operand reader read the chunks). Only polymorphic VHDL registers stay in `body.wide_registers`.
    - Tests: `fsim.application.systemverilog-wide-alu` and `fsim.application.vhdl-wide-alu` (widths 65, 128, 200, 256; interpreter, v4, v4 with `FSIM_KERNEL_VERIFY`; oracles written bit by bit).
    - Not yet done in this part (Extract/Insert/DynamicInsert since done by z5, below): wide Concatenate outside the `wide_concat` constraints, wide family/proxy reads and writes, VHDL dynamic part slices, and the `wide_host_read` / `wide_logic9_slot` / `wide_constant` / `wide_storage` / `wide_slot` rejects.
  - **Wide fields and narrow shapes inline (#166, worker z5, 2026-11-07; built and gated on `ae4`, 2026-11-08).**
    - `WideFamily::extract`, `insert` and `dynamic_insert` on `KOp::wide_alu`: Extract between wide registers, Insert into a wide target (narrow or wide source, constant offset) and DynamicInsert on a wide target (narrow or wide source; an unknown or out-of-range index or a field past the target leaves the target, strict is error reason 9; IEEE 1800-2023 11.5.1). Generated code works on `iN` integers per plane (`emit_wide_extract`, `emit_wide_insert`, `emit_wide_dynamic_insert`); the bytecode tier (`execute_wide_alu`, which now returns the strict error message) uses `extract_bits`/`insert_bits`. Wide `Extract`/`Insert`/`DynamicInsert` no longer lower to `KOp::generic`.
    - Narrow `dynamic_extract` and `dynamic_part_select` (sub 0) have no `fsim_sk_evaluate_*` slow path: an invalid index reads X (non-strict), is `fsim_sk_fail` reason 3/4 (strict), and a partial part-select is read bit by bit in an inline slow block. `load_slot9` in a design without weak sources decodes all nine codes inline (`store_nine`).
    - Re-inventory at this commit: `fsim_sk_binary`, narrow shift (signed amount, `arithmetic_left`, rotate), `integer_unary`/`integer_binary` (the profile's 32 and 64 bit INTEGER; other widths are the reference's error) and the weak-mode wide sites of group 1 were already inline. Remaining `call_wide`: the queue-full slow blocks of `emit_wide_net_store` and `emit_wide_slot_store`. Remaining helpers on value paths: wide `vhdl_match_equal`, polymorphic-width registers, wide family/proxy reads and writes, projected writes and VHDL dynamic part slices (listed in the z5 report).
    - Tests: `fsim.application.systemverilog-wide-fields` (widths 65, 128, 129, 200 and packed arrays of 16 bit elements of 80, 144, 208, 272 bits) and `fsim.application.vhdl-wide-fields` (65, 128, 129, 200; all nine std_logic values); both under `FSIM_KERNEL_VERIFY`.
  - **Wide matching equality, wide part selects, element part writes (#166, worker aa2, 2026-11-07; built and gated on `ae4`, 2026-11-08).**
    - `WideFamily::binary` now covers `vhdl_match_equal` (IEEE 1076-2019 9.2.3): `emit_wide_binary` computes the mismatch, 'U' and X facts over whole planes as `vhdl_match_parts` does per word, and a narrow result with a 'U' (a pair with 'U' and no deciding mismatch) goes to the result's shadow ('U' tracking: the analysis makes the destination of a wide `vhdl_match_equal` a tracked register, `unknown_after` stores `last_unknown_` for `wide_alu`, and the bytecode tier `execute_wide_alu` writes the shadow). Test `fsim.application.vhdl-wide-match` (65 to 256 elements, all nine values, oracle plus six hand-derived results; no `generic:Binary` in the kernel's report).
    - New `WideFamily::dynamic_part_select`: `DynamicPartSelect` with a result of more than 64 bits from a wide chunked register (`emit_wide_dynamic_part_select`, integers of the larger width; the in-range interval of result bits is one field of the source, shifted into place, the rest X, 0 for two-state, an unknown base selects nothing; the case where the source bits run against the result bits uses the bit-reversed source). The bytecode tier calls `dynamic_part_select_value`. Test `fsim.application.inline-ops-part-select-wide` (no `generic:DynamicPartSelect`).
    - `KOp::mem_write` with a dynamic part (`mem[i][8*lane +: 8] = ...`, blocking and nonblocking) of an element of up to 64 bits is inline (`emit_mem_write_part`: in-place field store for storages 1 to 3, a queue entry of the field for the nonblocking write; an unknown base writes nothing inline; an index outside the array and a field the element does not hold take the reference path, as the whole-element write does). `imm_a` carries the element width. Test `fsim.application.inline-ops-mem-part`.
  - **Dynamic writes to resolved slots, Logic9 value written to a four-state slot (#166, worker ac3, 2026-11-07; built and gated on `ae4`, 2026-11-08).**
    - `store_slot_dynamic` and `store_slot_part` on a resolved slot (SystemVerilog procedural dynamic-index and indexed part-select write to a variable port whose net a VHDL process also drives; IEEE 1800-2023 11.5.1) are inline: compile sets `sub` 2, `offset` the slot width and `imm_b` the source count and the member's source (as `net_store`); generated code (`emit_store_net_dynamic`) puts the field's codes into the member's source at the run-time offset (`net_field_counted`: a field of a run-time width), resolves the words it touches over every source, mirrors the write into a pending next block and notifies the bits that changed. A nonblocking write queues the field as the Logic4 form does. Test `fsim.application.inline-ops-net-dynamic-write` (mixed; hand-derived).
    - Root cause of the mixed `concat_logic9` mismatch (`{i[7:0], 1'b1}` read as `01zx01zxx`): a SystemVerilog member with nine-valued registers is not compiled (`tier:not_compiled:register_kinds`) and runs on the operation tier, whose `StaticKernel::write_slot_value` stored the planes of a Logic9 `PackedLogic4` (code planes) into a four-state slot unchanged. It now collapses a Logic9 value written to an unresolved two-plane (four-state) slot (`collapse_to_logic4`: 'U', 'W', '-' read as x, 'L' as 0, 'H' as 1; IEEE 1800-2023 6.6 and 28). Test `fsim.application.inline-ops-concat-logic9-narrow`.
    - Still open from the list: polymorphic VHDL registers by callee specialisation, wide family/proxy reads and writes, projected wide writes, VHDL dynamic part slices, wide container elements, the remaining rejected operand shapes, and compiling SystemVerilog members with nine-valued registers (`register_kinds`).
- **SDF per-source INTERCONNECT delays (#149, IEEE 1364-2005 16.2.4; owner: dual write).**
  - `split_sdf_net_delays` groups the drivers of an annotated load's net by the source port each stands for. A group is either the processes of the port's instance that write the net (nearest instance first), or a parent's `port_result_`/`port_actual_` connection process that drives the net from that port's formal. The drivers no INTERCONNECT names form one more group, which takes the PORT delay.
  - When every group has the same delays, one copy of the net is delayed as a whole (as before).
  - Otherwise each driver keeps writing the net and also writes a copy of its group's contribution. The new helper `insert_after` adds an operation after a position and moves every instruction index: jumps, calls, branches, fork branches, disable sites and intervals, wait timeout origins and static trigger regions.
  - The load's copy is then driven from each group copy with the group's delays and drive strength. It keeps the net's implicit driver and charge, so it resolves the groups as the net resolves its drivers.
  - A writer that uses an operation the dual write does not cover warns FSIM-SDF-SESSION-004. (Closed 2026-11-06, `fsim.sdf-vital.net-*`: groups also split by drive strength, so each driver's strength reaches the load; a writer may read, wait on or be sensitive to the net; a load that drives its own port gets a zero-delay group of its own, with every operation on the port renamed to the copy: `$monitor`, `%v`, force/release, waits, VITAL checks, and processes with remapped signals; a source's drivers are found across port connection processes by cloning them per group; an INTERCONNECT whose source is not on the net is a PORT-like delay with FSIM-SDF-SESSION-005; a member whose interconnect delay targets a signal the kernel does not own (a copy with a strength driver, or one a host member touches such as a `%v` reader's) stays on the host (`net_delay_unowned`, ownership fixpoint); switches stay undelayed with a specific FSIM-SDF-SESSION-004, since 1364-2005 16.2.4 gives no delay across them.)
  - **Fix found on the way:** source keys now name the port only. A select is a bit of the same driver.
  - **Foreign writes of a group-mode net (owner 2026-11-07, worker x13).** The shadows carry only the sources' writes, so a deposit/force/release of the net from outside never reached a group-mode load copy (a regression against the undelayed shapes). Now a foreign write is "a change no source made" (1076.4-2000 6.4.1): `Interpreter::foreign_net_delay_before/after` (`simir_foreign_net_delay.cpp`) hook `deposit_signal`, `deposit_kernel_signal`, `force_signal`, `release_signal` and the slice forms (the one layer VPI, VHPI, ACC, TF, Tcl and the API all pass through, for both engines) and write each copy after the minimum over its groups of the per-bit transition delay (deposit, force, release of the copy through the same entry points; zero minimum in the same step; later write ends pending ones from its time on, per bit; no pulse limits). The map net -> copies is declared at simulation start (`Simulation::Impl::register_foreign_net_delays`) from the copy drivers' processes (`.$mipd_driver`, the table of their write, the net they read versus the record's net); the minimum reads `net_delay_overrides`, so reannotation retimes it. No cost without group-mode loads (one empty map test). Test `fsim.foreign.vpi-net-foreign.{v4,interpreter}`. Lead follow-ups: (1) a design `force`/`release` statement on the net (`Impl::force_slice_from_process`/`release_slice_from_process`, SystemVerilog branch) reaches the copies the same way through two `Impl` hooks installed with the first load (`net_delay_force_before/after`, empty otherwise); test `fsim.sdf-vital.net-hdl-force`; (2) a release of a net the v4 kernel owns read the net's stored value (the deposited or forced one) as its value after the release, since the slot re-resolves only when its drivers run again; the release now reruns the drivers and settles the copies' delays in the Inactive region (`foreign_net_delay_settle`); the net R of `foreign_vpi_net_foreign` (deposit 0, force 1, release: 1->z, 2 ns, where the stale value gives 3 ns or none) covers it; (3) a force statement forces its net again as it re-evaluates in the same step: a write of the value a bit is already on its way to lands at the pending write's time and replaces it (it took no delay before). **#171 (owner 2026-11-07: fix before the gate):** found by net R, in both engines and already in b08d0256, SDF or not: a released net returned to a value deposited before the force, not to its drivers' value (IEEE 1800-2023 10.6.2: "the net shall immediately be assigned the value determined by the drivers of the net"). `Impl::release_slice` now gives the released bits of a SystemVerilog net (sv_wire, wand, wor, user nettype) with drivers their drivers' resolved value; on v4, `StaticKernel::rerun_writers` (called for a released kernel-owned net) also resolves a resolved slot over its sources' planes again, which a foreign deposit leaves alone, whatever member kind wrote them (the delayed copy's net-delay members are not combinational). Not covered: a net upstream of the load's net, procedural assign/deassign, VHPI created-driver writes.
  - **Slow ctest checks (owner 2026-11-07).** `fsim.ctest-command-uniqueness` (270 s) and `fsim.gate-migration-negative-probes` (264 s, whose last probe reruns the same check) spent their time in `string(JSON GET)`, which parses the whole 1.7 MB `--show-only=json-v1` document on every call (~9 ms, ~15,000 calls). `CheckCTestCommandUniqueness.cmake` now takes each test object out of the document once and reads its name, command and fixtures from it: 14.6 s and 32 s alone; a duplicated command and a missing fixture are still rejected.
  - **Test:** `fsim.foreign.vpi-sdf-delays` gains u6/u7 → u8. Two tri-state sources reach one load with 2 ns and 7 ns delays, so u8 sees 0 at 23, z at 33, 1 at 38 and 0 at 48. The test passes on v4 and the interpreter, and the targeted `sdf|mipd` set passes 72/72.
  - **Lazy MIPD (x11, owner 2026-11-06), partly done, not built:** a foreign port delay put on an unsplit input port asks for a split at the next safe point (`Simulation::request_net_delay_split`, plan `plan_sdf_net_delay_graft` through `split_sdf_net_delays`, commit `Simulation::Impl::commit_net_delay_splits`). No cost for runs that never put a port delay. Port bits split by select; a live SDF reannotation grafts the loads it newly delays. `Interpreter::graft_net_delay` routes to `StaticKernel::replan_at_safe_point(ReplanRequest)` (kinds `graft_net_delay`, `recompile_all`), which is declared and refuses every request: the kernel append (slot, compiled drivers, rebound reads, levels/partitions) and the evaluator's post-start growth are not written, so the put stays bookkeeping and test `fsim.foreign.vpi-mipd-split` fails.
  - **Owner 2026-11-06:** twelve transition delays and pulse limits go in the v4 kernel, not the host module-path code (worker x3). VPI reads of the load, top-level port loads and lazy MIPD are with worker x4.
  - **NETDELAY and live reannotation of net delays (worker x9).** `NETDELAY` (OVI SDF 1.0/2.0/2.1, IEEE 4.0; SDF 3.0 rejects it) is a PORT-kind record per load (`net_delay_records` in `application_sdf_session.cpp`): an input/inout port is a record of its own, a net gives one per input/inout port that shares its signal (ports from `design_ir` + SystemVerilog HIR via the new `SdfPortSource` argument of `plan_sdf_session_inputs`), an output port is `FSIM-SDF-INTERCONNECT-002`. Record identity is the target identity plus the load path; an `INCREMENT` adds to the earlier record of the load. Live reannotation: `Simulation::commit_sdf_reannotation(application, &planned->design)` compares the running design with the planned one (`sdf_net_delay_retiming`: same `$mipd` signals and driver processes, same tables-or-none) and, when they split the same loads, takes the planned design and gives each copy driver its new table through `Interpreter::set_net_delay_table` (pending changes keep their time). A load that would need a new or removed split keeps the running split (no processes can be added to a running simulation; the lazy-MIPD worker owns that). Test: `run_sdf_net_delay_workspace_commands_test` in `tests/app/tcl_workspace_commands_test.cpp` (NETDELAY on a net with two loads and on an input port, live reannotation at 11 ns, output-port rejection).
  - **SDF backannotation of VITAL models (worker x10, IEEE 1076.4-2000 5.1, 5.2).** `fsim elaborate --sdf` now annotates the timing generics of the VHDL cells an SDF file names (`application_sdf_vital_generics.cpp`). The SDF side reuses the parser, the SDF IR, the scope binding and `resolve_sdf_cells`, and `select_sdf_timing_check_value`; it builds the generic names of the VITAL SDF map (`tpd_`, `tipd_`, `tdevice_`, the timing-check generics, condition and edge suffixes) and femtosecond delay lists, and the build elaborates a second time with `elaboration::TimingGenericAnnotation` entries on the roots. `HierarchyBuilder::apply_compiled_vhdl_timing_annotations` replaces the generic's actual of the instance's entity (scalar `VitalDelayType`, `01`, `01Z`, `01ZX`; Table 1, Table 7 for the X transitions; ABSOLUTE/INCREMENT against the default or mapped value), so the lowered processes and both engines start from the annotated state. The generics are elaboration constants, so `simulate --sdf`, Tcl and the C/C++ sessions reject VHDL cells (`FSIM-SDF-VITAL-008`) rather than fake a reannotation. The session strips the VHDL targets from its resolved cells (`remove_sdf_vital_targets`). Instance resolution now splits generate labels into path elements and accepts `label[a:b]`. A VITAL concurrent `VitalWireDelay` now wakes on its input (`record_implicit_signal_dependency`). Not covered: vector delay generics, multi-source `INTERCONNECT` (5.2.7.1.5), `RETAIN`; see docs/sdf.md. Tests: `fsim.sdf-vital.*` (traces derived by hand in the headers of `tests/fixtures/sdf/vital_annotation/tb_*.vhd`, both engines), `examples/sdf_vital_mixed` now a working VITAL cell.
  - **Full VITAL SDF map (#169, closed 2026-11-06).** The x10 follow-ups close the items above: vector delay generics (row-dominant mapping, 5.2.7.3.3), `RETAIN` (Table 2), the scalar multiple source mode (5.2.7.1.5, 6.4.1: per-source shadow signals by dual write, `VitalDelay::wire_sources`, minimum over the sources with an event), aggregate generic actuals, VITAL cells under a SystemVerilog parent, and an INTERCONNECT from a SystemVerilog cell into a VHDL port (the session now finds the load's language by the instance that owns the port, so the net is not delayed a second time). Worker x12 adds the multiple source mode for vector `tipd_` generics: the per-element `VitalWireDelay(a_ipd(i), a(i), tipd_a(i))` of a wire delay generate is lowered (`VitalDelay::output_offset`, `input_offset`, `wire_index`; the process waits on its element only), `VitalWireLocations` holds one row set per element, each source instance and the unnamed drivers get one bus-wide shadow, and an element's call selects among its sources (event in the delta and a change of its bit). Test `fsim.sdf-vital.multisource-vector` (both engines). 1076.4 declares `VitalWireDelay` for scalar signals only, so there is no whole-vector form to lower. FSIM-SDF-VITAL-013 remains for a driver the dual write cannot cover, a source that drives nothing, two ports of one instance reaching one element, and an element in the mode with no wire delay call.
- **Test:** `fsim.application.vhdl-port-time0-from-systemverilog` gains `inout_net` (inout/out defaults, the pull-up, H/L/W/-/U/X/Z) and `inout_vhdl_parent` (an SV inout on a VHDL std_logic bus). The mixed cases now read the ports between time steps (`stable_leaf` reports its S'STABLE/S'QUIET wakes only after time 0, and `svleaf` samples at 0.5 ns), so no expected file depends on the order within a step. The interpreter, the v4 kernel and the scheduler agree on every case.
- **cocotb** (candidate archive `p152a`): 0 losses against `fc9b` in all four configurations (2.1/master × Verilog/VHDL, the mixed-language suites included): 708, 646, 735 and 666 passed. Full ctest 1253/1253. Gated with the 11-07 entry above.
- **Open:** a SystemVerilog declaration initializer (`logic p = 0`) makes `p'QUIET` FALSE for one delta at time 0, a transaction from its startup write. It is TRUE at the end of the step. Under 1800-2023 6.8 the initializer is not an assignment, so this is an open point.

### 2026-11-05: Foreign-interface closure waves 5–10 (this commit, sweeps `fc9bg`, `fc9bga`)

Plan: `~/.claude/plans/playful-kindling-teacup.md`, the work after Phase B. Conformance inventory: `docs/foreign-interface-conformance.md`. Worker packages w31–w69 ran in hand-made worktrees; the lead merged, built and tested them.

**Wave 5:**

- **VHPI processes and drivers (#140).**
  - `vhpi_create` makes any number of processes in a foreign architecture instance (IEEE 1076-2019 23.6). The first process uses the instance's placeholder process. Every later process, and every driver created with no process, gets a run-time driver owner: `Interpreter::add_foreign_driver_owner`, appended like a fork child; it never runs.
  - A created driver is a source of its signal from its creation (14.7.2): `Interpreter::add_host_driver` inserts its DriverTable record at the driver's initial value.
  - Test `vhpi-foreign-arch`: signal `r` has three created drivers (two processes and one with no process), and the resolved values at 1, 11, 14, 21 and 24 ns are checked.
- **Unfolded static calls (#141).**
  - `vhdl::Expression::unfolded_call` keeps the call that normalization folds, so the VHPI static model still reads a `funcCall` (19.8) while simulation uses the literal. VHDL HIR schema 10→11.
  - The linker's id walkers (`project`, `relocate`, `ids_in_range`, `retain_provenance` in `compiled_design_linker.cpp`) now go through `shared_ptr`. Before, they skipped it, which left stale ids: a wrong formal, and FSIM-ART-0013 on `vhpi-relations`.
- **DPI (#142, step 1):** lazy per-operation DPI site binding (`DpiSiteHooks`); no identity parsing per call.
- **Run-state image (#128, step 1):** the `RunStateImage` container (`FSIMRSI1`: sections with xxh64, full and incremental images) and a `kernel.values` section; reset and save/restart are not claimed yet.
- **Interactive mode (#129, part 1):**
  - `vpiSetInteractiveScope`, `cbInteractiveScopeChange`, `reason_scope` and `acc_set_interactive_scope`.
  - The debugger prompt fires enter/exit interactive.
  - Owner 2026-11-05: a batch `$stop` fires no interactive callback. The debugger session cannot load foreign libraries yet, so that part remains.
- **Path table (#139):** `hierarchy_path_codec::Limits` raised to 16M paths, 896 MiB of path bytes and a 1 GiB payload.
  - rs_param_tb Verilog (`--lang systemverilog`) now elaborates in 35.4 s with a 4.3 GB peak; `fc8c` fails with FSIM-ART-0014 after 17.5 s.
  - v4 simulate: 336 PASS / 0 FAIL (25.7 s, 5.6 GB).
  - The elaboration time after the path table is a perf follow-up: a quarter of the samples are kernel page-fault time.
- **Targeted checks:** ctest -R foreign/VPI/VHPI/DPI/artifact/VHDL: 1029/1029. caserun on the 107 foreign-interface corpus cases against `fc8bg`: 107/107.

**Waves 6–10:**
- **VHPI created drivers (#140, w39, w40, w48):** a created driver can take part in a user-defined resolution function, including composite and segmented resolvers, with no fixed limit; `vhpi_create` also works in the simulation phase, and the signal is resolved again.
- **Interactive mode (#129, w37):** the debugger session loads VPI, VHPI and PLI libraries through the same `ForeignLibraries` holder as a batch run. It adopts the scope set by `vpiSetInteractiveScope` and fires the interactive callbacks from its prompt (test `vpi-interactive-debug`).
- **DPI in the kernel (#142, w38, w69):** each call site has a dense slot in the kernel image with native argument marshalling. String actuals of dynamic arrays and queues are supported. Kernel image `fsim-static-kernel-image-v4`.
- **VPI model (w41, w45, w50, w58, w60–w62, w65, w66):**
  - Package typedefs and `pkg::` full names; parameters of real, struct and union typedef type (a struct parameter is a constant `vpiStructVar` with members, owner decision).
  - Real typedef ports and variables; named blocks in unlabelled and generate scopes; the generate `else` branch.
  - Interconnect nets and arrays, `nettype` nets and typespecs, the `NetDeclAssign` object. An interconnect net's typespec is that of the nets it connects (37.24).
  - Instance-array `vpiListOp` connections, strings in arrays and class properties, virtual interface arrays, `cbStmt` on hierarchical task calls.
  - `vpiAutomatics` lists automatic-lifetime variables only (37.43), with values for strings and containers and `vpi_put_value`.
  - A callable lowered more than once into one process reports the locals of the lowering that runs: frame points carry the lowering identity.
  - Threads (37.44): the interpreter reports `cbStartOfThread`/`cbEndOfThread`/`cbEnterThread` for SystemVerilog procedures and fork branches as the kernel does, so `vpi-frames-threads` runs on both engines. A VHDL process is not a thread.
  - Assertions (w67): immediate assume and cover, deferred and final assertions (`vpiIsDeferred`, `vpiIsFinal`), `vpiForeachStmt` with `vpiLoopVars`, DPI task/function objects.
- **VHPI model (w42, w51, w59, w68):**
  - Implicit signals (`vhpiSigAttrs`): `S'STABLE(T)` and `S'QUIET(T)` are value signals computed by a resolver program, with and without `T`. A user-declared `GUARD` drives guarded assignments; implicit signals have drivers and loads.
  - `S'STABLE`/`S'QUIET` are exact when the prefix is driven from SystemVerilog: an SV-origin stamp in the current delta re-runs the resolver in the next delta, so the attribute returns to TRUE one delta after the change (test `vhpi-stable-mixed`).
  - Connectivity: signal parameters as basic signals (19.12.2.2), `vhpiCompConfigK` and `vhpiConfigSpecs`. Connectivity is not claimed yet.
- **PLI 1.0 (w43, w52, w69):** the `acc` assign lane; `signal_is_assigned` separate from forced; `reason_paramdrc` per driver (Table 88: a driver object is announced only when its value changes); `acc_handle_datapath`; MIPD and `accMapToMipd`.
- **Kernel-owned foreign force and assign (w47):** `vpi_put_value` force/release and PLI assign on kernel-owned variables run natively; a release re-runs the net's writers (test `pli-acc-force`).
- **SDF net delays (w57, w64 part 1):** INTERCONNECT, PORT and MIPD delays are simulated through a delayed copy of each load; annotation order follows IEEE 1364-2005 16.3 for a uniform source. A load that cannot be split is FSIM-SDF-SESSION-004. The rest (per-source copies, twelve transitions, select loads, VPI reads of the copy, lazy MIPD, PATHPULSE, reannotation) is the next gate (#149).
- **Drivers and loads follow 37.21 strictly** (owner 2026-11-05, after the first gate run): `vpiDriver` and `vpiLoad` list continuous assignments, forces, procedural continuous assigns (`vpiAssignStmt`) and ports, and no blocking or nonblocking assignment; `vpiUse` still lists them. `reason_paramdrc` follows, so a reg written only procedurally has no driver change (IEEE 1364-2001 26.6.7 detail 7). The first gate run on `fc9` lost ivtest `vpi_br_gh141` to extra `reason_paramdrc` calls from wave 10's per-driver watch on such assignments.
- **Workspace (w54):** an object compiled from outdated sources is skipped at compile with FSIM-WS-003.
- **Formats:** runtime state schema 102, SV HIR schema 16, VHDL HIR schema 11, kernel image v4. Diagnostic catalog 2987.

**Moved out of this gate (owner 2026-11-05):**
- Mixed SV→VHDL ports at time 0 keep the existing behaviour: the port is one signal with the SV initial value, so only `'QUIET` toggles at 0. xsim starts the VHDL side at 'U' and gives it an event at 0; a same-pass separate VHDL view is the next project (#152).
- Save/restart/reset (#128) and the remaining wave-10 partial rows (#150: VPI expression and function-call evaluation, property and sequence trees, constraint leaves, event automatics, deferred-assertion actions with `$display`, and others) are the follow-up project. 64-bit VHDL `INTEGER` (#133) stays separate.

**Gate (archive `fc9b`):**
- The first run on `fc9` had one loss in both sweeps and the census, ivtest `vpi_br_gh141` (see the drivers and loads item); everything else matched. `fc9b` adds the fix.
- ct4: 1252/1252 in normal, strict, verify and mt4.
- Sweeps `fc9bg` and `fc9bga`: 0 losses against `fc8bg` and `fc8bga`.
- **cocotb against `fc8b`:** 0 losses in all four configurations; 2.1 Verilog +1 is the leak test that failed once in `fc8b` (flaky, see the wave-4 gate).
- Census: 0 losses in both modes.
- vgate: identical (kept 5637 and 3358).
- `collapse_fuzz` seeds 1–200: 0 failures, every seed collapses (4183 kept).

| Suite | fc8bg passed / in scope | fc9bg passed / in scope | Excluded |
|---|---:|---:|---:|
| ivtest | 2635 / 2635 | 2635 / 2635 | 276 |
| nvc | 1257 / 1257 | 1257 / 1257 | 225 |
| sv-tests | 1495 / 1495 | 1495 / 1495 | 2 |
| verilator | 2070 / 2070 | 2070 / 2070 | 345 |
| vests | 3663 / 3663 | 3663 / 3663 | 2 |
| vhdl-compliance | 65 / 65 | 65 / 65 | 7 |
| cocotb 2.1 Verilog | 707 / 708 (flaky leak test) | 708 / 708 | 1 |
| cocotb 2.1 VHDL | 646 / 646 | 646 / 646 | 1 |
| cocotb master Verilog | 735 / 735 | 735 / 735 | 1 |
| cocotb master VHDL | 666 / 666 | 666 / 666 | 1 |

**Foreign-run cost** (original_throughput, interleaved, median of 5, CPU 9): no library 1.25 s, idle library 1.55 s (1.24×), clock watch 1.83 s (1.46×). `fc8b` measured 1.23× and 1.44× in the same run. Both A-G7 targets hold; the idle margin stays thin.

**D6 campaign `fc9b-g5`** (`perf.sh`, 3 samples, CPU 9, ASLR off, xsim in the same session): geomean e2e 3.66× (`fc8b-g5b` 3.80×), minimum simulate 3.55× (mixed_codec; `fc8b-g5b` 3.60×). Both floors hold.
- fsim's own medians are within 4% of `fc8b-g5b` on every case (original_codec e2e 10.76 s against 10.62 s, simulate 1.93 s against 1.88 s). Most of the drop in the ratios is xsim, which ran 1–11% faster in this session.
- `compact.sh` failed (sudo asked for a password), but the run is valid: `compact_stall` did not change across the campaign, and the host had 511 free order-10 blocks before it.

| Case | fsim e2e | xsim e2e | e2e × | fsim sim | xsim sim | sim × |
|---|---:|---:|---:|---:|---:|---:|
| original_codec | 10.764 | 28.618 | 2.66 | 1.931 | 7.348 | 3.81 |
| original_throughput | 4.941 | 15.977 | 3.23 | 1.279 | 7.447 | 5.83 |
| mixed_codec | 9.030 | 24.628 | 2.73 | 1.830 | 6.495 | 3.55 |
| mixed_throughput | 4.364 | 12.636 | 2.90 | 1.429 | 5.942 | 4.16 |
| codex_reference_mode0_frames1 | 2.167 | 9.328 | 4.30 | 0.125 | 3.837 | 30.69 |
| codex_reference_mode0_frames2 | 2.057 | 9.276 | 4.51 | 0.125 | 3.786 | 30.26 |
| codex_reference_mode1_frames1 | 2.258 | 9.829 | 4.35 | 0.125 | 3.786 | 30.20 |
| codex_reference_mode1_frames2 | 2.255 | 9.830 | 4.36 | 0.125 | 3.787 | 30.40 |
| codex_throughput_default | 2.358 | 9.879 | 4.19 | 0.275 | 3.886 | 14.11 |
| codex_throughput_direct_syndrome | 2.157 | 8.775 | 4.07 | 0.276 | 3.886 | 14.09 |

### 2026-11-05: Foreign-interface closure wave 4, v3 DPI layer removed (`2b076ba4`, sweeps `fc8bg`, `fc8bga`)

Plan: `~/.claude/plans/playful-kindling-teacup.md`, the work after Phase B. Conformance inventory: `docs/foreign-interface-conformance.md`.

**What landed (archive `fc8b`):**
- **Worker packages w25–w30**, merged and fixed in the tree:
  - **DPI (w25, w26):**
    - String-array formals: sized `const char**` and open `svOpenArrayHandle` arrays of strings, as input, output and inout.
    - `$unit` exports and exports declared in generate blocks, each served in its own scope. A call in a scope that does not declare the export is an error naming that scope (35.5.3).
    - An export task can be the target of `disable` (35.9).
  - **VPI (w27, w28):**
    - Virtual interface variables (`vpiVirtualInterfaceVar`, `vpiInterfaceTypespec`, `vpiIsModPort`, `vpiActual`), and parameters of typedef type.
    - **Startup routines (IEEE 1800-2023 36.10.2):** only `vpi_register_systf` and `vpi_register_cb` for the end-of-compile, start/end-of-simulation, unresolved-systf, error and PLI-error reasons can be called, plus `vpi_chk_error`. `vpi_printf`/`vpi_vprintf` stay callable too (owner decision, an exception to 36.10.2), so the nine ivtest cases that print their setup still pass.
    - `vpi_get_cb_info` on a fired handle; `vpi_handle_by_multi_index`; `vpi_handle_by_name` with a scope no longer falls back to a global search; `vpi_handle(vpiUse, iterator)`.
  - **VHPI (w29):**
    - Registration (20.2.1) can use only the tool and argv handles. `vhpiRootInst` and the rest return NULL with a `vhpiError`.
    - Relations `vhpiCompDecl`, `vhpiSubpDecl`, `vhpiLeftExpr`/`vhpiRightExpr`, `vhpiLibraryDecl(s)`, `vhpiDrivenSigs`, `vhpiDesignUnits`; properties `vhpiCompNameP`, `vhpiOpNameP`, `vhpiLibLogicalNameP`/`vhpiLibPhysicalNameP`, `vhpiCompInstKindP`. `vhpiSimNet` is the signal itself.
  - **PLI 1.0 (w30):** `tf_strgetp` decimal for any width, `tf_sizep` (0 for a real argument, IEEE 1364-2001 25.50), `tf_nodeinfo` from host node facts, memory arguments, `reason_paramdrc` through the argument's drivers, and `read_attribute` parameters and specparams (23.10–23.12).
- **`--generic` overrides (task 119):** real, time, character, vector/array and enum generics, `STD_ULOGIC` included.
- **The v3 DPI layer is deleted** (owner approved): `src/runtime/dpi_*.cpp`, `include/fsim/runtime/dpi_{callback,marshalling,plugin,scope,task}.hpp` and their tests. `--sv-lib` has used the live foreign-call service since 7fa5f19d.
  - The tests that covered only the old layer are gone. The loader tests load the DPI types plug-in instead.
  - The contract and inventory checks were updated: the native producer policy (35 rows), the foreign ABI freeze (33 rows), the SV gap and literal-width inventories (24 rows), the SV 2023 inventory C01/C03 owners, and the ABI schema evidence.
- Runtime state schema 100.

**Gate:**
- Archive `fc8b`.
- ct4: 1229/1229 in normal, strict, verify and mt4.
- Sweeps `fc8bg` and `fc8bga`: 0 losses against `fc7g` and `fc7ga`. The only change is `ivtest/vpi_br_gh117`, now excluded: it registers `cbAfterDelay` from a startup routine (36.10.2; the owner kept it excluded). Its design never ends without that callback, so the excluded run stops at the 60 s timeout.
- **cocotb against `fc7`:** +0 −0 in three configurations. In 2.1 Verilog, `test_trigger_memory_leak.test_event_leak` failed once (diff 2109440 against the 2 MiB limit). The failure is not a regression:
  - Each leak test computes `trigger − 2·no_trigger + start`, so an RSS drop during the idle `Timer(100_000)` window counts twice.
  - In repeated runs, `fc7` and `fc8b` both sometimes see a 2 MiB drop in that window, and then fail whichever leak test it lands in (`fc7` `test_rising_edge_leak` 4116480, `fc8b` `test_event_leak` 2109440). Other runs of both pass all nine tests.
  - `MIMALLOC_PURGE_DELAY=-1` does not remove it. It is most likely Python's own memory release.
- Census: 0 losses in both modes.
- vgate: identical (kept 5637 and 3358).
- `collapse_fuzz` seeds 1–200: 0 failures, every seed collapses (4183 kept).

| Suite | fc7g passed / in scope | fc8bg passed / in scope | Excluded |
|---|---:|---:|---:|
| ivtest | 2636 / 2636 | 2635 / 2635 | 276 |
| nvc | 1257 / 1257 | 1257 / 1257 | 225 |
| sv-tests | 1495 / 1495 | 1495 / 1495 | 2 |
| verilator | 2070 / 2070 | 2070 / 2070 | 345 |
| vests | 3663 / 3663 | 3663 / 3663 | 2 |
| vhdl-compliance | 65 / 65 | 65 / 65 | 7 |
| cocotb 2.1 Verilog | 708 / 708 | 707 / 708 (flaky leak test) | 1 |
| cocotb 2.1 VHDL | 646 / 646 | 646 / 646 | 1 |
| cocotb master Verilog | 735 / 735 | 735 / 735 | 1 |
| cocotb master VHDL | 666 / 666 | 666 / 666 | 1 |

**Foreign-run cost** (original_throughput, interleaved, median of 5, CPU 9): no library 1.27 s, idle library 1.58 s (1.24×), clock watch 1.84 s (1.45×). In the same run, `fc7` measured 1.23× and 1.46×. Both A-G7 targets hold; the idle margin stays thin.

**D6 campaign `fc8b-g5b`** (`perf.sh`, 3 samples, CPU 9, ASLR off, xsim in the same session): geomean e2e 3.80× (`fc7-g5b` 3.78×), minimum simulate 3.60× (mixed_codec; `fc7-g5b` 3.62×). Both floors hold.
- The first campaign, `fc8b-g5`, measured 3.40× and 1.96×. Host memory was fragmented again: each original_codec simulate spent 1.75–2.69 s in system time (0.11 s in `fc7-g5b`), and compaction stalls rose by 18,200 during the run. User time stayed close to `fc7`.
- After caches were dropped and memory compacted, `fc8b-g5b` ran with no compaction stalls and 0.11–0.12 s of system time per original_codec simulate.
- The owner added `.local-artifacts/compact.sh` (run with `sudo -n`) so the host can be compacted before a timing run.

| Case | fsim e2e | xsim e2e | e2e × | fsim sim | xsim sim | sim × |
|---|---:|---:|---:|---:|---:|---:|
| original_codec | 10.616 | 29.121 | 2.74 | 1.883 | 7.500 | 3.98 |
| original_throughput | 4.998 | 16.532 | 3.31 | 1.281 | 7.601 | 5.93 |
| mixed_codec | 9.236 | 26.143 | 2.83 | 1.831 | 6.597 | 3.60 |
| mixed_throughput | 4.321 | 13.006 | 3.01 | 1.381 | 6.093 | 4.41 |
| codex_reference_mode0_frames1 | 2.165 | 9.488 | 4.38 | 0.127 | 3.838 | 30.16 |
| codex_reference_mode0_frames2 | 2.065 | 9.388 | 4.55 | 0.127 | 3.887 | 30.58 |
| codex_reference_mode1_frames1 | 2.266 | 10.292 | 4.54 | 0.126 | 3.840 | 30.41 |
| codex_reference_mode1_frames2 | 2.163 | 10.442 | 4.83 | 0.127 | 3.890 | 30.61 |
| codex_throughput_default | 2.467 | 11.147 | 4.52 | 0.278 | 4.242 | 15.24 |
| codex_throughput_direct_syndrome | 2.216 | 9.040 | 4.08 | 0.278 | 3.994 | 14.39 |

### 2026-11-04: Foreign-interface closure after Phase B (`7fa5f19d`, `5de6fd3d`, `4107ed29`, sweeps `fc7g`, `fc7ga`)

Plan: `~/.claude/plans/playful-kindling-teacup.md`, the work after Phase B. Conformance inventory: `docs/foreign-interface-conformance.md`.

**What landed:**
- **`7fa5f19d`: worker packages w1–w22**, merged and fixed in the tree:
  - **PLI 1.0 TF and ACC**, audited against IEEE 1364-2001:
    - parameter value-change flags and delayed puts;
    - a change made in the same process step is delivered inside `acc_vcl_delete` (23.97);
    - ACC delays and pulse limits, and the legacy TF inventory.
  - **DPI:**
    - aggregate arguments (structs, sized and open arrays);
    - export dispatch by scope (35.5.3; `svGetScopeFromName` names no package, H.9.3);
    - disable, time scope, and type checks (FSIM-SV-SEM-460..464).
  - **VPI:**
    - delays of primitives, paths and timing checks;
    - SDF delay terms, devices and intermodule paths;
    - module paths use the turn-off delays of Table 30-2.
  - **VHPI:** foreign architectures, dynamic elaboration frames, driver deposit taking effect immediately (22.5.4), statements, errors, values, and save/restart.
  - **v4:**
    - A value-change callback registered after a write of the running activation no longer sees that write.
    - Probe-only debug points are stripped from kernel members.
  - Runtime state schema 99.
- **`5de6fd3d`: fixes for the `fc1` sweep losses:**
  - `vhpi_get_time` counts the delta cycles at Tc. The cycle that advanced to Tc is not one of them (IEEE 1076-2019 23.18, 14.7.5.1).
  - The step of another instance's exports runs in that instance when the unit has only function exports (IEEE 1800-2023 35.5.3).
  - `ivtest/vpi_timescale` is out of scope: it calls `tf_getlongsimtime`, which IEEE 1364-2001 clause 25 does not define.
- **This commit (archive `fc7`):**
  - **VHPI registry and VHPIDIRECT:**
    - `simulate --vhpi-registry FILE` (key `simulate.vhpi_registry`) reads the tabular registry of IEEE 1076-2019 20.2.2, with every entry kind.
    - The standard direct binding `VHPIDIRECT library ...` (20.2.4.3) works for foreign architectures and subprograms.
  - **`vhpiLineOffsetP`:** analysis records declaration and statement columns. `vhpi_get` returns the number of characters before the object on its line, and `vhpiUndefined` where `vhpiLineNoP` is undefined.
  - **Strict DPI results (IEEE 1800-2023 35.5.5):**
    - A bit-vector or packed-aggregate function result is an error (SEM-463).
    - `--dpi-header` emits struct typedefs. Each typedef gets its own tag, even when two typedefs share a layout.
    - `verilator/t_dpi_result_type` is now excluded for this reason.
  - **Reference-stable SignalInfoTable:**
    - The table is chunked while the design is built and flattened when building ends.
    - This replaces the per-site copies that made `nvc/issue1240` hang in elaboration.
    - Heavy-set elaboration did not regress.
  - **Foreign-run cost:** the A-G7 targets are idle library ≤1.25× and clock watch ≤1.5×. The `fc3` gate check measured idle at 2.41×. Fixes:
    - `kernel_access.delay_slots` is set only when the design binds primitive delay slots. Previously every foreign run changed the plan key.
    - **Deferred generate scopes:** B6 published every generate block occurrence, which grew original_throughput from 12.6k to 142k VPI objects.
      - A scope that holds no published object is now created on first access, beneath its nearest published ancestor (`SystemVerilogVpiDeferredGenerateScope`).
      - Its processes, parameters, genvar and array object are created with it.
      - A published scope's parameters and genvar also wait for first access.
    - **VPI iteration order stays as before:**
      - Each recorded scope reserves its place and its parameters' places (`reserve_ordinals`). Children are kept sorted by place.
      - Every site that creates a generate scope uses the reserved place, including the two signal-publication sites.
      - Without this, `ivtest/vpi_genblk_unnamed` listed scopes in a different order.
    - The VPI object publication order computes each object's path and depth once.
    - **Result (archive `fc7`, original_throughput, interleaved, median of 5, CPU 9):**
      - Idle library: 1.53 s against 1.25 s with no library (1.22×).
      - Clock watch: 1.82 s (1.46×).
      - In the same run, `cb1` measured 1.24× and 1.46×.
      - The margin is thin. Host noise is about ±0.05 s per run, so any new object published up front breaks the idle target.
    - **Delayed gate netlist (41k gates, task 124):** idle library 1.16× (`cb1` 1.07×).

**Gate:**
- Archive `fc7`.
- ct4:
  - normal, strict and verify: 1210/1210.
  - mt4 (gate run): 1207/1210. `fsim.application.systemc_matrix_core` aborted building its multi-library SystemC project, and the two closure tests that depend on it were not run.
  - The test passed alone three times under the same settings, and the full mt4 pass re-run gave 1210/1210.
  - The cause is not known: the test printed nothing about the failed build. The test now prints the build's diagnostics, so a recurrence shows its cause.
- cocotb suite against `pb3`: +0 −0 in all four configurations.
- Sweeps `fc7g` and `fc7ga`: 0 losses against `pb3g` and `pb3ga`, apart from the two intended exclusions (`ivtest/vpi_timescale`, `verilator/t_dpi_result_type`).
- Census: 0 losses in both modes.
- vgate: identical (kept 5637 and 3358).
- `collapse_fuzz` seeds 1–200: 0 failures, every seed collapses (4183 kept).

| Suite | pb3g passed / in scope | fc7g passed / in scope | Excluded |
|---|---:|---:|---:|
| ivtest | 2637 / 2637 | 2636 / 2636 | 275 |
| nvc | 1257 / 1257 | 1257 / 1257 | 225 |
| sv-tests | 1495 / 1495 | 1495 / 1495 | 2 |
| verilator | 2071 / 2071 | 2070 / 2070 | 345 |
| vests | 3663 / 3663 | 3663 / 3663 | 2 |
| vhdl-compliance | 65 / 65 | 65 / 65 | 7 |
| cocotb 2.1 Verilog | 708 / 708 | 708 / 708 | 1 |
| cocotb 2.1 VHDL | 646 / 646 | 646 / 646 | 1 |
| cocotb master Verilog | 735 / 735 | 735 / 735 | 1 |
| cocotb master VHDL | 666 / 666 | 666 / 666 | 1 |

**D6 campaign `fc7-g5b`** (`perf.sh`, 3 samples, CPU 9, ASLR off, xsim in the same session): geomean e2e 3.78× (`pb3-g5` 3.78×), minimum simulate 3.62× (mixed_codec; `pb3-g5` 3.52×). Both floors hold.
- The first campaign, `fc7-g5`, measured 3.43× and 2.16× while host memory was fragmented: each simulate stalled in kernel compaction (about 1.8 s of system time on original_codec).
- Under those conditions `pb3` timed the same as `fc7` (3.7 s each).
- After the owner dropped caches and compacted memory, both archives ran original_codec simulate in about 1.95 s, and `fc7-g5b` was run.

| Case | fsim e2e | xsim e2e | e2e × | fsim sim | xsim sim | sim × |
|---|---:|---:|---:|---:|---:|---:|
| original_codec | 10.363 | 28.213 | 2.72 | 1.881 | 7.398 | 3.93 |
| original_throughput | 4.794 | 15.722 | 3.28 | 1.230 | 7.395 | 6.01 |
| mixed_codec | 8.782 | 24.217 | 2.76 | 1.781 | 6.442 | 3.62 |
| mixed_throughput | 4.267 | 12.437 | 2.91 | 1.378 | 5.991 | 4.35 |
| codex_reference_mode0_frames1 | 2.008 | 9.128 | 4.55 | 0.127 | 3.786 | 29.88 |
| codex_reference_mode0_frames2 | 2.012 | 9.182 | 4.56 | 0.126 | 3.786 | 30.10 |
| codex_reference_mode1_frames1 | 2.112 | 9.684 | 4.59 | 0.127 | 3.786 | 29.92 |
| codex_reference_mode1_frames2 | 2.112 | 9.731 | 4.61 | 0.125 | 3.786 | 30.19 |
| codex_throughput_default | 2.211 | 9.835 | 4.45 | 0.277 | 3.936 | 14.22 |
| codex_throughput_direct_syndrome | 2.016 | 8.630 | 4.28 | 0.276 | 3.886 | 14.07 |

**Open after this gate:** tasks 108 (remaining foreign model), 109, 119, 128–130, 133 and 139–142.

### 2026-11-04: cocotb integration, cocotb plan Phase B (B3–B8) (`38c37c6b`, sweeps `pb3g`, `pb3ga`)

Plan: `~/.claude/plans/playful-kindling-teacup.md`. User documentation: `docs/cocotb.md`.

**What landed:**
- **B3/B4:**
  - The `fsim cocotb makefile|pythonpath|libs` command.
  - `src/cocotb/Makefile.fsim`, which a cocotb Makefile includes and which also works as cocotb's `SIM=fsim` makefile.
  - The `fsim_cocotb` runner (`get_runner("fsim")`), installed to `share/fsim/cocotb/`.
  - cocotb's own GPI libraries for DSim (VPI) and NVC (VHPI), 2.1.x and master.
  - The product reports itself as `fsim`, with the fsim version.
- **B5:** `COCOTB_TRUST_INERTIAL_WRITES` defaults to 1 in both flows.
- **B6:** `scripts/cocotb_suite.py` runs cocotb's unmodified suite. It covers 2.1.x and master, each through VPI and through VHPI, and the mixed-language suites run inside those configurations, as in cocotb's CI. It compares results with a baseline, like the corpus sweeps. The single exclusion, with its LRM reason, is in `scripts/cocotb_exclusions.tsv`. `--suite GLOB` runs a subset, which is compared only on the suites it ran.
- **Fixes found by cocotb's suite:**
  - **Mixed SV/VHDL clocking:** a change made by SystemVerilog or through VPI wakes VHDL processes in the same Active region, as Vivado does (`docs/cross-language-semantics.md`).
  - **VHDL out or buffer formal on an SV actual:** the actual starts at the port default or `T'LEFT` (IEEE 1076-2019 6.5.2, 14.7.3.2).
  - **Deposits through a top-level input port:** a deposit into a container whose read-only alias bridges the port reaches the bridge signal, also when the kernel owns it (IEEE 1800-2023 38.34).
  - **VPI puts to variable ports** are accepted (38.34).
  - **String deposits** wake HDL waiters, through one change signal shared by every scope that writes or waits on the string (9.4.2, 38.34).
  - **Packed widths:** a packed width named in another compilation unit counts the whole flattened range.
  - **Fixed unpacked arrays in VPI:** an unpacked struct with an unpacked-array member, and an unpacked array of structs or unions, are published as `vpiRegArray`/`vpiNetArray` with their elements (37.17).
  - **VPI value-change callbacks** run in change order. Each change runs its object's callbacks as of its turn, so a callback registered on a later change's object sees that change (4.4.2, 38.36.1). This follows the owner's decision for sequential update order.
  - **VHPI value-change callbacks:** each changed signal's event runs the callbacks registered and enabled at its turn (1076-2019 14.7.3, 21.3.2.2).
  - **`$unit::name`** resolves by name (37.10).
  - **Retired callback status:** packed into 2 bits per id. cocotb's `test_trigger_memory_leak` had tripped on the old table's one-time growth.
- **Deposit into a variable that fused logic drives (owner decision 2026-11-04, kept native):**
  - A VPI or VHPI write to a slot that a partition member writes gates that member. Its mark calls `fsim_sk_member_due`, and the member is skipped unless an entry of its sensitivity changed since it last ran.
  - Loads forwarded from the member's stores read the arena again.
  - The partition's template is copied with the gate and compiled again at run time, as watched silent slots are, so the run stays compiled (IEEE 1800-2023 38.34, 9.2.2.2).
  - This closes cocotb's `test_assign_Logic` and `test_assign_Logic_4value`. New test `fsim.foreign.vpi-partition-deposit`.
  - Probe timing (4000 fused members, 100k steps): 63.3 s without the deposit and 62.3 s with it, so the gate costs nothing measurable.
- **Object-less VPI callbacks:**
  - cbAfterDelay, cbReadWrite, cbReadOnly and cbNextSimTime no longer run the observation barrier over every exposed signal. Since A-G7.3, handles read live state.
  - The probe, a VPI put plus a cbAfterDelay per step over a 4000-member chain for 30k steps, dropped from 19.5 s to 0.42 s.
  - Summed cocotb test time fell from 16.0 s to 11.8 s (2.1 Verilog) and from 15.0 s to 11.7 s (master Verilog). The VHPI runs are unchanged at about 3 s.
- **B7:** the ctest smoke tests `fsim.cocotb.{dff,counter,mixed}.{makefile,runner}` are registered when `FSIM_COCOTB_PYTHON` names a Python with cocotb.
- **B8:** `docs/cocotb.md`, plus cocotb sections in the user guide and feature-matrix rows.
- **Catalog:** FSIM-CLI-0004 (B3) makes the catalog 2980. The three closure audits now pin 2980.

**Gate fixes (first ct4, archive `pb`):** the first ct4 failed `fsim.runtime`, `fsim.application.resolution` and `fsim.native-path-io`.
- **Mixed rounds (v4):** VHDL work that the previous delta's update phase made ready ran one delta late when SystemVerilog work in the same activation woke other VHDL work.
  - Cause: `activate_mixed` committed the SV-woken VHDL writes as a separate update phase, then yielded.
  - Fix: when VHDL work is ready for the delta before the drain, the round runs it and commits both sets of writes in one update phase. What the SV-woken work wakes itself is held for the next delta.
  - The interpreter's delta placement was already right.
- **Stale expectations:** the S16 rule wakes generic (VHDL) observers in the SV Active round of the same delta, so the runtime tests now expect that. The mixed boundary loop takes three deltas per iteration instead of four, and `$strobe` lands on delta 13.
- **Native path I/O:** `fsim cocotb` finds its own path through `support::native_fs`.
- Archive `pb2` holds these fixes.

**Gate fix (sweep `pb2g`):** `nvc/issue433` was lost; it had been broken since `cb3`.
- B6 treated a call bound to no declaration as a call of a library function. A qualified expression (`NAME & string'(":U1")`, IEEE 1076-2019 9.3.5) is stored as such a call.
- The STRING actual was therefore elaborated as bits, and its expression was dropped. A child generic actual that names that generic (`NAME & "()"`) then read an empty string.
- Qualified expressions no longer count as calls. Archive `pb3` holds the fix.

**Gate:**
- Archive `pb3`.
- ct4: 1153/1153 in all four variants.
- Sweep `pb3g`: 0 losses against `ag7bg`.
- Sweep `pb3ga`: 0 losses against `ag7bga`.
- `ivtest/vpi_genblk_unnamed` now matches its gold output, so its output-dependent exclusion no longer applies.
- Census: 0 losses in both modes. The hosted `WaitOrder` process in `verilator_t_wait_order` (AOT) was already there in `ag7bga`.
- vgate: identical (kept 5637 and 3358).
- `collapse_fuzz` seeds 1–200: 0 failures, every seed collapses (4183 kept).

| Suite | ag7bg passed / in scope | pb3g passed / in scope | Excluded |
|---|---:|---:|---:|
| ivtest | 2636 / 2636 | 2637 / 2637 | 274 |
| nvc | 1257 / 1257 | 1257 / 1257 | 225 |
| sv-tests | 1495 / 1495 | 1495 / 1495 | 2 |
| verilator | 2071 / 2071 | 2071 / 2071 | 344 |
| vests | 3663 / 3663 | 3663 / 3663 | 2 |
| vhdl-compliance | 65 / 65 | 65 / 65 | 7 |
| cocotb 2.1 Verilog | 708 / 708 (`cb6`) | 708 / 708 | 1 |
| cocotb 2.1 VHDL | 646 / 646 | 646 / 646 | 1 |
| cocotb master Verilog | 735 / 735 | 735 / 735 | 1 |
| cocotb master VHDL | 666 / 666 | 666 / 666 | 1 |

**After the gate push (archive `pb3`):**
- cocotb's `adder` and `mixed_language` examples ran under cocotb 2.1 and master, each with a Verilog and a VHDL toplevel. Each combination ran through `include $(shell fsim cocotb makefile)` in place of `Makefile.sim` and through `get_runner("fsim")` (`test_dir` = `build_dir`). All 16 runs pass 2/2.
- **D6 campaign `pb3-g5`** (`tools/perf.sh`, 3 samples, CPU 9, ASLR off, xsim in the same session): geomean e2e 3.78× (`v4c69cq` 3.70×), minimum simulate 3.52× (mixed_codec). Both floors hold.
  - The report's `passed_timing: false` / `diagnostic_partial` is expected for a D6 campaign, as in every earlier one. `perf_campaign.py` sets `passed_timing` only from `llvm_o2` summaries, and `perf.sh` runs `v4_o2_aot`. `overall_qualified` also needs at least 7 samples. Its per-case checks pass: fsim's median is below xsim's and the noise check is clear in all 10 cases. The D6 floors come from the per-phase medians.
  - original_codec simulate is 1.83 s / 7.29 s (3.99×). `v4c69cq` measured 2.63 s (2.77×). The `v4c69cq` floor miss came from the host, as its paired checks suggested.

| Case | fsim e2e | xsim e2e | e2e × | fsim sim | xsim sim | sim × |
|---|---:|---:|---:|---:|---:|---:|
| original_codec | 10.106 | 26.990 | 2.67 | 1.829 | 7.290 | 3.99 |
| original_throughput | 4.636 | 15.309 | 3.30 | 1.176 | 7.291 | 6.20 |
| mixed_codec | 8.625 | 23.908 | 2.77 | 1.829 | 6.438 | 3.52 |
| mixed_throughput | 4.159 | 12.225 | 2.94 | 1.377 | 5.887 | 4.27 |
| codex_reference_mode0_frames1 | 2.004 | 9.020 | 4.50 | 0.125 | 3.733 | 29.85 |
| codex_reference_mode0_frames2 | 2.005 | 9.070 | 4.52 | 0.125 | 3.733 | 29.87 |
| codex_reference_mode1_frames1 | 2.055 | 9.573 | 4.66 | 0.125 | 3.734 | 29.94 |
| codex_reference_mode1_frames2 | 2.055 | 9.570 | 4.66 | 0.124 | 3.734 | 30.07 |
| codex_throughput_default | 2.206 | 9.672 | 4.38 | 0.275 | 3.834 | 13.94 |
| codex_throughput_direct_syndrome | 2.004 | 8.468 | 4.23 | 0.274 | 3.833 | 13.98 |

**Open after this gate:**
- A VHDL process that drives an SV wire starts at z, not at the port default (`initial_driver_value` is per signal).
- VPI string objects are added and then skipped per path. Deduplication works, so this is harmless.
- `vpiDirection` on an input string port returns -1.
- A STRING generic whose actual is a function call (`tag("T")`, `INTEGER'IMAGE(42)`) reads as an empty string in a child's generic actual (`NAME & "()"`). The region itself reads the value correctly. This predates this gate: `cb2` shows it too.
- `--generic` overrides for real, time, character, array and enum generics (task 119).

### 2026-11-03: Kernel-owned signals with a foreign library, cocotb plan A-G5 part 5, A-G7 and B2 (`707907c0`, `ba3f5e25`, `252525d5`, sweeps `ag7bg`, `ag7bga`)

Plan: `~/.claude/plans/playful-kindling-teacup.md`. Inventory rows are in `docs/foreign-interface-conformance.md`.

**What landed:**
- **A-G7 (`707907c0`):** a loaded VPI/VHPI library no longer changes the v4 kernel plan.
  - Signals stay kernel-owned and compiled. The access plan drops foreign, observed and observe_all.
  - No VPI value mirror: registry objects are live-bound and read the kernel slot or the scheduler store.
  - A value-change callback, a durable value reference or a VHPI transaction watch turns its slot into a kernel output at run time. Only watched objects are notified.
  - VPI writes go straight into the kernel slot.
  - Measured (user+sys s, no library / idle / clock watch): original_throughput 1.22 / 1.52 / 1.80, codex_throughput 0.28 / 0.27 / 0.30, mixed_throughput (VHPI) 1.41 / 1.48 / 1.76. Owner targets: idle ≤ 1.25×, watch ≤ 1.5×.
- **A-G5 part 5 (`707907c0`):**
  - `simulate --foreign-probes` (`simulate.foreign_probes`) for cbStmt, cbDisable, vhpiCbStmt, Start/EndOfSubpCall and Resume/Suspend.
  - VPI drivers/loads, clocking blocks, nettypes and task/function declarations.
  - VHPI drivers, loads, basic signals, vhpiCbSensitivity, `vhpi_create` collections, `vhpi_protected_call` and process variables.
- **Gate fixes (`ba3f5e25`):**
  - The kernel time warp also stops while the host's current time slot has pending activity (IEEE 1800-2023 4.4, 38.35).
  - A continuous assignment that wakes itself leaves its partition, so a zero-delay loop raises FSIM-RUN-DELTA-0001 (10.3.2, 4.4.2.2).
  - New tests `fsim.foreign.vpi-scheduled` and `fsim.foreign.vpi-error-partition`.
- **B2 (`252525d5`):**
  - `compile --timescale UNIT/PRECISION` and the `compile.timescale` keys (object format 11).
  - `elaborate --time-resolution`.
  - `--generic` documented in `--help`.
  - `vhpi_control(vhpiFinish)` ends the run as a finish (1076-2019 23.5).

**First attempt (archive `ag7`, frozen `707907c0`):** one loss, `ivtest/vpi_br_gh235`. A zero-delay `vpi_put_value` made before time 0 ran after the kernel had already warped to later time steps, and the case printed x. The warp fix in `ba3f5e25` closes it. The side-agent review also found the self-waking partition gap, and that fix is in the same commit. The gate was then rerun as `ag7b` (frozen `252525d5`).

**Gate:**
- ct4: 1139/1139 in all four variants.
- Sweep `ag7bg`: 0 losses against `ag5g`.
- Sweep `ag7bga`: 0 losses against `ag5ga`.
- Census: 0 losses in both modes.
- vgate: identical (kept 5637 and 3358).
- `collapse_fuzz` seeds 1–200: 0 failures, 4183 kept.

| Suite | ag5g passed / in scope | ag7bg passed / in scope | Excluded |
|---|---:|---:|---:|
| ivtest | 2636 / 2636 | 2636 / 2636 | 275 |
| nvc | 1257 / 1257 | 1257 / 1257 | 225 |
| sv-tests | 1495 / 1495 | 1495 / 1495 | 2 |
| verilator | 2071 / 2071 | 2071 / 2071 | 344 |
| vests | 3663 / 3663 | 3663 / 3663 | 2 |
| vhdl-compliance | 65 / 65 | 65 / 65 | 7 |

**Open after this gate:**
- original_throughput meets both targets with little margin: 1.25× idle and 1.48× watch, measured on a loaded host. The remaining idle cost is the eager VPI registry (about 55k objects); a lazy registry is the next lever.
- With `--time-resolution 1fs`, `%t` prints in fs rather than the design precision (existing `elaborate.time_resolution` behaviour).

### 2026-11-03: VPI/VHPI statement models, statement callbacks and the assertion API, cocotb plan A-G4 part 2 and A-G5 parts 1–4 (`b1623cba`, sweeps `ag5g`, `ag5ga`)

Plan: `~/.claude/plans/playful-kindling-teacup.md`. Inventory rows are in `docs/foreign-interface-conformance.md`.

**What landed (`b1623cba`):**
- **A-G4 part 2:**
  - VHPI `vhpiCbForce`, `vhpiCbRelease` and `vhpiCbTransaction` are delivered at the update safe point.
  - `cbUnresolvedSystf` runs at elaboration and at simulate (`fsim.foreign.vpi-unresolved`).
- **VPI static design access (IEEE 1800-2023 37.43–37.79):**
  - Processes, continuous assignments, statements and expressions are built from the HIR.
  - `cbForce`, `cbRelease`, `cbAssign` and `cbDeassign` carry the statement as their object (`fsim.foreign.vpi-statements`).
- **VHPI processes and statements (IEEE 1076-2019 19.4.2, 19.11):**
  - Process and statement classes, sequential statements, branches, waveforms and choices.
  - A for-generate with no signal of its own is now found from its processes. It was also missing from `vhpiInternalRegions`.
  - New test `fsim.foreign.vhpi-statements`.
- **VPI assertions (37.49–37.57, 39):**
  - Assertion objects, `vpiAssertion` iteration and lookup by label, `vpi_register_assertion_cb`, and the assertion system callbacks.
  - The `vpi_control` operations of 39.5, including lock, with per-assertion action control.
  - A `disable iff` publishes the disabled outcome (`fsim.foreign.vpi-assertions`).
  - Still open: attempt start times (`cbAssertionStart`, `attemptStartTime`, kill by attempt, `failExpr`) and stepping.
- **ct4 fix:** the SystemC private-directory sweep now claims an abandoned directory by renaming it before removing it. `fsim.systemc.incremental` had failed under full ctest load when two processes swept at once.

**Uncommitted when the gate ran, committed with this note:**
- `lrm_corpus.py compare` now reports excluded cases that newly crash or time out ("EXCLUDED CRASH/TIMEOUT", exit 1), and lists the ones that still do as information.
  - Excluded cases still run, but the sweep counted them only as skips. The A-G1 gate showed the risk: `vpi_value_change_cb1-4` crashed and the sweep reported nothing.
  - `run_case` keeps the status the case had before it was excluded (`excluded_status`). Older results fall back to the detail text.
  - The eight that crash or time out now are all on the test side: `vpi_myscope` and `vpi_nextsimtime_cb3`/`cb4` assert on a NULL handle that the LRM requires, `t_vpi_const_type` and `t_vpi_escape` dereference such a NULL, and `t_timing_timescale`, `t_tri_eqcase_input` and `t_virtual_interface_method` do not terminate.
- The VPI runtime test plug-in traps `SIGTERM` where `SIGUSR1` does not exist (Windows).

**Gate:**
- ct4: 1121/1121 in all four variants.
- Sweep `ag5g` (frozen `b1623cba`, archive `ag5`): 0 losses against `ag4g`, and no excluded case newly crashing.
- Sweep `ag5ga`: 0 losses against `ag4ga`. `ivtest/pow_reg_signed` passes again; it had timed out under load in `ag4ga`.
- Census: 0 losses in both modes.
- vgate: identical (kept 5637 and 3358).
- `collapse_fuzz` seeds 1–200: 0 failures, 4183 kept.

| Suite | ag4g passed / in scope | ag5g passed / in scope | Excluded |
|---|---:|---:|---:|
| ivtest | 2636 / 2636 | 2636 / 2636 | 275 |
| nvc | 1257 / 1257 | 1257 / 1257 | 225 |
| sv-tests | 1495 / 1495 | 1495 / 1495 | 2 |
| verilator | 2071 / 2071 | 2071 / 2071 | 344 |
| vests | 3663 / 3663 | 3663 / 3663 | 2 |
| vhdl-compliance | 65 / 65 | 65 / 65 | 7 |

**Next:**
- The owner decided on 2026-11-03 that the callbacks that need kernel probes are opt-in through `simulate --foreign-probes` (config key `simulate.foreign_probes`). They are `cbStmt`, `cbDisable`, the frame and thread callbacks, and VHPI `vhpiCbStmt`, `SubpCall`/`SubpReturn` and `Resume`/`Suspend`. Without the option, registering one returns NULL with an error that names it. The option builds the kernel with its debug points, as `--engine debug` does.
- Then: assertion attempt start times, immediate and deferred assertion objects, VHPI expression objects, `vhpi_create` and `vhpi_protected_call`, and A-G5 part 5 (classes, frames, threads, primitives, timing checks).

### 2026-11-03: VPI/VHPI cross-language visibility and callback reasons, cocotb plan gates A-G3 and A-G4 part 1 (`ba15706e`, sweeps `ag4g`, `ag4ga`)

Plan: `~/.claude/plans/playful-kindling-teacup.md`. Inventory rows are in `docs/foreign-interface-conformance.md`.

**What landed (`ba15706e`):**
- **A-G3 cross-language visibility:**
  - In a design with SystemVerilog, each VHDL instance is a VPI module scope without objects, carrying its entity's name, file and library. Paths through VHDL instances resolve.
  - The VHPI root falls back to the first root of any language, and SystemVerilog instances are regions.
  - New test `fsim.foreign.mixed-model`.
- **VPI region callbacks (38.36.2):**
  - `cbNBASynch` runs first in the SystemVerilog NBA region (4.4.3.3).
  - `cbAtEndOfSimTime` is Pre-Postponed (4.4.3.9).
  - A NULL time or `vpiSuppressTime` on a simulation time reason is an error and creates no callback. ivtest `vpi_nextsimtime_cb3`/`cb4` rely on the opposite and are excluded (275 ivtest exclusions).
- **VHPI cycle (14.7.5):**
  - `vhpiCbStartOfProcesses` and `vhpiCbStartOfPostponed`. From StartOfPostponed to the end of the time step, an update is an error.
  - `vhpiCbTimeOut`/`RepTimeOut` run after the cycle's signal updates.
  - `vhpiCbEndOfTimeStep` runs after the postponed processes.
  - A cycle whose updates wake no process ends at the update safe point.
- **Error callbacks:**
  - `cbError` runs on run-time errors, before end of simulation; there is a new `fsim.foreign.vpi-error` test.
  - Also added: `cbPLIError`, `vhpiCbPLIError` and `vhpiCbQuiescense`.
- **Signal callbacks:**
  - `cbSignal` and `vhpiCbSigInterrupt` (SIGINT) are delivered at safe points through a shared signal trap.
  - The run's SIGINT guard is installed before the foreign libraries load.
- **Fixes found by ct4:**
  - VPI instance profiles skip unitless and non-VHDL specializations; this was a SystemC crash.
  - The `vhdl_logic9` alias test uses the full path through the VHDL scope.

**Gate:**
- ct4: 1113/1113 in all four variants.
- Sweep `ag4g` (frozen `ba15706e`, archive `ag4`): 0 losses against `ag2p`, apart from the two excluded cases.
- Sweep `ag4ga`: 0 losses against `ag2pa` apart from the same two. `ivtest/pow_reg_signed` timed out while a full build ran alongside (it runs close to the 60 s limit); a rerun on the quiet host passes in 38.4 s.
- Census: 0 losses.
- vgate: identical (kept 5637 and 3358).
- `collapse_fuzz` seeds 1–200: 0 failures, 4183 kept.

| Suite | ag2p passed / in scope | ag4g passed / in scope | Excluded |
|---|---:|---:|---:|
| ivtest | 2638 / 2638 | 2636 / 2636 | 275 |
| nvc | 1257 / 1257 | 1257 / 1257 | 225 |
| sv-tests | 1495 / 1495 | 1495 / 1495 | 2 |
| verilator | 2071 / 2071 | 2071 / 2071 | 344 |
| vests | 3663 / 3663 | 3663 / 3663 | 2 |
| vhdl-compliance | 65 / 65 | 65 / 65 | 7 |

**Next:**
- In the live tree: VHPI `vhpiCbForce`, `vhpiCbRelease` and `vhpiCbTransaction`, and `cbUnresolvedSystf` (at elaboration and at simulate).
- The remaining A-G4 reasons have statement, process, thread, class or timing-check objects as their `obj`, so they move to A-G5 with those objects. The assertion API (39) moves there too, with the assertion objects.

### 2026-11-02: VPI/VHPI data object model part 2, cocotb plan gate A-G2 (`8962d2ad`, sweeps `ag2p`, `ag2pa`)

Plan: `~/.claude/plans/playful-kindling-teacup.md`. The gate closes the second half of the A-G2 data object model. Inventory rows are in `docs/foreign-interface-conformance.md`.

**What landed (`8962d2ad`):**
- **VPI typespecs (37.25):**
  - Elaboration records the typespec of each declaration that names a type, has several packed dimensions or is an array. The runtime state schema becomes 94.
  - Built-in typespecs come from the value category. Typedef names and `vpiTypedefAlias`, `vpiElemTypespec`, ranges, members, enum constants and `vpiBaseTypespec` are reported.
  - Partial: HIR binding folds dimensions over a named type into the use, so intermediate typedef names of such a chain are not kept.
- **VPI instances (37.10, 37.11):**
  - `vpiDefFile`, `vpiDefLineNo`, `vpiLibrary` and `vpiCell` are set at instance publication.
  - New properties: `vpiTop`, `vpiArrayMember`, `vpiDefNetType`, `vpiUnconnDrive`, `vpiDefDelayMode` and `vpiProtected`.
  - Instance arrays get `vpiRange`, `vpiLeftRange` and `vpiRightRange` from their elements' indexes.
- **VPI parameters and generates (37.28, 37.85, 27.6):**
  - `vpiLocalParam`.
  - The frontend records generate blocks named by the implicit-name rule, which gives `vpiImplicitDecl` on gen scopes. It also records implicit nets (6.10).
- **Fix:** `vpiNetType` returned the internal net-kind order instead of the 37.16 constants.
- **VHPI (19, Figure 14):**
  - The full `vhpiKindStrP` table, plus `vhpiFileNameP` and `vhpiLineNoP` on decls and regions.
  - The file, subprogram, component, attribute and group declaration classes appear in `vhpiDecls`.
- **Decided:** VHPI variable updates belong to the Advanced debug set, which fsim does not claim (17.3). Process variables need processStmt regions, so they move to A-G5.

**Gate:**
- ct4: 1109/1109 in all four variants.
- Sweep `ag2p` (frozen `8962d2ad`, archive `ag3`): 0 losses against `ag2g`.
- Sweep `ag2pa`: 0 losses against `ag2ga`, and `ivtest/pow_reg_signed` passes again.
- Census: 0 losses.
- vgate: identical (kept 5637 and 3358).
- `collapse_fuzz` seeds 1–200: 0 failures, 4183 kept.

| Suite | ag2g passed / in scope | ag2p passed / in scope | Excluded |
|---|---:|---:|---:|
| ivtest | 2638 / 2638 | 2638 / 2638 | 273 |
| nvc | 1257 / 1257 | 1257 / 1257 | 225 |
| sv-tests | 1495 / 1495 | 1495 / 1495 | 2 |
| verilator | 2071 / 2071 | 2071 / 2071 | 344 |
| vests | 3663 / 3663 | 3663 / 3663 | 2 |
| vhdl-compliance | 65 / 65 | 65 / 65 | 7 |

### 2026-11-02: VPI/VHPI data object model part 1, cocotb plan gate A-G2 (`d8c0eb03`, sweeps `ag2g`, `ag2ga`)

Plan: `~/.claude/plans/playful-kindling-teacup.md`. The gate closes the first half of the data object model. Inventory rows are in `docs/foreign-interface-conformance.md`.

**What landed (`d8c0eb03`):**
- **VPI types (37.17, 37.18, 37.26):**
  - Elaboration computes each declaration's struct, union, enum or packed-array type, because the simulate-time HIR cannot type declarations. It is persisted on the signal and container records, and the runtime state schema becomes 93.
  - Variables and nets get their typed kinds, with `vpiMember`, `vpiPacked` and `vpiElement`.
  - A net array is a `vpiNetArray` of `vpiNet` words.
- **VPI ports (37.13, 37.14):**
  - Ports are objects of their own, built at publication from the instance associations. They carry `vpiPortIndex`, `vpiDirection`, `vpiPortType`, `vpiConnByName`, `vpiLowConn` and `vpiHighConn`.
  - The formal's net or variable reaches its port through `vpiPorts`, and an actual reaches it through `vpiPortInst`. Neither answers `vpiDirection`.
- **VPI arrays and bits (37.11, 37.16, 37.85):** gen-scope arrays and module, interface and program arrays sit beside their elements. `vpiBit` iterates left to right.
- **VPI modports and interface ports (37.7, 37.15, 23.3.3.4):**
  - Modports have `vpiIODecl` members.
  - An interface port's low connection is a `vpiRefObj` with `vpiActual`.
  - The formal's binding slot and the alias objects named through it are no longer published, so `top.u.b.data` resolves to the actual interface's object.
- **Named events:** they get the vpiSuppressVal structure, so ivtest interpreted=0 is back at 2263.
- **VHPI (19–23):**
  - Information-model classes and properties.
  - Staticness per class.
  - An alias of an index or slice names the selected part (6.6.2).
- **Exclusion:** verilator/t_vpi_get expects a port from `vpi_handle_by_name` of a port's name. A port has no full name (37.14), so the name denotes the formal's net or variable (37.16, 37.17).
- **Moved to A-G5:**
  - primitives (the parser lowers gates to continuous assignments);
  - VPI drivers and loads, VHPI drivers and `vhpi_schedule_transaction` (they belong to statement and process objects).
- **Moved to A-G7:** string variables (no change hook until the direct kernel reads).

**Gate:**
- ct4: 1109/1109 in all four variants.
- Sweep `ag2g` (frozen `d8c0eb03`, archive `ag2`): 0 losses against `ag1g`.
- Sweep `ag2ga`: 0 losses against `ag1ga`. `ivtest/pow_reg_signed` timed out under build load; it passes alone in 38.4 s, against 41.8 s in the baseline.
- Census: 0 losses, ivtest interpreted=0 at 2263.
- vgate: identical (kept 5637 and 3358).
- `collapse_fuzz` seeds 1–200: 0 failures, 4183 kept.

| Suite | ag1g passed / in scope | ag2g passed / in scope | Excluded |
|---|---:|---:|---:|
| ivtest | 2638 / 2638 | 2638 / 2638 | 273 |
| nvc | 1257 / 1257 | 1257 / 1257 | 225 |
| sv-tests | 1495 / 1495 | 1495 / 1495 | 2 |
| verilator | 2071 / 2071 | 2071 / 2071 | 344 |
| vests | 3663 / 3663 | 3663 / 3663 | 2 |
| vhdl-compliance | 65 / 65 | 65 / 65 | 7 |

### 2026-11-02: VPI/VHPI runtime core conformance, cocotb plan gate A-G1 (`2941aa1f`, sweeps `ag1g`, `ag1ga`)

Plan: `~/.claude/plans/playful-kindling-teacup.md` (cocotb support, owner 11-02). Phase A audits VPI (IEEE 1800-2023 ch. 36–38) and VHPI (IEEE 1076-2019 ch. 17–23) and closes the gaps; the inventory is `docs/foreign-interface-conformance.md`.

**What landed (`2941aa1f`):**
- **VPI callbacks and writes:**
  - cbValueChange runs in the active region of the change and carries the captured value and an array word's index (38.36.1).
  - Callback and scheduled-write records are reused, so registrations and delayed puts have no lifetime cap.
  - vpi_chk_error covers every routine. cbReadOnlySynch rejects writes (38.36.2). vpiTransportDelay is transport and vpiCancelEvent cancels.
- **End of simulation:** cbEndOfSimulation and vhpiCbEndOfSimulation run on every end of a run, including `--duration`, a batch stop and the error paths.
- **VHPI:**
  - The initialization phases follow 14.7.5.2. A first cycle at time zero is a delta cycle (14.7.5.1), so vhpiCbRepNextTimeStep does not run there.
  - vhpi_get_next_time returns Tn.
  - DepositPropagate and ForcePropagate apply in the next update phase.
  - A short buffer returns its size, and BinStr on std_logic gives the logic character (owner decision).
  - The capability claim is Hierarchy|ForeignModel. Unimplemented functions raise the 17.3 error.
- **Exclusions** (strict reading, `docs/lrm-corpus-exclusions.md` regenerated):
  - nvc/vhpi13 counts initialization as a time step;
  - nvc/vhpi17 expects a PostAnalysis claim. It is removed at gate A-G5, when post-analysis access lands.

**Gate:**
- ct4: 1105/1105 in all four variants.
- Normal sweep `ag1g` (frozen `2941aa1f`, archive `ag1`): 0 losses against `v4c69c`. The only changes are the two exclusions above.
- AOT sweep `ag1ga`: 0 losses against `v4c69ca`, with the same two exclusions. The first run was reaped for memory after three suites, and the remaining four were rerun.
- Census: identical apart from the two excluded cases, and ivtest interpreted=0 at 2259 (was 2263).
  - The four ivtest `vpi_value_change_cb1-4` cases print no run summary. Since `2941aa1f` a named event's value-change callback got a NULL value, and these excluded cases (whole-variable part-select gold) abort on the test's `assert(cb->value)`.
  - 38.36.1 makes the value NULL only for event statements and class vars. A named event is an object, so it gets the registered structure with vpiSuppressVal. Fixed in the next gate.
- vgate: identical (kept 5637 and 3358).
- `collapse_fuzz` seeds 1–200: 0 failures, 4183 kept. It ran in a fresh directory, because the old one holds catalog-3 workspaces.

| Suite | v4c69c passed / in scope | ag1g passed / in scope | Excluded |
|---|---:|---:|---:|
| ivtest | 2638 / 2638 | 2638 / 2638 | 273 |
| nvc | 1259 / 1259 | 1257 / 1257 | 225 |
| sv-tests | 1495 / 1495 | 1495 / 1495 | 2 |
| verilator | 2071 / 2071 | 2071 / 2071 | 344 |
| vests | 3663 / 3663 | 3663 / 3663 | 2 |
| vhdl-compliance | 65 / 65 | 65 / 65 | 7 |

### 2026-11-02: Project mode removed; SystemVerilog package-first compile (`709826c0`, `a12b517f`, sweeps `v4c69c`, `v4c69ca`)

Plan: `~/.claude/plans/remove-project-mode.md` (owner, 11-02).

**What landed:**
- **Workspace mode only (`709826c0`):** `fsim.toml`, its reader and the FSIM-PROJ-* diagnostics are gone.
  - Settings come from workspace and user `fsim.tcl` scripts (`fsim::config set key value`); `--no-config` skips them.
  - Coverage hints, exclusions and bindings are editable keyed records.
  - Snapshots record their settings, and simulate warns when they differ.
  - C API v2 adds `fsim_session_open_snapshot`.
  - Examples, docs and the manifest-reading tests are ported.
- **Catalog schema 4** records VHDL analysis order, so a bare VHDL top takes the latest-analysed architecture. SDF reopen re-applies kept SDF. The unused startup callback and the `tcl9.0` install are gone.
- **SystemVerilog:**
  - Constraints in module-declared classes read the instance's parameters.
  - Compile grouping is per file: leading files that pass no state on compile on their own, and package files no longer pass state. Joint and separate compiles of the same files give the same design key.
  - Parser and library lookups share one package member table (value, type, unpacked type, class). It covers type actuals, procedural declarations, stream slice types, `pkg::cls h = new`, imported unpacked-typedef parameters and re-exports.
  - Packed dimensions over named types (IEEE 1800-2023 7.4.1) compose over typedefs, over type parameters per specialization (`T [N-1:0]`), and in type actuals, including over a parent's type parameter (`#(U [1:0])`).
  - A non-packed element (`int`, `integer`, a class, an `int` typedef) gives FSIM-SV-SEM-424 at compile or FSIM-ELAB-SVTYPEPARAM-005 at elaboration. Before this, a typedef of `int` with packed dimensions failed to parse (FSIM-SV-PARSE-001).
  - New tests: compliance fixture `sv_package_typedef_packed_arrays_20261102` (package compiled first), and workspace-application case `package-first-compile`.
- **UVM compile fix (`a12b517f`):** `709826c0` let the type-actual pass take the instance list after the lookup indexes were refreshed. That staled the indexes, so every later name binding scanned linearly and the UVM library compile ran for over ten minutes. Now 4.4 s (v4c68b 4.8 s). ctest missed it: the UVM application tests are only registered when `FSIM_UVM_*_SOURCE_DIR` is configured, which this build tree does not do.

**Gate:**
- ct4 on `709826c0`: one failure in all four variants, workspace-objects. Its synthetic `$unit` carrier now needs a macro to stay in one compile group (test fixed). A strict-only SystemC matrix failure (missing temporary source) passed on rerun with its two dependents.
- `a12b517f`: full normal ctest 1099/1099.
- Sweeps `v4c69`/`v4c69a` and `v4c69b` are void: the archive was frozen with a relative path, then the slow UVM compile was found.
- Normal sweep `v4c69c` (frozen `a12b517f`): 0 losses against `v4c68b`.
- AOT sweep `v4c69ca`: 0 losses against `v4c68ba`.
- Census tables identical to `v4c68b`/`v4c68ba`.
- vgate: identical (kept 5637 and 3358). It ran in a fresh directory, because the old work directories hold catalog-3 workspaces that schema 4 rejects.
- `collapse_fuzz` seeds 1–200: 0 failures, 4183 kept.

| Suite | v4c68b passed / in scope | v4c69c passed / in scope | Excluded |
|---|---:|---:|---:|
| ivtest | 2638 / 2638 | 2638 / 2638 | 273 |
| nvc | 1259 / 1259 | 1259 / 1259 | 223 |
| sv-tests | 1495 / 1495 | 1495 / 1495 | 2 |
| verilator | 2071 / 2071 | 2071 / 2071 | 344 |
| vests | 3663 / 3663 | 3663 / 3663 | 2 |
| vhdl-compliance | 65 / 65 | 65 / 65 | 7 |

**D6 campaign `v4c69cq`** (3 samples):

| Measure | v4c68bq | v4c69cq |
|---|---:|---:|
| Geomean e2e (× xsim) | 3.81× | 3.70× |
| Minimum simulate (× xsim) | 3.52× (mixed_codec) | **2.77× (original_codec)** |
| original_codec simulate, fsim / xsim | 1.93 s / 7.75 s | 2.63 s / 7.29 s |

The every-simulate ≥ 3× floor is **not met** in this campaign. The e2e floor (3.5×) holds. Only original_codec moved: 1.93 s to 2.63 s simulate in all three samples. Every other case was the same or faster (mixed_codec 1.93 s to 1.83 s).

Paired checks show the commit is not the cause:
- original_codec-only campaigns under the same protocol, run back to back:
  - `v4c69cq-oc`: 3.18 s simulate;
  - `v4c68bq-oc` (the baseline binary): 3.23 s;
  - `v4c69cq-oc2`: 3.18 s.
- Direct alternating simulates, 3 each: v4c68b 2.76/2.82/2.78 s, v4c69c 2.86/2.85/2.75 s.

So the baseline binary is as slow as v4c69c on this host now, and slower than its own gate measurement (1.93 s). The floor needs a re-measure on a quiet host before this gate counts as closed.

### 2026-11-02: Class statics per instance, generic-package fixes, Windows paths (`b259b1d6`, `58c40e58`, `ff0466c4`, sweeps `v4c68b`, `v4c68ba`)

**What landed:**
- **Windows paths (`b259b1d6`):** source references match by canonical spelling (8.3 short names, `subst` drives, symbolic links in the root). Sources on another drive or share keep their absolute path in objects. `library map` on a directory without a catalog creates an empty library.
- **SystemVerilog (`58c40e58`):**
  - Parameterized class static initializers read their class parameters.
  - Classes declared in modules, interfaces and programs are per instance (IEEE 1800-2023 6.22, 8.25): each has its own static storage and methods lowered in the instance's class. Hierarchical receivers resolve statically, and pure virtual functions dispatch natively.
  - Loop-generate processes write package arrays, queues, strings and associative arrays.
  - Package class-handle initializers run as package startup processes, which list the package owners they may write. Runtime state schema 92, design format 17.
- **VHDL (`58c40e58`):** generic-package instances with a protected type stay distinct; names through nested package instances; record aggregates with generics in generic-package constants; protected variables initialised from generics.
- **Runtime services (`ff0466c4`):** the class executor, constraint lowering and bindings, and the UVM registry resolve per-instance class specializations. This fixed the 9 verilator losses of the first sweep `v4c68` (interface-class dispatch, solve-before, rand_mode, inline constraints).

**Gate:**
- ct4 on `58c40e58`: 1093/1093 in all four variants.
- ct4 on `ff0466c4`: normal 1095/1095. The strict, verify and mt4 failures came from configuration-script work then uncommitted in the tree: an undocumented diagnostic in the closure audit, unlisted files in the source manifest, and SystemC and packaging tests that ran while headers changed. All passed on rerun, and both audits pass on a clean worktree of the commit.
- Normal sweep `v4c68b` (frozen `ff0466c4`): 0 losses against `v4c67`.
- AOT sweep `v4c68ba`: 0 losses against `v4c67a`.
- Census tables identical to `v4c67`/`v4c67a` (one first-example name differs).
- vgate: identical (kept 5637 and 3358).
- `collapse_fuzz` seeds 1–200: 0 failures, 4183 kept.

| Suite | v4c67 passed / in scope | v4c68b passed / in scope | Excluded |
|---|---:|---:|---:|
| ivtest | 2638 / 2638 | 2638 / 2638 | 273 |
| nvc | 1259 / 1259 | 1259 / 1259 | 223 |
| sv-tests | 1495 / 1495 | 1495 / 1495 | 2 |
| verilator | 2071 / 2071 | 2071 / 2071 | 344 |
| vests | 3663 / 3663 | 3663 / 3663 | 2 |
| vhdl-compliance | 65 / 65 | 65 / 65 | 7 |

**D6 campaign `v4c68bq`** (3 samples):

| Measure | v4c67q | v4c68bq |
|---|---:|---:|
| Geomean e2e (× xsim) | 3.88× | 3.81× |
| Minimum simulate (× xsim) | 3.62× (mixed_codec) | 3.52× (mixed_codec) |
| original_codec e2e, fsim / xsim | 10.16 s / 27.15 s | 11.12 s / 31.08 s |

xsim's own times rose by as much as fsim's (original_codec 27.15 s to 31.08 s), so the host was slower than for `v4c67q`. The exit floors (e2e ≥ 3.5×, every simulate ≥ 3×) hold.

**Next:** remove project mode (plan `~/.claude/plans/remove-project-mode.md`, approved 11-02).

### 2026-11-02: Artifacts and caches as single SQLite files, no source text (`4c9ab5a6`, `7215b341`, `e854055c`, `f2337546`, sweeps `v4c67`, `v4c67a`)

Plan: `~/.claude/plans/playful-kindling-teacup.md` (owner, 11-01).

**What landed:**
- **Containers:** every artifact is one SQLite file (application id `FSIM`, container schema 1) whose payloads are checksummed blobs. It is written beside its destination and renamed into place. Nothing is made read-only, so `.fsim` deletes without a permission change.
  - Objects: one `.fsimobj` per primary unit, named after it (`<entity>-<arch>`, `<pkg>-body`; merged `$unit` objects take their first unit's name). Format 10, catalog schema 3.
  - Snapshots: `.fsim/snapshots/<name>.fsimdesign`, format 16.
  - Exported libraries: one `.fsimlib`, format 8.
  - SystemC `.fsimscobj`/`.fsimscplugin`: format 2.
- **Caches:** one database each (`cache/static-kernel.sqlite3`, `compiled-hir.sqlite3`, `systemc.sqlite3`).
- **No source text:** artifacts record source paths and SHA-256 digests. Coverage identity and pragma controls are stored as data.
- **Legacy layout:** older catalogs and snapshot directories give one diagnostic (FSIM-WS-001) naming the platform's command to make them writable before deleting them.
- **Source paths (owner, 11-01: root-relative):**
  - Objects record paths relative to the source root they were compiled in: the workspace, or the base directory outside one. Where an artifact is saved, or where its checkout moves, does not change its bytes.
  - An object in `<root>/.fsim/libraries/<lib>/` resolves against that workspace, so mapped libraries find their own sources. Other objects resolve against the consumer's base directory.
  - For those, a source that exists there with other contents than were compiled warns once per object (`FSIM-ART-0006`, owner choice). A missing source stays silent.

**Faults the removed source copies had hidden** (148 losses on the first sweep `v4c65`, all fixed):
- sv-tests UVM (130) and vests (13): source identities collided across workspaces. Fixed by the source-root rule, plus compiled-HIR identities keyed by absolute path.
- ivtest `vpi_br_gh1037`: duplicate source records made span lookups pick the package instance. The linker now keeps one file, expansion and span record per position.
- nvc `genpack8`: a protected object named through a package instance now binds by the instance declaration, not by the template's span.
- ivtest `fileline`, `br_gh782a/b`: the corpus runner maps real `ivltests` paths.
- The span merge then lost 13 verilator DPI cases on `v4c66`. One `import "DPI-C"` in a file split into several objects is one position in several compilation units. A DPI profile source is now unique per owner scope.

**Gate:**
- ct4 on `f2337546`: 1079/1079 in all four variants. The three closure audits pin the catalog count (now 2975).
- Normal sweep `v4c67` (frozen `e854055c`): 0 losses against `v4c64`.
- AOT sweep `v4c67a`: 0 losses against `v4c64a`.
- `f2337546` only adds the warning for objects outside a workspace; corpus runs use workspaces.
- Census tables identical to `v4c64`/`v4c64a` (one first-example name differs).
- vgate: identical (kept 5637 and 3358).
- `collapse_fuzz` seeds 1–200: 0 failures, 4183 kept.
- The vgate and fuzz work directories held old-layout `.fsim` trees; they were deleted with the owner's approval.

| Suite | v4c64 passed / in scope | v4c67 passed / in scope | Excluded |
|---|---:|---:|---:|
| ivtest | 2638 / 2638 | 2638 / 2638 | 273 |
| nvc | 1259 / 1259 | 1259 / 1259 | 223 |
| sv-tests | 1495 / 1495 | 1495 / 1495 | 2 |
| verilator | 2071 / 2071 | 2071 / 2071 | 344 |
| vests | 3663 / 3663 | 3663 / 3663 | 2 |
| vhdl-compliance | 65 / 65 | 65 / 65 | 7 |

**D6 campaign `v4c67q`** (3 samples, quiet host):

| Measure | v4c64 | v4c67 |
|---|---:|---:|
| Geomean e2e (× xsim) | 3.88× | 3.88× |
| Minimum simulate (× xsim) | 3.52× (mixed_codec) | 3.62× (mixed_codec) |
| original_codec e2e, fsim / xsim | 9.77 s / 27.61 s | 10.16 s / 27.15 s |

A first campaign `v4c67`, started as the sweeps ended (5-minute load 5.2), showed elaborate +2.0 s on original_codec. Pinned back-to-back runs then gave 8.69/8.72/8.56 s for v4c67 against 9.26/8.85/8.86 s for v4c64, so the code is not slower, and the quiet rerun above confirms it. The exit floors (e2e ≥ 3.5×, every simulate ≥ 3×) hold.

**Kept, for the owner:** the `.writer-lock` directory; the project `.fsim-sim-cache` (goes with project-mode removal); the `make_tree_writable` test helpers; the compiled-HIR cache key holds the fsim version but not the build (pre-existing). Also found and pre-existing: two generic-package instances with a protected type in one scope conflate (also fails on `v4c64`).

**Next:** remove project mode, keeping workspace mode only (owner, 11-01).

### 2026-11-01: Cone code generator stopped; D9, outline default, verify hardening (`0c4721eb`, sweeps `v4c64`, `v4c64a`)

**Cone code generator (owner approved the plan 11-01; owner stopped it 11-01).** Details: `.local-artifacts/v4-migration/triage/cone-codegen-plan-1101.md`.
- **K1**, silent-slot dead-store elimination, measured at the owner's request:
  - The prototype was made exact. Hidden readers were native `load_slot`s in sequential members, because `slot.readers` is the wake list, not the read set.
  - A dropped instruction must be a cleared `KInst {}`. Otherwise templates split (192 → 689) and the run is 2.9× slower.
  - original_throughput run phase: 860.8 → 850.8 ms median (−1.2%, inside the spread). Owner: set aside. Prototype removed.
- **K0**, fused VHDL cones:
  - The corrected census found 415 cones; 169 multi-member cones hold 5,391 members.
  - An exact C++ prototype fused 121 cones (2,703 members): mixed_codec run phase 1445.7 → 1479.0 ms (+2.3%). Fusion removes little scheduling, and the direct-apply path costs as much as the commits it replaces.
  - No-go against the 5% bar. Owner: stop the project, keep the census.

**What landed:**
- **D9:** SV interfaces and programs are covered like modules (statement, branch, condition, toggle, FSM).
- **Outline default:** `FSIM_STATIC_KERNEL_OUTLINE_STORES` defaults to 1024 (cold codegen measured in the P0.3 follow-up).
- **Verify hardening:** `FSIM_KERNEL_VERIFY` compares the commit-equivalent per-bit effect of the compiled and reference write lists, honouring same-value skips.
  - The 199 false mismatch lines of the old comparison are gone.
  - A real mismatch now fails the run instead of printing a line.
- **Cone census:** under `FSIM_PROFILE_KERNEL` the kernel prints `cones=`, `cone-slots` and per-phase `cone_pass_runs=`/`first_level_runs=`/`collapse_levels=`. This is a diagnostic only.

**Gate:**
- ct4: 1078/1078 in all four variants; no `fsim-kernel-verify:` lines under verify.
- Normal sweep `v4c64` (frozen `0c4721eb`): 0 losses against `v4c63`.
- AOT sweep `v4c64a`: 0 losses against `v4c63a`.
- Census tables identical to `v4c63` and `v4c63a`.
- vgate: identical (kept 5637 and 3358).
- `collapse_fuzz` seeds 1–200: 0 failures, 4183 kept.

| Suite | v4c63 passed / in scope | v4c64 passed / in scope | Excluded |
|---|---:|---:|---:|
| ivtest | 2638 / 2638 | 2638 / 2638 | 273 |
| nvc | 1259 / 1259 | 1259 / 1259 | 223 |
| sv-tests | 1495 / 1495 | 1495 / 1495 | 2 |
| verilator | 2071 / 2071 | 2071 / 2071 | 344 |
| vests | 3663 / 3663 | 3663 / 3663 | 2 |
| vhdl-compliance | 65 / 65 | 65 / 65 | 7 |

**D6 campaign `v4c64`** (3 samples, CPU 9), summarized from the per-phase medians as for v4c63:

| Measure | v4c63 | v4c64 |
|---|---:|---:|
| Geomean e2e (× xsim) | 3.84× | 3.88× |
| Minimum simulate (× xsim) | 3.63× (mixed_codec) | 3.60× (mixed_codec) |
| mixed_codec simulate, fsim / xsim | 1.75 s / 6.35 s | 1.77 s / 6.38 s |
| original_throughput simulate | 6.51× | 6.55× |

Neutral, as expected: the census is printed only under `FSIM_PROFILE_KERNEL`, and the outline default is the value measured in P0.3. The exit floors (e2e ≥ 3.5×, every simulate ≥ 3×) hold.

**Next:** the SQLite artifact project (owner plan 11-01).
- Each artifact becomes one SQLite file; each cache becomes one database.
- Library objects are named by design unit.
- Artifacts keep no source text.
- Plan: `~/.claude/plans/playful-kindling-teacup.md`.

### 2026-11-01: Full code coverage for SystemVerilog and VHDL (`f644872f`, sweeps `v4c63`, `v4c63a`)

Plan: `.local-artifacts/v4-migration/triage/coverage-full-plan-1031.md`. Owner requirement 10-31: full condition, toggle and FSM coverage in both languages, counted on the v4 kernel.

**What landed** (one commit, C0–C5 and C4b):
- Discovery runs on the compiled HIR of every elaborated SV module and VHDL architecture; every count is a SimIR operation, so the interpreter and v4 count the same.
- VHDL statement and branch coverage; case arms in both languages; `fsim simulate --coverage-output`.
- Condition and expression points (expression rows are the short-circuit paths, D2).
- Toggle coverage with a new op `CodeCoverageToggle`; memories are reason rows (D5).
- FSM coverage: enumeration and hinted machines (SV pragmas, VHDL attributes, manifest hints), transitions counted on state change (D3), an informational other-transition row (D8).
- Concurrent and continuous assignments (D7).
- `$coverage_get`, `$coverage_get_max`, `$coverage_control` for SV_COV_TOGGLE and SV_COV_FSM_STATE.
- The AST-only coverage components and their tests are deleted (D6, 53 files, owner-confirmed list). Their codes FSIM-COV-015..025 and 027..030 are retired.
- Under `FSIM_KERNEL_VERIFY` the replay of a compiled member no longer counts coverage a second time.

**Checks added at the side agents' request:**
- Each covered test design is compiled again without coverage and must print the same output on both engines.
- A project-file `[[coverage.fsm]]` hint drives FSM coverage end to end.

**Gate:**
- ct4: 1078/1078 in all four variants. The count is 15 lower than at v4c62 because the D6 tests were deleted. The first ct4 run found 7 failures (8 under verify), all fixed before the commit: the manifest freeze check, the vpi point count, and the verify double count.
- Normal sweep `v4c63` (frozen `f644872f`): 0 losses against `v4c62n`; against `b96x1` 9 newly passing and the two known nvc strict-LRM exclusions.
- AOT sweep `v4c63a`: 0 losses against `v4c62na`.
- Census tables identical to `v4c62n` and `v4c62na`.
- vgate: identical (kept 5637 and 3358).
- `collapse_fuzz` seeds 1–200: 0 failures, 4183 kept.

| Suite | v4c62n passed / in scope | v4c63 passed / in scope | Excluded |
|---|---:|---:|---:|
| ivtest | 2638 / 2638 | 2638 / 2638 | 273 |
| nvc | 1259 / 1259 | 1259 / 1259 | 223 |
| sv-tests | 1495 / 1495 | 1495 / 1495 | 2 |
| verilator | 2071 / 2071 | 2071 / 2071 | 344 |
| vests | 3663 / 3663 | 3663 / 3663 | 2 |
| vhdl-compliance | 65 / 65 | 65 / 65 | 7 |

**D6 campaign `v4c63-g5`** (3 samples, CPU 9). Both runs were summarized from the per-phase medians in the same way:

| Measure | v4c62 | v4c63 |
|---|---:|---:|
| Geomean e2e (× xsim) | 3.80× | 3.84× |
| Minimum simulate (× xsim) | 3.65× (mixed_codec) | 3.63× (mixed_codec) |
| mixed_codec simulate, fsim / xsim | 1.80 s / 6.57 s | 1.75 s / 6.35 s |
| original_throughput simulate | 6.53× | 6.51× |

Neutral: designs without coverage take no coverage path. Ratios move by ±1% with xsim's own run-to-run spread.

**Lead (not a regression; v4c62 shows it too):** under `FSIM_KERNEL_VERIFY` a compiled VHDL concurrent assignment skips a driver write whose value is unchanged, and the reference makes it. Outputs agree. This matters only for designs that read `'transaction` or `'active`.

**Next:**
- D9 (owner 11-01): cover SV interfaces and programs like modules. Implemented and passing targeted tests; it lands with the next gate.
- Cone code generator: measure the P0 bound and bring the plan to the owner. Nothing is built before the owner answers.

### 2026-10-31: Phase 7 closed — fifth gate: R1 set aside, R2 setup changes, R3 measured (`e36a69e1`, sweeps `v4c62n`, `v4c62na`)

Plan: `.local-artifacts/v4-migration/triage/phase7-cycle-based-plan-1030.md`, sections "R1 first measurements" to the end.

**R1, tier policy by weight: set aside for D6.** No answer came within 2 minutes, so the recommendation was taken. Every D6 sample is cold, so promoting a template to the optimizing tier costs 4–9× more elaborate time than it saves in simulate.

| Case | Hot threshold | Elaborate | Simulate |
|---|---|---|---|
| original_throughput | 32768 (default) | 3.43 s | 7.02 G cycles |
| original_throughput | 1 | 4.28 s | 6.58 G cycles |
| mixed_codec | 4096 | +0.6 s | −150 ms |

Applying it would cut the D6 geomean e2e to ≈ 3.6×. The default policy stays. Profile-guided tiers remain a candidate for repeated user runs.

**R2, load and setup.** Setup is the simulate time before the run starts. Measured on v4c61:

| Case | Setup | Share of simulate |
|---|---:|---:|
| original_codec | ≈ 700 ms | 35% |
| mixed_codec | ≈ 335 ms | 18% |
| original_throughput | ≈ 310 ms | 24% |

- **Kept in `e36a69e1`:**
  - Exact kinds summaries for processes whose operations carry per-instance overrides: the shared body's per-kind counts, with each replaced operation exchanged for its override. Registration no longer scans those processes' operations.
  - A group encoding for kernel-body and image arrays: four values led by a size-class byte, decoded with masked unaligned loads.
- **Result** (interleaved A/B against v4c61): interpreter creation −24 / −11 / −7 ms on original_codec / original_throughput / mixed_codec; cached artifacts 6–12% smaller.
- **Below the approved estimate** (mixed_codec −100 to −130 ms):
  - Paths were already interned once and container values already decoded in bulk.
  - What remains is object construction: about 20 vector allocations per kernel member, operation lists, and VHDL prologues on the operation tier, which need copied operations.
- **Tried and dropped:**
  - Raw `memcpy` arrays: faster, but about +100 MB of cache per codec workspace.
  - Lazy operations for specialized VHDL members: the cost only moved into the first run.
- **Owner decision:** close R2. A struct-of-arrays image is a candidate project.

**R3, write-path helpers: closed as measured.**
- `write_slot_word`, `slot_changed_general` and `native_notify` are about 6% of original_throughput samples and do not appear on mixed_codec. There the VHDL `commit_writes`, which already prefetches, `schedule` and round sorting dominate.
- A prefetch pipeline in `commit_pending` measured neutral to slightly worse and was reverted.
- Per-shape specialization is bounded at about −2% on original_throughput and 0 on the D6 minimum.
- Owner decision: close R3 and close Phase 7.

**Gate** (an exception to the five-changeset rule, by owner decision):
- ct4: 1093/1093 in all four variants.
- Normal sweep `v4c62n` (frozen `e36a69e1`): 0 losses against `v4c61` and `b96x1`.
- AOT sweep `v4c62na`: 0 losses against `v4c61a`.
- Census tables identical to `v4c61` and `v4c61a`.
- vgate: identical (kept 5637 and 3358).
- `collapse_fuzz` seeds 1–200: 0 failures, 4183 kept.
- The first sweep pair (`v4c62`, `v4c62a`) is invalid. It was given a relative archive path, so every case crashed; its result directories are kept until deletion is approved.

**D6 campaign `v4c62-g5`** (3 samples, CPU 9):

| Measure | v4c61 | v4c62 |
|---|---:|---:|
| Geomean e2e (× xsim) | 3.76× | 3.80× |
| Minimum simulate (× xsim) | 3.57× (mixed_codec) | 3.60× (mixed_codec) |
| original_codec e2e / simulate | 2.66× / 4.12× | 2.88× / 4.15× |
| original_throughput simulate | 6.30× | 6.44× |

**Phase 7 over all five gates** (D6, starting from Phase 6's close at v4c57):
- Geomean e2e: 3.67× → 3.80×.
- Minimum simulate: 3.67× → 3.60× (mixed_codec).
- The e2e floor of 3.5× holds.

What Phase 7 delivered:
- Known-value collapse guards and range certificates.
- Strict VHDL edges.
- The P1 domain report.
- The mixed-language `to_bit` fix.
- Track E: parallel post-walk elaboration, shared body scans and the AOT graph handoff.
- The R2 setup changes.

The cycle-based targets, ≤ 2.5× and ≤ 2× Verilator for the run phase, were not reached:
- The measurements in plan §8.1 show that about 80% of the run is member compute in the current representation.
- P3 and P4 as designed were closed by those measurements. The P3 v0 driver stays behind `FSIM_CYCLE_DRIVER`, off.
- The planned continuation is a register-resident cone code generator: values stay in machine registers across members and only boundary signals are published. It needs its own P0 bound before any build.

### 2026-10-31: Phase 7 fourth gate — Track E post-walk stages: parallel elaboration, shared body scans, AOT graph handoff (`3ef8ec21`, sweeps `v4c61`, `v4c61a`)

Plan: `.local-artifacts/v4-migration/triage/phase7-cycle-based-plan-1030.md`, sections "Track E post-walk stages" and after.

**What landed in `3ef8ec21`:**
- **S1: the `--aot` reload adopts the region graph built during elaboration** instead of rebuilding it (owner's graph-handoff variant).
- **S2: each shared template body is scanned once.** `SharedBodyOperationScan` keeps the positions of the operations a pass cares about per body and visits instance overrides on top. It serves the finalize scans (constant nets, driver validation, element nets, freeze), the planner scans and the region graph.
- **P1: the post-walk stages run on the `--jobs` threads.** This is `fsim/support/parallel_for.hpp`. Each work item writes only its own slot, or its worker's. Results merge in index order, and the exception of the lowest failing index is the one raised. Outside `--aot`, the planner and kernel build stay serial.
  - publish: the compiled-HIR, design-IR and coverage payloads are encoded beside the runtime encode;
  - finalize: driver validation pass 2, element-net candidates, constant-nets pass A, freeze collection and sort;
  - planner: the classify loop and the VCD, group, nonmember-touch and hosted-lazy scans;
  - region graph: per-process effect logs replayed in process order; read ranges computed per distinct body;
  - kernel build: members built in parallel, with shared records made in member order; partition programs concatenated in parallel.
- **S3 ended with no change.** A memo for encode-collect path lookups measured slower (126 vs 118 ms) and was reverted. Decode already interns each string once. Design IR's lookups are ancestor-prefix probes, which a memo does not help.
- **Also:** VHDL indexing of a function call result (`to_bitvector(v)(0)`) now lowers. The constant evaluator's "being examined" mark is scoped. New test `fsim.support.parallel_for`.
- **Owner decisions:**
  - No ct4 or sweeps until parallel elaboration was finished.
  - Questions unanswered for 2 minutes take the recommended option.
  - TSan run skipped.
  - The P1 pieces first left serial (plan touch scans, partition concatenation) were finished before the gate.

**Identity and timing** (live builds, `--jobs 8`, CPUs 8–15, 5 interleaved runs against v4c60):
- All six D6 cases are identical: the snapshot byte for byte, native objects after masking build-identity names. Codegen chunking makes native objects of jobs 1 and jobs 8 differ on any binary; snapshots do not.
- original_codec elaboration: wall 8.74 → 7.82 s, static kernel plan 671 → 200 ms, finalize 1110 → 517 ms, kernel member loop 169 → 77 ms.

**Gate:**
- ct4: 1086/1093 in all four variants. The 7 failures were source-tree audits of the new files: manifest order, and a missing SPDX notice on `simir_shared_body_scan.hpp`. Both were fixed; the 7, with their fixture dependencies (24 tests), then passed.
- Normal sweep `v4c61` (frozen `3ef8ec21`): 0 losses against `v4c60` and against `b96x1`.
- AOT sweep `v4c61a`: 0 losses against `v4c60a`.
- Census tables identical to `v4c60` and `v4c60a`.
- vgate: mixed_codec and mixed_throughput identical (kept 5637 and 3358).
- `collapse_fuzz` seeds 1–200: 0 failures, 4183 kept.

**D6 campaign `v4c61-g5`** (3 samples, CPU 9). The campaign elaborates at `--jobs 1`, so it shows only the serial changes (S1, S2) and none of P1's threading:

| Measure | v4c60 | v4c61 |
|---|---:|---:|
| Geomean e2e (× xsim) | 3.67× | 3.76× |
| Minimum simulate (× xsim) | 3.50× (mixed_codec) | 3.57× (mixed_codec) |

- fsim elaborate, median: original_throughput 3.59 → 3.34 s, mixed_codec 7.00 → 6.70 s, original_codec 8.91 → 8.96 s, mixed_throughput 2.53 → 2.53 s.
- xsim times moved by up to 8% between campaigns, which is part of the ratio change.

### 2026-10-31: Phase 7 third gate — Track E E1a, VHDL `to_bit` on SystemVerilog-driven ports (`f92a22a0`, sweeps `v4c60`, `v4c60a`)

Plan: `.local-artifacts/v4-migration/triage/phase7-cycle-based-plan-1030.md`, sections "Track E" and after.

**What landed in `f92a22a0`:**
- **E1a: serial preparation for parallel template lowering.** Serial results are unchanged; the six D6 cases elaborate byte-identically to the pre-E1a archive.
  - The shared memo tables take a `SharedCacheLock`. It locks only when `set_shared_caches_concurrent(true)` is set, which nothing sets yet. A lookup and an insert each take the lock, but computing a value never holds it.
  - Every design write reachable from a lowering entry is marked by `note_design_write()`. Inside a `DesignWriteRefusalScope` the mark throws, so a work item can fall back to serial lowering.
  - Profile lines under `FSIM_PROFILE_PHASES`: the census of process entries that write the design, and `hierarchy-lowering-chains`, the bound for running whole Lowerers in parallel.
- **The side finding of the second gate is fixed:** `to_bit` and the other standard-logic functions on a `std_logic` port driven from SystemVerilog. The port register is widened to Logic9. New test `fsim.application.vhdl-logic-port`.
- **Owner decision:** E1b, the parallel lowering itself, is dropped. The hierarchy walk branches on lowering results, process-ID blocks cannot be predicted before lowering, and hierarchical names bind differently once the walk has moved on, so deferred lowering cannot be byte-identical. Track E continues with the stages after the walk.

**Gate:**
- ct4: 1092/1092 in all four variants.
- Normal sweep `v4c60` (frozen `f92a22a0`): 0 losses against `v4c59` in all six suites.
- AOT sweep `v4c60a`: 0 losses against `v4c59a`.
- Census tables identical to `v4c59` and `v4c59a`, 0 losses against `b96x1`.
- vgate: mixed_codec and mixed_throughput identical (kept 5637 and 3358).
- `collapse_fuzz` seeds 1–200: 0 failures, 4183 kept.

**D6 campaign `v4c60-g5`** (3 samples, CPU 9):

| Measure | v4c59 | v4c60 |
|---|---:|---:|
| Geomean e2e (× xsim) | 3.76× | 3.67× |
| Minimum simulate (× xsim) | 3.55× | 3.50× (mixed_codec) |

- fsim e2e is 2–10% slower on every case. xsim is also slower, by 0–4%. fsim's compile phase is up to 21% slower although this gate did not change compile.
- The elaborate phase is 5–9% slower on the mixed designs. Whether this is variance or the E1a counters was not investigated further (owner: move on).
- The e2e floor of 3.5× holds.

### 2026-10-30: Phase 7 second gate — P1 domain report, strict VHDL edges, P3 driver v0 measured and stopped (`9c177cf0`, sweeps `v4c59`, `v4c59a`)

Plan: `.local-artifacts/v4-migration/triage/phase7-cycle-based-plan-1030.md`. The owner decisions of this gate are in its sections after "P0.2 results".

**What landed in `9c177cf0`:**
- **P1 domain report** (`FSIM_PROFILE_KERNEL_DOMAINS=1`). It is a report only; admission that cycle code may rely on needs a proof over the branch structure. It covers:
  - flops per edge, including asynchronous controls and VHDL edge threads;
  - derived clocks with their parents;
  - gated clocks, screened for same-edge enables and same-phase latches;
  - buffered clocks: one leaf, no enables, one delta depth;
  - cones per domain, with their testbench inputs;
  - each member's admission status, and the admitted share of members and, under `FSIM_PROFILE_KERNEL`, of runs.
- **Strict VHDL edges** (fixes the bug found at the first gate, owner approved). `EdgeKind::rising` and `falling` are Logic4 0→1 and 1→0 after To_X01 (IEEE 1076-2008 16.7). Narrowed `rising_edge`/`falling_edge` processes wake on them, and every edge decision site knows them.
  - The witness now counts 2 rising edges on both engines (5 before).
  - mixed_codec is unchanged: 253 sequential flops, transcript identical.
- **P3 driver v0** behind `FSIM_CYCLE_DRIVER=1`, off by default. A SystemVerilog dispatch group whose members have no register live at entry runs as one concatenated native body. `concatenate_members` is now shared with partitions.
- **Test** `fsim.application.static-kernel-clock-domains`: divider chain, latch clock gate, glitchy AND gate, strict edges, buffered clock.

**P1 results:**
- D6 admitted share of members:

  | Design | Members admitted |
  |---|---|
  | mixed_codec / mixed_throughput | 79–81% |
  | original_codec / original_throughput | 78% / 65% |
  | codex designs | 93% |

- In the D6 designs, every member run outside threads and once members is in an admitted domain, except the testbench-only combinational stimulus logic of the SystemVerilog originals: 21% and 35% of member runs.
- The VHDL corpora pass with the report on (vests 3663, nvc 1259, vhdl-compliance 65). They are almost all testbench-style designs: 34 nvc cases have a domain, there are no derived or gated clocks, and one converted clock led to the buffered-clock rule.

**P3 driver v0 measured** (original_throughput; host load average 1.4–4, interleaved, so indicative):
- With default tiering the fused body (23.8 k instructions) gets the fast backend: instructions −4.8%, cycles +6%, run +7%.
- With the optimizing backend: instructions −11%, cycles −3%, run about −40 ms, at about +9 s of elaborate.
- The criterion was the 0.22 s scheduling bound and ≤ 2.5× Verilator for the run phase. The run phase stays at about 3.3–3.5×, and the bound is not reached by dispatch changes: member compute and the write and change-detection path dominate.
- **Owner decision:** stop the P3 driver work, keep v0 committed off by default, P4 (two-state) next. A driver-free P4 plan with its measured gain goes to the owner before any P4 code.

**Gate** (five changesets):
- ct4: 1091/1091 in all four variants, plus a fifth full pass with `FSIM_CYCLE_DRIVER=1`, also 1091/1091.
- Normal sweep `v4c59` (frozen `9c177cf0`): 0 losses against `v4c58` in all six suites.
- AOT sweep `v4c59a`: 0 losses against `v4c58a`.
- Census `v4c59`: 0 losses against `b96x1`.
- vgate: mixed_codec and mixed_throughput identical (kept 5637 and 3358).
- `collapse_fuzz` seeds 1–200: 0 failures, 4183 kept.

**D6 campaign `v4c59-g5`** (3 samples, CPU 9):

| Measure | v4c58 | v4c59 |
|---|---:|---:|
| Geomean e2e (× xsim) | 3.72× | 3.76× |
| Minimum simulate (× xsim) | 3.63× | 3.55× (mixed_codec) |

- fsim's simulate phases are unchanged within ±4% (mixed_codec 1.832 → 1.829 s).
- The lower minimum comes from xsim, whose mixed_codec simulate phase measured 6.49 s against 6.65 s at v4c58.
- The e2e floor of 3.5× holds.

**Side finding, outside Phase 7:** `to_bit` on a `std_logic` port fails to elaborate (FSIM-ELAB-VHLOGIC-002) when a SystemVerilog module drives the port, because the port register is not Logic9. Repro in the plan doc; not scheduled.

### 2026-10-30: Phase 7 first gate — known-value collapse guard, range certificates, warp-collapse fix (`5a92a2e0`, sweeps `v4c58`, `v4c58a`)

Plan: `.local-artifacts/v4-migration/triage/phase7-cycle-based-plan-1030.md` (Phase 7, cycle-based evaluation; owner GO 2026-10-30).

**What landed in `5a92a2e0`:**
- **P0 instrumentation.** The collapse refusal census, the unknown-after-reset census, the elaborate stage timers and the P1 domain report.
- **P0.3.** Outlined per-store helper. It is off by default: outlining costs run time in the cold tier.
- **P2 certificates 1 and 2.**
  - An abstract-execution range certificate for loop counters and dynamic part inserts.
  - Admission of op 52.
- **P2 certificate 4 (known-value guard).** Collapse members whose metavalue assertions cannot fire while every group input holds a strong 0/1 are collapsed under a guard. A step with an unknown input runs on the delta schedule.
  - The prover tracks per-bit known masks for narrow and wide values, and reads an aliasing snapshot when an instruction redefines its own operand.
  - Only collapse inputs count as known sources.
  - A wired port counts as known only when its outside writers map one-to-one onto wire ranges.
- **Warp-collapse fix.**
- **Collapse census (kept members):**

  | Design | Before | After | Guarded | Invariant throws | Output |
  |---|---:|---:|---:|---:|---|
  | mixed_codec | 5520 | 5637 | 301 | 0 | identical |
  | mixed_throughput | 2270 | 3358 | 299 | 0 | identical |

**Testing record** (as in the commit message):
- Full ctest ran on the code before the final wired-rule change. `FSIM_KERNEL_VERIFY` passed 1090/1090.
- In the normal, strict and MT4 variants, the only failure was `fsim.source-package-manifest`; normal and strict also failed `fsim.uvm-closure-audit`, and offline-producer-consumer-closure did not run. The cause was missing fixture entries and a stray `node_modules`.
- Those tests passed in all four variants after the fix.
- The final change ran only the static-kernel tests and the census.

**Gate:**
- Normal sweep `v4c58` (frozen `5a92a2e0`): 0 losses against `v4c57` in all six suites.
- AOT sweep `v4c58a`: 0 losses against `v4c57a`.
- Census `v4c58`: 0 losses against `b96x1`.
- vgate: mixed_codec and mixed_throughput transcripts are identical (kept 5637 and 3358).
- `collapse_fuzz` seeds 1–200: 0 failures, 4183 members kept.

**D6 campaign `v4c58-g5`** (3 samples, CPU 9):

| Measure | v4c57 | v4c58 |
|---|---:|---:|
| Geomean e2e (× xsim) | 3.67× | 3.72× |
| Minimum simulate (× xsim) | 3.67× | 3.63× (mixed_codec) |

- mixed_codec simulate went from 1.780 to 1.832 s (+3%). The likely cause is the guard checks of the newly kept members; no A/B was run.
- Every other simulate phase is within ±1%.
- The e2e floor of 3.5× holds.

**Found during the gate, not fixed** (plan section "Pre-existing exactness bug"):
- Elaboration narrows `process (clk) if rising_edge(clk)` to a Verilog posedge wake and strips the test. Such a process therefore counts U→1, 0→X and X→1 as rising edges: 5 against the LRM's 2 on the witness, on both engines.
- Keeping the test exact demotes the flops to threads (mixed_codec 27.8 s), so the proposed fix is a strict VHDL edge kind. It awaits an owner decision.

### 2026-10-30: Phase 6 third gate — notify skip (S1), VHDL unchanged-write skip, collapse witnesses; Phase 6 static scheduling closed (`83f52168`, sweeps `v4c57`, `v4c57a`)

**Gate** (five changesets):
- ct4: 1090/1090 in all four variants (`session-1029/ct4-phase6c.log`).
- Normal sweep `v4c57` (frozen `83f52168`): 0 losses against `b96x1` (census) and against `v4c56` (skipping case11 and issue705, as before).
- AOT sweep `v4c57a`: 0 losses against `v4c56a`.
- Census `v4c57`: every planned case is admitted with `host=0`, with 0 hosted processes and 0 runs with interpreted>0. `kernel_deopts` (9 cases) is unchanged.
- Track V gate steps on the frozen binary:
  - `vgate.sh`: mixed_codec (kept 4,155 of 6,595) and mixed_throughput (kept 1,844 of 3,667) are byte-identical with collapse on, off and on the reference scheduler.
  - `tools/collapse_fuzz.py` seeds 1–200: 0 failures, every seed collapses (4,183 members kept).

| Suite | Passed / in scope (`v4c56`) | Passed / in scope (`v4c57`) | Passed / in scope (`v4c57a`) | Excluded |
|---|---:|---:|---:|---:|
| nvc | 1259 / 1259 | 1259 / 1259 | 1259 / 1259 | 223 |
| vhdl-compliance | 65 / 65 | 65 / 65 | 65 / 65 | 7 |
| vests | 3663 / 3663 | 3663 / 3663 | 3663 / 3663 | 2 |
| ivtest | 2638 / 2638 | 2638 / 2638 | 2638 / 2638 | 273 |
| verilator | 2071 / 2071 | 2071 / 2071 | 2071 / 2071 | 344 |
| sv-tests | 1495 / 1495 | 1495 / 1495 | 1495 / 1495 | 2 |

**Changesets.**
1. **Collapse witnesses where collapse happens** (owner side note: three of the four new mixed cases only proved refusals).
   - The delta-collapse ctest has 13 cases; 8 collapse, each guarded by a `min_kept_<case>` floor:
     - collapsed neighbours of the refused cones: dc_observe_glitch 2, dc_regions 2;
     - selected/case assignments 2, numeric_std arithmetic 3, records 3, fan-out/fan-in across levels 5.
   - dc_attributes stays a kernel-wide refusal (`host_boundary_`). dc_sv_reader (VHDL cells sampled by an SV flop) is refused as `reader_sv`, an admission gap.
   - New tool `tools/collapse_fuzz.py FSIM DIR FIRST COUNT`: seeded random pure VHDL nets with an SV testbench, run collapse on / off / reference.
2. **S1 notify skip.** Generated stores read a per-slot fast-notify table (frame offsets 80/88/96: the slot's one partition target and that target's earliest reader position, partition-queued flags, running partition). They skip the notify helper where it would do nothing. Before the change, 15.5 M of 21.5 M schedules on the throughput fixture were "later in the running partition".
   - Throughput fixture: instructions 19.05 → 17.71 G, run ~947 → ~866 ms (−8.5%).
   - original_codec: instructions 24.82 → 23.67 G, run ~1207 → ~1136 ms (−6%).
3. **VHDL unchanged-write skip.** On mixed_codec, 17.3 M of the 25.3 M queued VHDL assignments went to an untouched slot whose field they left as it was, and `commit_writes` dropped them.
   - Generated `store_vhdl` now compares the field with the slot's current planes (Logic9 planes as `logic9_planes` builds them) and checks a per-slot round mark (`write_marks`/`write_round`, frame offsets 104/100). An unchanged assignment to an unmarked slot is not queued. Every queued write marks its slot, so a later write after a queued one is always queued (last write wins).
   - `store_vhdl` carries the slot's words and planes in `imm_a`/`imm_b`. `commit_writes` stores narrow fields inline.
   - Single-threaded kernels only: worker lanes queue without marks, so the marks are cleared when the pool starts. `FSIM_KERNEL_WRITE_SKIP=0` is a run-only switch.
   - mixed_codec: queued writes 25.3 → 8.1 M; skip on vs off (image restored in both) instructions 28.10 → 26.30 G, cycles −5.6%. Against `v4c56`: instructions 27.47 → 26.30 G, cycles −2.6%.
4. **Profile counters.** `FSIM_PROFILE_KERNEL` reports schedule outcomes (partition later/queued/enqueued, member schedules, fast-notify-eligible changes) and `commit_writes` counts (writes, unchanged, calls, touched).
5. **Leaner member fast path.** `run()` reads the worker lane once and sets the two-state flag only for two-state units.

Tried and reverted (no diff):
- inline first target in SlotNotify (−0.17%);
- a compact 16-byte slot-commit record for `write_slot_word` (−0.2%; `session-1029/s3lite-slot-commit-attempt.patch`);
- a single-word Logic9 decode fast path (decode time unchanged).

**Measurement note.** Every `FSIM_KERNEL_*`/`FSIM_STATIC_KERNEL_*` variable enters the kernel image identity unless `run_only_setting` lists it. An A/B with such a switch therefore rebuilds the kernel fresh: +0.75 G instructions on mixed_codec, mostly the collapse planner. The first write-skip A/B made that mistake; the numbers above are corrected.

**Phase 6 static scheduling closed** (plan `triage/phase6-static-scheduling-plan-1029.md`, section "Stage closure"):
- **Landed:** S1, V1, the VHDL unchanged-write skip, and S5 part 1.
- **S2 closed as measured.** C++ dispatch layers are ~9.5% of the throughput fixture's instructions; generated code is 58.7%. A generated settle loop still loads per-unit state; it belongs to the Phase 7 full-cycle decision.
- **S3 closed as measured** (−0.2%).
- **S4 closed as measured.** One partition per key, in place of one per connected component: +10% instructions, run ~907 → ~1015 ms.
- **S5 rest deferred with measurements.** mixed_codec setup ~190 ms: artifact decode ~81 ms, mostly container values; image ~66 ms. These are structural items.
- **S6 tried and reverted** (gate 1).
- **V2 closed as measured.** Collapse is worth about −13% of mixed_codec user cycles. The kernel's 2,440 dropped members are exactness refusals (assertions 545, integer range checks 222, dynamic part inserts 113, plus cascades). Collapsed members already make no rounds; delta-depth publication would admit only the planner's 79 reader-rejected members.
- **V3 closed as measured.** No corpus design has a delta-delayed clock.
- Reaching 2× Verilator needs the Phase 7 full-cycle structure (owner decision).

**D6 campaign `v4c57-g5`** (frozen `83f52168`, `tools/perf.sh`, 3 samples, CPU 9, ASLR off, xsim in the same session).
- Every simulate phase is at least 3.67× xsim (3.55× in `v4c56-g5`; mixed_codec simulate 1.831 → 1.780 s). original_codec simulate 1.884 → 1.831 s (4.04×); original_throughput 1.279 → 1.229 s.
- The geomean e2e is 3.67× (3.79× before), because elaborate grew: mixed_codec 6.14 → 6.85 s, original_throughput 3.29 → 3.54 s.
  - A quiet-host A/B of mixed_codec elaborate (planning forced) gives +0.4 s (+6%); the rest of the campaign's +0.7 s was host load after the sweeps.
  - Cold-tier codegen went 2,213 → 2,555 ms (+15%), templates 2,701 → 2,718. The cause is the inline per-store code this gate adds (the VHDL unchanged-write check, write marks, the notify skip).
  - **Follow-up:** emit these checks as one non-inlined helper per module and call it from each store, so compile cost no longer grows with the number of stores.

| Case | fsim e2e | xsim e2e | e2e × | fsim sim | xsim sim | sim × |
|---|---:|---:|---:|---:|---:|---:|
| original_codec | 10.960 | 28.764 | 2.62 | 1.831 | 7.395 | 4.04 |
| original_throughput | 5.042 | 15.920 | 3.16 | 1.229 | 7.495 | 6.10 |
| mixed_codec | 9.229 | 25.019 | 2.71 | 1.780 | 6.542 | 3.67 |
| mixed_throughput | 4.466 | 12.637 | 2.83 | 1.429 | 5.992 | 4.19 |
| codex_reference_mode0_frames1 | 2.162 | 9.328 | 4.31 | 0.126 | 3.785 | 30.01 |
| codex_reference_mode0_frames2 | 2.110 | 9.329 | 4.42 | 0.126 | 3.836 | 30.46 |
| codex_reference_mode1_frames1 | 2.161 | 10.030 | 4.64 | 0.126 | 3.836 | 30.38 |
| codex_reference_mode1_frames2 | 2.210 | 10.031 | 4.54 | 0.127 | 3.836 | 30.27 |
| codex_throughput_default | 2.362 | 10.031 | 4.25 | 0.277 | 3.936 | 14.23 |
| codex_throughput_direct_syndrome | 2.161 | 8.777 | 4.06 | 0.277 | 3.937 | 14.20 |

**Open with the owner:** the Phase 7 decision (full-cycle evaluation for 2× Verilator), `--max-deltas` with collapsed deltas, deleting the kept delta-collapse ctest workspaces, and more real mixed designs for the V gate.

### 2026-10-29 (night): Phase 6 second gate — cheaper kernel setup, fork-filter observation, mixed collapse witnesses (`28d3cc3f`, sweeps `v4c56`, `v4c56a`)

**Gate** (five changesets):
- ct4: 1090/1090 in all four variants (`session-1029/ct4-phase6b.log`).
- Normal sweep `v4c56` (frozen `28d3cc3f`): 0 losses against `b96x1` and against `v4c55` (skipping case11 and issue705, as before).
- AOT sweep `v4c56a`: 0 losses against `v4c55a`.
- Census `v4c56`: every planned case is admitted with `host=0`, with 0 hosted processes and 0 runs with interpreted>0. `kernel_deopts` (9 cases) is unchanged.
- Track V gate step (new): `session-1029/vgate/vgate.sh` on the frozen binary. mixed_codec (kept 4,155 of 6,595 planned) and mixed_throughput (kept 1,844 of 3,667), 8 levels each, are byte-identical with collapse on, with `FSIM_STATIC_KERNEL_DELTA_COLLAPSE=0` and on the reference scheduler (`FSIM_STATIC_KERNEL=0`).

| Suite | Passed / in scope (`v4c55`) | Passed / in scope (`v4c56`) | Passed / in scope (`v4c56a`) | Excluded |
|---|---:|---:|---:|---:|
| nvc | 1259 / 1259 | 1259 / 1259 | 1259 / 1259 | 223 |
| vhdl-compliance | 65 / 65 | 65 / 65 | 65 / 65 | 7 |
| vests | 3663 / 3663 | 3663 / 3663 | 3663 / 3663 | 2 |
| ivtest | 2638 / 2638 | 2638 / 2638 | 2638 / 2638 | 273 |
| verilator | 2071 / 2071 | 2071 / 2071 | 2071 / 2071 | 344 |
| sv-tests | 1495 / 1495 | 1495 / 1495 | 1495 / 1495 | 2 |

**Changesets.**
1. **Fork-filter observation.** `set_fork_spawn_filter(filter, observes_signals)`. The application's filter reads only the assertion-control state, so it passes false. The kernel, reference fork and SVA paths then skip `prepare_callback_observation`, which had materialized every kernel signal on each testbench fork. Throughput fixture run ~985 → ~950 ms; instructions 19.92 → 19.26 G.
2. **Lazy compiled bodies.** `StaticKernelRuntimeSpec::load_compiled_bodies` reads the persisted bodies payload only when the kernel builds fresh. original_codec setup ~405 → ~395 ms.
3. **Lazy member operations (S5 part 1).**
   - A restored image leaves `Member::operations()` lazy: copied from the process program on first use. It is eager for the host, conversions, specialized members, members with inlined calls (a new image field), and multi-threaded kernels.
   - The image records the host scan, so a restored kernel skips it.
   - original_codec setup ~395 → ~314 ms (operations 83 → 6 ms, host scan 12.5 → 0.04 ms); throughput fixture setup ~187 → ~152 ms.
4. **Mixed collapse evidence** (owner side note: the VHDL suites barely exercise collapse).
   - The delta-collapse ctest has 8 cases and compares each with the reference scheduler as well as with collapse off. New witnesses:
     - a glitch on an output port counted by an SV `always @(q)`;
     - `'EVENT`/`'LAST_VALUE` of a one-delta pulse;
     - a nine-level chain of GF(2⁴) cells (kept 9);
     - SV blocking and nonblocking stimulus in one time step, with VHDL reports.
   - Admission gap found, not closed. The planner's reader rule compares whole signals, so a generate chain over one array signal (cell i reads `stages(i)`, writes `stages(i+1)`) is refused as `reader_self`. mixed_codec has no such refusal (its 90 planner rejections are `reader_sv_thread` 66, `reader_vhdl_rejected` 13, `outputs_writers` 11).
5. **`OperationList::replace_sorted`.** The design-state decoder built each process's instance overrides one at a time, regrowing the override vector. Building it in one pass saves about 10 ms of original_codec setup.

Tried and reverted (no diff): a word-indexed ranged-reader list (`slot_changed_general` 2.7 → 7.2% self), and S6 known-value clones (guard cost above the gain; capped version +1% run; patch in `session-1029/s6-known-clones-attempt.patch`).

**D6 campaign `v4c56-g5`** (frozen `28d3cc3f`, `tools/perf.sh`, 3 samples, CPU 9, ASLR off, xsim in the same session). The geomean e2e is 3.79× (3.78× in `v4-d6-1029a`). Every simulate phase is at least 3.55× xsim (3.47× before). original_codec simulate 2.131 → 1.884 s (3.47× → 4.01×); original_throughput 1.480 → 1.279 s.

| Case | fsim e2e | xsim e2e | e2e × | fsim sim | xsim sim | sim × |
|---|---:|---:|---:|---:|---:|---:|
| original_codec | 10.916 | 29.723 | 2.72 | 1.884 | 7.550 | 4.01 |
| original_throughput | 4.842 | 15.819 | 3.27 | 1.279 | 7.497 | 5.86 |
| mixed_codec | 8.530 | 24.713 | 2.90 | 1.831 | 6.493 | 3.55 |
| mixed_throughput | 4.467 | 12.894 | 2.89 | 1.480 | 6.095 | 4.12 |
| codex_reference_mode0_frames1 | 2.164 | 9.588 | 4.43 | 0.127 | 3.889 | 30.56 |
| codex_reference_mode0_frames2 | 2.063 | 9.534 | 4.62 | 0.127 | 3.888 | 30.67 |
| codex_reference_mode1_frames1 | 2.162 | 10.037 | 4.64 | 0.127 | 3.888 | 30.67 |
| codex_reference_mode1_frames2 | 2.163 | 10.087 | 4.66 | 0.127 | 3.839 | 30.26 |
| codex_throughput_default | 2.263 | 10.035 | 4.43 | 0.276 | 3.937 | 14.24 |
| codex_throughput_direct_syndrome | 2.116 | 8.782 | 4.15 | 0.278 | 3.937 | 14.17 |

**Where setup and run stand** (original_codec, live tree):
- Setup ~610 ms: runtime-state decode ~213 ms, kernel image ~100 ms, interpreter population ~170 ms.
  - What remains are 10–40 ms items: hierarchy-path interning ~36 ms, container-value decode and copy ~40 ms, image `Member` field decode ~26 ms, driver registration ~36 ms.
  - Each needs a structural change: recording the interpreter's populated state (S5 stage 3) or lazy path names.
- Run: generated code is 37% of samples. The kernel's scheduling machinery is about 18%: `native_notify` 5.2%, `run` 2.6%, `schedule_target` 2.3%, `write_slot_word` 2.1%, `slot_changed_general` 1.4%, and the settle/partition loop. This is what S1 (inline notification) and S2 (generated settle loop) target.

### 2026-10-29 (late): Phase 6 first gate — wider VHDL delta collapse (V1), cheaper slot notification (`e0dbb3a6`, sweeps `v4c55`, `v4c55a`)

**Gate** (five changesets):
- ct4: 1090/1090 in all four variants (`session-1029/ct4-phase6a.log`).
- Normal sweep `v4c55` (frozen `e0dbb3a6`): 0 losses against `b96x1` and against `v4c54` (skipping case11 and issue705, as before).
- AOT sweep `v4c55a`: 0 losses against `v4c54a`.
- Census `v4c55`: every planned case is admitted with `host=0`, with 0 hosted processes and 0 runs with interpreted>0. `kernel_deopts` (9 cases) is unchanged.

| Suite | Passed / in scope (`v4c54`) | Passed / in scope (`v4c55`) | Passed / in scope (`v4c55a`) | Excluded |
|---|---:|---:|---:|---:|
| nvc | 1259 / 1259 | 1259 / 1259 | 1259 / 1259 | 223 |
| vhdl-compliance | 65 / 65 | 65 / 65 | 65 / 65 | 7 |
| vests | 3663 / 3663 | 3663 / 3663 | 3663 / 3663 | 2 |
| ivtest | 2638 / 2638 | 2638 / 2638 | 2638 / 2638 | 273 |
| verilator | 2071 / 2071 | 2071 / 2071 | 2071 / 2071 | 344 |
| sv-tests | 1495 / 1495 | 1495 / 1495 | 1495 / 1495 | 2 |

**V1: VHDL delta-collapse admission** (plan `.local-artifacts/v4-migration/triage/phase6-static-scheduling-plan-1029.md`, track V; exact only).
- The planner admits slice drivers: VHDL co-writers of disjoint regions of one signal.
- It follows live driver wirings and wirings to their readers, recursively, when the targets are owned, unobserved and not host-touched. Conversions are not followed, because a conversion function may check, assert or report, and would then no longer see the source's intermediate values.
- `collapse_impurity` was rewritten around a CFG with calls expanded per context; recursion is refused. It computes liveness, must-assign, postdominators and control dependence. A data/controlled taint decides what must be static: integer operations and checks, strict selections, and the exits of every loop, nested ones included (recursive SCC decomposition). Assertions still need a constant-true condition.
- `run_collapsed` checks that no collapsed member is woken below its writer's level.
- The collapse plan is stored in the kernel image after the build's state, so a restored kernel skips the analysis. On mixed_codec the finish stage drops from 56 ms to 0.1 ms.
- mixed_codec: the planner admits 553 → 6,595 members, and the kernel keeps 335 → 4,155 in 8 levels.
  - The output is byte-identical to the reference scheduler (`FSIM_STATIC_KERNEL=0`). With `FSIM_KERNEL_VERIFY=1` the run reports 0 mismatches.
  - Remaining drops: assertion 545 (numeric_std metavalue checks), integer_data 222, dynamic_part_insert 113, `op 52` 16.
  - Run time ~1,617 → ~1,567 ms (−3%). V1 removes no delta round; V2 is where rounds disappear.
- New ctest `fsim.application.static-kernel-delta-collapse` compares collapse on against off. Its witnesses:
  - a reported glitch;
  - a fatal range check fed by a 72-bit in-place selection;
  - a static GF(2⁴) multiplier with slice drivers (kept 9), which also runs restored from an AOT snapshot;
  - a data-dependent inner loop, which is refused.
- An independent review of the time-zero and staticness argument found three holes; all are fixed: conversions, nested loop exits, and slice co-writers that must be VHDL. The `--max-deltas` question (collapsed deltas are not counted toward the limit; this has been so since `11dc5c30`) is open with the owner.

**Slot notification.** `FSIM_PROFILE_KERNEL_SLOTS` now reports slot changes by why their slot takes the general path. On the Verilog throughput fixture, 17.1 M of 19.8 M changes were on "several writers" slots: bit-sliced continuous assigns in generate loops, whose writers are disjoint.
- `Slot::tracks_writer` replaces `single_writer`. Publish and materialize commit disjoint writers' regions separately and never read the last writer, so those slots no longer record one or take the general path. This covers `native_notify`, `write_slot_word` and VHDL `commit_writes`.
- The run's last writer (overlapping or unknown writers, such as procedural writes to variables) is kept in a compact `last_writer_` array, recorded on the notify fast path.
- Throughput fixture simulate: user instructions 21.96 G → 19.92 G (−9.3%) and cycles −10% against `v4c54`; run ~1,121 → ~985 ms. mixed_codec run −2%. Outputs are identical.
- S1 (inline dirty marking in generated code) is re-estimated at 2–3% of run. Templates bind slots at run time, so the remaining cost is dependent table loads. S1 moves behind S3 and S2.

**`FSIM_KERNEL_VERIFY` reports.** The reference replay re-emitted every report and non-failure assertion of the compiled run, so mixed_codec printed 25,370 metavalue warnings instead of 12,872. The replay now emits none; a failure still stops the run. The verify transcript now equals the normal run's.

**Setup measurements** (throughput fixture, restored image):
- `static-kernel-image-stage`: decode 43 ms, operation expansion 39 ms.
- `static-kernel-image fields`: `members_` 6.9 MB and `partitions_` 7.5 MB of 17.5 MB.
- The 2,525 compiled bodies are 2,520 distinct, so deduplication cannot help. Raw instruction encoding would save about 20 ms.
- Lazy member operations (S5) is the cut that matters, but `member.operations` has about 166 uses.

### 2026-10-29: D6 standing, SystemVerilog process-template memory aliasing (`5e1bfc1a`), kernel image stage 1b (`dc17e9b0`), MT and Verilator measurements (sweeps `v4c54`, `v4c54a`)

**Gate** (owner, 2026-10-29: gate these two changesets now, as an exception to the five-changeset rule, because one is a correctness fix).
- ct4: 1089/1089 in all four variants (`session-1029/ct4-1b-svfix.log`).
- Normal sweep `v4c54` (frozen `5e1bfc1a`): 0 losses against `b96x1` (skipping case11 and issue705, as before).
- AOT sweep `v4c54a`: 0 losses against `v4c53a`. 7,562 simulates restored an image (4,486 in `v4c53a`); the new ones are the VHDL and mixed kernels.
- Census `v4c54`: every planned case is admitted with `host=0`, with 0 hosted processes and 0 runs with interpreted>0. `kernel_deopts` (9 cases) is unchanged.

| Suite | Passed / in scope (`v4c53`) | Passed / in scope (`v4c54`) | Passed / in scope (`v4c54a`) | Excluded |
|---|---:|---:|---:|---:|
| nvc | 1259 / 1259 | 1259 / 1259 | 1259 / 1259 | 223 |
| vhdl-compliance | 65 / 65 | 65 / 65 | 65 / 65 | 7 |
| vests | 3663 / 3663 | 3663 / 3663 | 3663 / 3663 | 2 |
| ivtest | 2638 / 2638 | 2638 / 2638 | 2638 / 2638 | 273 |
| verilator | 2071 / 2071 | 2071 / 2071 | 2071 / 2071 | 344 |
| sv-tests | 1495 / 1495 | 1495 / 1495 | 1495 / 1495 | 2 |

**D6 campaign `v4-d6-1029a`** (frozen `v4c53` = `b80af3fb`, `tools/perf.sh`, 3 samples, CPU 9, ASLR off, xsim in the same session). The geomean e2e is 3.78× (3.19× in `v4-g5-1026b`). Every simulate phase is at least 3.47× xsim; the thinnest was 3.12×.

| Case | fsim e2e | xsim e2e | e2e × | fsim sim | xsim sim | sim × |
|---|---:|---:|---:|---:|---:|---:|
| original_codec | 10.612 | 28.510 | 2.69 | 2.131 | 7.398 | 3.47 |
| original_throughput | 5.043 | 16.022 | 3.18 | 1.480 | 7.446 | 5.03 |
| mixed_codec | 8.780 | 24.523 | 2.79 | 1.880 | 6.544 | 3.48 |
| mixed_throughput | 4.370 | 12.689 | 2.90 | 1.480 | 5.993 | 4.05 |
| codex_reference_mode0_frames1 | 2.060 | 9.583 | 4.65 | 0.127 | 3.837 | 30.27 |
| codex_reference_mode0_frames2 | 2.167 | 9.634 | 4.45 | 0.127 | 3.887 | 30.57 |
| codex_reference_mode1_frames1 | 2.061 | 9.781 | 4.75 | 0.125 | 3.835 | 30.61 |
| codex_reference_mode1_frames2 | 2.112 | 9.886 | 4.68 | 0.126 | 3.786 | 29.96 |
| codex_throughput_default | 2.211 | 9.732 | 4.40 | 0.277 | 3.887 | 14.03 |
| codex_throughput_direct_syndrome | 2.010 | 8.624 | 4.29 | 0.277 | 3.886 | 14.03 |

original_codec simulate on the live tree (quiet host): load 309 ms (decode 221), create_simulation_interpreter 406 ms (image restore 168, populate_interpreter ~176), run 1390 ms. Storing each compiled body once in the image was tried and reverted: the image grew from 37.13 to 37.15 MB, because member bodies already differ per instance.

**SystemVerilog process templates aliased per-instance memories** (`5e1bfc1a`). The 8-core PicoRV32 SoC compiled with `--lang systemverilog` trapped at cycle 156 on both engines. xsim `-sv` runs it to the reference (1,735,536 cycles, checksum `43a243a2`).
- **Effect.** With two or more instances of a module whose `always` writes an element of the module's unpacked array, every instance wrote the first instance's array.
- **Cause.** `remember_systemverilog_process_template` checked a process only through `remap_template_operations`, which visits the signal-operation kinds in its filter. `WriteContainerObjectElement` (and any other operation naming a design container object) was never checked, so it was cached and replayed unchanged into the other instances.
- **Scope.** The cache serves only SystemVerilog source, so Verilog-mode compiles were unaffected. The bug is present in `b96x`, so the sweeps against `b96x1` could not see it.
- **Fix.** Every operation must pass `remap_concurrent_operation` at remember time, as the SV concurrent and VHDL template caches already require. New test: `test_container_write_template_remains_uncached` (ctest `fsim.elaboration`).
- **Validation.**
  - the SoC in SV mode now matches xsim `-sv`;
  - sampled caserun `svfix1`: 774/774 against `b96x1`;
  - VHDL AOT sample `kimgv2` (stage 1b and this fix): 610/610 sampled against `d6v`, 377 restores;
  - codec outputs are identical, and original_codec elaborate time is unchanged (8.9–9.0 s).

**Kernel image stage 1b** (`dc17e9b0`, VHDL and mixed kernels) is described in `.local-artifacts/v4-migration/triage/kernel-image-plan-1029.md`.

**MT on the 8-core SoC** (Verilog compile, live tree):
- t1 22.9 s, t4 14.2 s, t8 12.1 s; output identical.
- Stats at t8: triggered dispatches 4.7 s wall plus 0.9 s serial replay; domain commit and settle 5.3 s wall against a 4.1 s critical path.
- `FSIM_KERNEL_MT_TRACE`: one dispatch takes ~7,950 TSC ticks. Lanes end at ~5,000 on average but the latest at ~7,700, so per-cycle imbalance (max of 8 noisy lanes) is the main overhead, about 3 s.
- Restricting the run to one logical CPU per core changes nothing (11.79 s against 11.87 s).
- Fusing triggered, commit and settle into one dispatch per edge would average that imbalance. It is exact only if nothing else in the time step touches the domain: a static closure proof, or speculation with rollback. A lighter variant, lanes spinning on a go flag in place of the second dispatch, saves only a wake per cycle (~3–5%).

**Verilator clause (Phase 6)** on the Verilog throughput round-2 fixture:
- Verilator 5.052 (`--binary --timing -O3 --x-assign fast --x-initial fast`, `-O2 -march=native`): build 28 s, run 0.31 s.
- fsim simulate: 1.48–1.53 s, of which load 145 ms, setup 193 ms and run 1.12 s. The ratios are 4.8× for the phase and 3.6× for the run (8.8× and 5.5× on 2026-10-07).
- The 13 `THRU`/`STIM_SUMMARY` lines are identical; two instances print in the other order within one time step.
- Profile: generated code 41% (~0.61 s, already ~2× Verilator's whole run); kernel event runtime ~25% (notify 6.3%, slot changes 8.7%, slot writes 3%, scheduling ~4%).
- Reaching 2× needs the plan's static scheduling of synthesizable logic (cycle-based evaluation, no per-change notify) and tighter generated code. It cannot be reached by trimming.

### 2026-10-29: kernel image, stage 1 — persisted static-kernel state for SystemVerilog kernels (`b80af3fb`, sweeps `v4c53` and `v4c53a`)

**`b80af3fb`** (plan `.local-artifacts/v4-migration/triage/kernel-image-plan-1029.md`)
- `elaborate --aot` records the state the StaticKernel constructor builds before its native code as a fifth persisted plan slot, `image`. That state covers slots, arena, families, containers, inputs, members with their compiled bodies, levels and partitions. `simulate` restores it instead of building it.
- On restore, the member operations are expanded again from the programs, with calls inlined as before. The native container view is rebuilt, and the region-host side effect is replayed.
- The key is `static_kernel_image_identity`: the format, the constructor and compiler builds, and every `FSIM_KERNEL_*`/`FSIM_STATIC_KERNEL_*` setting except the run-only ones. The image also carries a digest of the specification it was made for.
- Under `FSIM_VERIFY_ARTIFACT=1`, simulate builds the kernel fresh and requires the image it makes to equal the stored one; a mismatch raises FSIM-ART-0014.
- Stage 1 scope: SystemVerilog kernels without hosted processes, debug points or reference-format registers. Every other kernel builds as before.
- The constructor splits into `build_fresh` and the common remainder. The codec is `simir_static_kernel_image.cpp`, generic over `boost::pfr` aggregates on top of BodyWriter/BodyReader varints.
- `FSIM_PROFILE_PHASES` reports `static-kernel-image record|restore=OUTCOME`. `FSIM_KERNEL_IMAGE_REQUIRED=1` (tests) turns a missed restore into an error.
- New ctest `fsim.application.static-kernel-image`: six CLI fixtures, each simulated for a reference, then restored (with the image required), then verified.

**Measurements** (original_codec simulate, CPU 9, `setarch -R`, loaded host):
- 28.73 G → 28.30 G `instructions:u`, about −125 ms task-clock; the output is identical.
- The image is 37.2 MB, and restoring it takes ~191 ms. About 40% of that is re-expanding operations and about 35% is decoding members.

**Validation.**
- ct4: 1089/1089 in all four variants, after adding the new files to the source-package manifest.
- Sampled AOT caserun `kimg3`: 774/774 against `v4c52a`; 569 images recorded and 502 restored. The misses are VPI cases, whose access plan differs, and cases that only elaborate.
- Normal sweep `v4c53` (frozen `b80af3fb`): 0 losses against `b96x1` and `v4c52`, and the table equals v4c52's.
- AOT sweep `v4c53a` (`FSIM_SWEEP_AOT=1`) against the AOT baseline `v4c52a` (v4c52, which equals v4c52 case by case): 0 losses. 4,486 simulates restored an image.
- Census `v4c53`: every planned case is admitted with `host=0`, with 0 hosted processes and 0 runs with interpreted>0. `kernel_deopts` (9 cases) is unchanged.

**Next.** Stage 1b (owner, 2026-10-29): VHDL and mixed-language kernels. It is measured first on mixed_codec, where about 114 ms of the setup comes before the capture point.

### 2026-10-29: simulate setup and notify trims for the D6 margin (`69edb8aa`, sweep `v4c52`)

original_codec has the thinnest D6 margin: its simulate phase was 3.12× xsim's (~7.27 s). Profile of v4c51's simulate (2.33 s, 28.83 G `instructions:u`, CPU 9, `setarch -R`):
- load 348 ms, of which the runtime-artifact decode is 247;
- `create_simulation_interpreter` 606 ms, of which the StaticKernel constructor is ≈355 and `populate_interpreter` ≈172;
- run 1567 ms. About 20% of the run is bookkeeping: 16 M slot changes, 15 M notifies and 24 M schedules.

**`69edb8aa`** (five trims, all exact)
- The constructor expands member operations with `expanded_ref` into scratch storage and holds the register value kinds by reference.
- `forward_partition_stores` uses flat slot and register vectors. Partitions reserve their storage, and members are moved into place. `compile_members` decodes restored bodies in place.
- `record_sampled_dependencies` uses cached `OperationBodyKinds::sampled_reads`.
- Artifact decode: leaf scalars are read directly, integral vectors in bulk, and single-word Logic4 values come from their planes. `InternedString::intern` takes a `string_view` and an optional owned string.
- New `schedule_target_serial`: the leader-only path for pending partition and comb/seq targets, used without profiling. `native_notify` and `native_notify_field` have a fast path for non-general slots without a worker lane.

**Measurements** (original_codec simulate, d6probe): 28.83 G → 28.73 G instructions; 2.35–2.41 s → 2.26–2.27 s, ≈3.2× xsim. The output is byte-identical.

**Validation.**
- 116 targeted ctests; sampled caseruns `d6v` (equal to the v4c50 sample) and `d6s2` (774/774 vs `b96x1`).
- ct4: 1088/1088 in all four variants.
- Sweep `v4c52` (frozen `69edb8aa`) vs `b96x1`: 0 losses. The only non-passing cases are the out-of-scope skips nvc `case11` and `issue705`. The table equals v4c51's.

| Suite | Passed / in scope | Excluded |
|---|---:|---:|
| nvc | 1259 / 1259 | 223 |
| vhdl-compliance | 65 / 65 | 7 |
| vests | 3663 / 3663 | 2 |
| ivtest | 2638 / 2638 | 273 |
| verilator | 2071 / 2071 | 344 |
| sv-tests | 1495 / 1495 | 2 |

- Census `v4c52`: every planned case is admitted with `host=0`, with 0 hosted processes and 0 runs with interpreted>0. `specialize_folding` (177 cases) and `kernel_deopts` (9) are unchanged.

**Next.** Persist the constructor's finished state as a kernel image (plan `.local-artifacts/v4-migration/triage/kernel-image-plan-1029.md`, stage 1). The gate for that change adds a six-suite sweep with `--aot` elaboration (`FSIM_SWEEP_AOT=1` in the sweep wrapper), because plain sweeps elaborate with `--no-aot` and never restore a persisted slot. Its baseline is `v4c52a`.

### 2026-10-29: version 2026.0, efficiency audit G2–G6 — elaboration scans, replay, planner, inner loops, codegen (`d886cfb8`, `d430ace1`, sweep `v4c51`)

**Branches and version.** Work moved from `codex/v3` to `staging` (`main` created at the same commit, both pushed; the old `codex/*` branches are deleted). **`d886cfb8`** sets the version to 2026.0: `fsim --version` prints `fsim 2026.0 (C API 1)`, the libraries are `.so.2026.0`, and the packaging records and version-identity checks accept a two-part version.

**`d430ace1`** (audit batches G2–G6; report `.local-artifacts/v4-migration/triage/efficiency-audit-1029.md`)
- **G2, elaboration scans.**
  - `collect_vhdl_expressions` walks the per-unit index and stops early.
  - The specialization replacement vectors are copy-on-write (`detail::SharedRecords<T>`).
  - The VHDL template-call scan is driven by units, and the package pairing is computed once per builder.
  - VHDL HIR type validation shares one `ValidationFacts` per design.
  - Container aliases get a lazy position index, rebuilt after hierarchy resolution erases entries.
  - Generate declarations are passed lazily and memoized per unit.
- **G3, replay and lowering.**
  - SV and VHDL template replay share `remap_template_operations`.
  - Lowering caches the debug scope and the last runtime source location.
  - The renumber pass uses a prefix map.
  - The region graph and per-instance callable bodies are released as soon as planning is done.
  - Subtype caches are shared and the name cache is kept across processes.
  - Smaller fixes: an index for specialization paths, `getenv` read once, stamped visit marks, and decimal appends for callable keys.
- **G4, planner.**
  - `OperationList::expanded_ref` expands into reused scratch storage instead of a copy.
  - The planner's tests that only need types no longer build values, and the region view is hoisted out of loops.
  - Driver regions are stored flat, with a `driver_positions` index and lazy element signals.
  - Successors are deduplicated, `target_at` is indexed, and SCC storage is flat.
- **G5, kernel and runtime inner loops.**
  - The queue drains reuse spare buffers (`QueueDrain<T>`).
  - Packed-range change checks compare a 16-word inline `WordSnapshot`.
  - Waiters are compacted in place, and threads are reset field by field.
  - The host checks container-aggregate aliases only when the design has them.
  - Driver updates are indexed.
- **G6, code generation.**
  - The static-kernel object cache sweeps entries it did not use.
  - Resume points are tracked in a set.
  - LLVM value names are discarded unless `FSIM_STATIC_KERNEL_DUMP_IR` is set.
  - The host identity for the codegen key is detected once.
  - Chunks are copied only when the cache stores them.
- **Deferred.** These items are deferred or rejected:
  - #3 (does not fire: `uncached_access=0`).
  - #23 (not exact with a moderate change).
  - #20 lean dormant slots.
  - Restarting `plan_for`.
  - Resolving `register_driver` once (unsafe).
  - The `template_key` memo (unsafe).

**Measurements** (mixed_codec, `instructions:u`, single run each):
- Elaboration without AOT: 32.46 G (v4c50) → 31.79 G after G2 → 31.65 G after G3/G4.
- AOT elaboration: 68.42 G / 9.77 s task-clock (v4c50) → 67.23 G / 8.89 s (v4c51).
- Simulate: 28.45 G → 28.41 G. The simulation output is byte-identical.

**Validation.**
- Each batch ran its targeted ctest (481, 490 and 660 tests for G2, G3 and G4, plus 92 under strict). Each batch also ran sampled VHDL and SV caseruns (623 and 774 cases), and their results equal v4c50's.
- The first ct4 run was 1085/1088 in all four variants. The three failures were pin drift: AST-lifetime tokens, the version regex in deterministic artifacts, and a literal-width anchor. After those were fixed, the closure-audit digest was updated. All 125 governance and audit tests then pass. The owner waived a full ct4 re-run on the final state.
- Sweep `v4c51` (frozen `d430ace1`) vs `b96x1`: 0 losses. The only non-passing cases are nvc `case11` and `issue705`, which are out-of-scope skips. The table equals v4c50's.

| Suite | Passed / in scope | Excluded |
|---|---:|---:|
| nvc | 1259 / 1259 | 223 |
| vhdl-compliance | 65 / 65 | 7 |
| vests | 3663 / 3663 | 2 |
| ivtest | 2638 / 2638 | 273 |
| verilator | 2071 / 2071 | 344 |
| sv-tests | 1495 / 1495 | 2 |

- Census `v4c51`:
  - every planned case is admitted with `host=0`;
  - 0 hosted processes;
  - 0 runs with interpreted>0.
  - `specialize_folding` (177 cases) and `kernel_deopts` (9 cases) are unchanged.

### 2026-10-29: efficiency audit G1 — load/publish trust and copies, persisted class specializations (`c717aeb8`, sweep `v4c50`)

**`c717aeb8`** (three earlier changesets plus audit batch G1; audit report `.local-artifacts/v4-migration/triage/efficiency-audit-1029.md`)
- **Earlier changesets.**
  - `wide_part_insert` checks its range; new ctest `fsim.application.static-kernel-vhdl-generic-wide` (FSIM_KERNEL_WIDE_MASK=0) runs the generic wide path.
  - `KOp::step` is a chain of successor branches instead of a switch.
  - Publish moves its payloads instead of copying them.
- **Publish (#4, #12, 2.10).**
  - The runtime encoder consumes the elaborated design (`take_artifact_state`) and moves the owned runtime state.
  - Both encoders bind to the canonical hierarchy digest instead of re-encoding the path table.
  - The mailbox, package-startup and HIR-state validations of freshly elaborated data run only under `FSIM_VERIFY_ARTIFACT=1` (`TrustedArtifactLoad::verify_requested`); ctest covers them.
- **Compiled-HIR bundle (#5).** One-pass `FSIMCHIR` writer, `string_view` decode, and the semantic model is serialized from a records view instead of a copy.
- **Load (#6).** The checks the checksum already covers are trust-gated, and signal names resolve straight into `signal_by_path_`.
- **Packed values (#13).** `PackedLogic4` is stored as width plus raw word planes instead of one character per bit (runtime schema 91, bodies magic `v5`).
- **Object cache (#14).** The kernel payload is read once into an uninitialized buffer (`ObjectCachePayload`), shared as a view, and the restored buffers are released once the kernel is built.
- **Class specializations persisted.**
  - The SystemVerilog class specializations travel as payload `sv-classes` (`FSIMSVCS` schema 1, design format 15).
  - Simulate no longer re-runs `specialize_classes` at load. Under `FSIM_VERIFY_ARTIFACT=1` it recomputes them and compares bytes (FSIM-ART-0014 on a difference).
  - UVM sv-tests `design_artifact_load` median: 1064 → 424 ms (61 cases).

**Validation.**
- Targeted ctest (140 artifact, codec, kernel and governance tests) passes normally and under `FSIM_VERIFY_ARTIFACT=1`. An SV caserun under verify mode shows the stored specializations equal to the recompute.
- ct4: 1088/1088 in all four variants.
- Sweep `v4c50` (frozen `e0b294bd`, rebased as `c717aeb8` onto `aadf5071`) has 0 losses vs `b96x1`. The table equals v4c49's.

| Suite | Passed / in scope | Excluded |
|---|---:|---:|
| nvc | 1259 / 1259 | 223 |
| vhdl-compliance | 65 / 65 | 7 |
| vests | 3663 / 3663 | 2 |
| ivtest | 2638 / 2638 | 273 |
| verilator | 2071 / 2071 | 344 |
| sv-tests | 1495 / 1495 | 2 |

- Census `v4c50`:
  - every planned case is admitted with `host=0`;
  - 0 hosted processes;
  - 0 runs with interpreted>0.
  - `specialize_folding` (177 cases) and `kernel_deopts` (9 cases) are unchanged.
- Audit #3 (access types switching off the VHDL subtype memos) does not fire on the benchmark designs: mixed_codec elaboration shows `uncached_access=0` (332k hits, 73k misses). Parked; it can only matter for large VHDL designs that link `std.textio`.

### 2026-10-29: hosted processes at zero — nine-valued SV registers, exact family access, unroll nest bound (`baa27c0a`, sweep `v4c49`)

**`baa27c0a`** (changesets 49–51)
- **SystemVerilog members with nine-valued registers.**
  - A Verilog process that reads a VHDL std_logic port holds nine-valued values in its registers.
  - Its registers now take each value in its kind, as the reference's do (`Impl::register_value_kind`). `Member::register_kinds` is filled whenever a register is not Logic4.
  - Such members run on the operation tier (`not_compiled: register_kinds`).
  - The planner's behavioral `register_kind` refusal is gone.
- **Signal alias families take host access where it is exact.**
  - `never_sole_writer(signal)` holds when a leaf or proxy could never be a sole-writer input. That is the case when:
    - the design forces;
    - a foreign library is attached;
    - the resolution is not one driver's value;
    - there are no writers, several writers, or strength drivers.
  - `host_family_ok` requires this for the proxy and every leaf. The leaves and proxies of host-accessed objects become `container_aliased`.
  - This is the exact form of the rule reverted in `5f04a717`. `fsim.application.static-kernel` (observe-all) passes.
- **Unroll nest bound.**
  - A constant-bound `for` or `repeat` loop is unrolled only while the copies of its body stay within the 256 bound. The count includes the unrolled loops around it (`hir_unrolled_copies_`). A longer nest runs at run time, as a single long loop already did (IEEE 1800-2023 12.7.1).
  - In verilator `t_dpi_open_elem`, 5×7×9 nests made one 285k-op initial process. Its code generation took 10.7 s.
  - Now the process has 51k ops, and simulate takes 1.66 s instead of 11.2 s.

**Validation.**
- Caseruns had 0 losses:
  - c78s: ivtest, sv-tests and verilator whole, 6195 cases, no hosted rows;
  - the family and nine-valued cases.
- ct4: 1087/1087 in all four variants.
- Sweep `v4c49` (frozen `baa27c0a`) has 0 losses vs `b96x1`.

| Suite | Passed / in scope | Excluded |
|---|---:|---:|
| nvc | 1259 / 1259 | 223 |
| vhdl-compliance | 65 / 65 | 7 |
| vests | 3663 / 3663 | 2 |
| ivtest | 2638 / 2638 | 273 |
| verilator | 2071 / 2071 | 344 |
| sv-tests | 1495 / 1495 | 2 |

- Census `v4c49`:
  - every planned case is admitted with `host=0`;
  - 0 hosted processes (v4c48 8);
  - 0 runs with interpreted>0.
  - Build-time `specialize_folding` (177 cases) and exact-mode `kernel_deopts` (9 cases) do not run the reference evaluator.
- **G3 is met.**

**G5 performance** (frozen `v4c49`, quiet host).
- **(a) Campaign `v4c49-g5`** (10 cases, 3 samples each). The D6 criteria hold:
  - the end-to-end geomean over xsim is 3.68× (v4c48 3.66×);
  - every simulate is ≥3× `xsim -R` (native setup and simulation).

| Case | Simulate × xsim | End-to-end × xsim |
|---|---:|---:|
| original_codec | 3.12 | 2.59 |
| mixed_codec | 3.53 | 2.72 |
| mixed_throughput | 4.05 | 2.88 |
| original_throughput | 4.66 | 3.00 |
| codex_throughput_default | 14.25 | 4.46 |
| codex_throughput_direct_syndrome | 14.40 | 4.16 |
| codex_reference (4 cases) | 30.4–31.7 | 4.41–4.55 |

- **(b) rs-suite against b96x** (B96 close; pinned to one CPU, two repetitions).
  - Elaboration instructions and CPU are lower on every testbench in both languages. Examples:
    - rs_codec_tb VHDL 38.5→27.9 G instructions, 3.65→2.75 s;
    - rs_symsize_tb Verilog 136.4→33.0 G, 7.77→3.33 s;
    - rs_param_tb VHDL 123.1→88.7 G, 12.7→9.5 s.
  - Frontend compile instructions are 5–7% lower, and CPU is equal within noise. The largest difference is rs_tbs, +0.04 s on 0.54 s with fewer instructions.
  - Peak RSS is mixed: rs_codec_tb Verilog is 1184→1273 MB, as at v4c48, and rs_param_tb Verilog is 2911→2720 MB.
  - The rc=1 rows (rs_decoder_tb VHDL, rs_param_tb Verilog) fail the same way on both binaries; these are known workload issues.

**Migration status.** All gates of the definition of done (HANDOFF §2) are met:

| Gate | Status |
|---|---|
| G1 | v4 is the default engine, `--engine compiled` is an alias of v4, and the legacy JIT is deleted |
| G2 | 0 losses vs `b96x1` |
| G3 | `host=0` and 0 hosted processes everywhere |
| G4 | ctest 1087/1087 in all four variants |
| G5 | Both performance checks hold |

### 2026-10-29: hosted kinds into the kernel — region-written objects, VHPI calls, VHDL host containers (`5f04a717`, sweep `v4c48`)

**`5f04a717`** (six changesets)
- **Region members' object writes.**
  - An object a region member writes takes host access in the next plan.
  - So does a slice view and its root. A slice view read or written through the host marks its root's aliased signals as host signals.
- **Region delays.** A region member's `#0` resumes in the Inactive region. A region `WaitFor` is refused only in Postponed.
- **`$set_coverage_db_name` and `$load_coverage_db`** (IEEE 1800-2023 20.14) through the host's coverage database hook.
- **VHDL foreign subprograms** (IEEE 1076-2019 20.2.1.2, VHPI) from kernel members, through `run_class_operation`.
- **VHDL host containers.**
  - VHDL members reach host objects through reference-format registers, as SystemVerilog members do. Examples are access values (5.4) and protected-type state.
  - The rebuild of a member's container uses without its host objects is shared (`host_object_uses`).
- **Reference-format registers by need.**
  - A member holds in reference format every container register the arena cannot: one of another type, or one with nine-valued elements (std_ulogic arrays, 16.7).
  - `static_kernel_dynamic_container_registers` loses `by_type` and takes a `nine_valued` predicate. The planner and the kernel pass the same one.
- **Tried and reverted:** host access for every signal alias family (an unpacked net array whose elements are signals, 1800-2023 7.4).
  - ct4 failed in `fsim.application.static-kernel` (observe-all mode). A host-read family's leaves lose the kernel's sole-writer mirroring (`container_aliased`), so the element assigns' delta order changed.
  - The exact rule is in the next changesets (below).

**Validation.**
- Caseruns had 0 losses: c73a (70 hosted and VHPI cases), c74w (nvc, vests and vhdl-compliance whole) and c76a.
- ct4: 1087/1087 in all four variants, after the family revert.
- Sweep `v4c48` (frozen `5f04a717`) has 0 losses vs `b96x1`. nvc `case11` and `issue705` are exclusions.

| Suite | Passed / in scope | Excluded |
|---|---:|---:|
| nvc | 1259 / 1259 | 223 |
| vhdl-compliance | 65 / 65 | 7 |
| vests | 3663 / 3663 | 2 |
| ivtest | 2638 / 2638 | 273 |
| verilator | 2071 / 2071 | 344 |
| sv-tests | 1495 / 1495 | 2 |

- Hosted processes in the sweep: 8 in 5 cases (v4c47 60).
  - 6 are `container_unowned` (net-array families: ivtest `array_lval_select4a` and `pr1703346`, verilator `t_forceable_array_cycle`).
  - 2 are `behavioral_register_kind` (nvc `vlog1` and `issue1285`: a Verilog process reading a VHDL std_logic port).

**Next** (built, uncommitted).
- **SystemVerilog members with nine-valued registers.**
  - Their registers take each value in its kind, as the reference's do (`Impl::register_value_kind`). The kernel's coercion sites already key on `Member::register_kinds`.
  - They run on the operation tier.
- **Family host access where it is exact** (`host_family_ok`).
  - Allowed only when no leaf or proxy could be a sole-writer input: the design forces, a foreign library is attached, the resolution is not one driver's value, or there are several or strength drivers.
  - Family leaves and proxies of host-accessed objects are `container_aliased`.
  - This admits all three family cases, and `fsim.application.static-kernel` passes.

### 2026-10-29: hosted kinds into the kernel — yield, deposits, isolated forks, nonblocking objects, coverage (`16555bc5`, sweep `v4c47`)

**`16555bc5`** (six changesets)
- **`Yield` and host deposits.**
  - A yielding kernel thread resumes in the next delta.
  - A host deposit (`Interpreter::deposit_signal`, class-heap changes, VPI) reaches kernel readers from the next delta.
  - **Fix:** a deferred deposit asks for the host's next delta again on every scan that keeps it. A request made while the host process was already queued was dropped, which stalled the UVM flow.
- **Region members:**
  - they may write private arrays (`ContainerWrite`);
  - `WaitRegion` counts the start activation as the active region;
  - NBA and Re-NBA `WaitRegion`, `Assert` and `RuntimeStringFormat` run in the kernel.
- **Nonblocking string and whole-array writes** (10.4.2).
  - A string write is a host NBA task in the writer's region.
  - A whole-array write becomes one pending element write per element.
  - The planner's write-back rule now excludes nonblocking writes, so the `dynamic_container_nonblocking` rule is gone.
- **`EventAlias`** (15.5.5), port-segment forces and empty forks.
  - The alias code is shared with the reference (`Impl::alias_event`).
  - The kernel's `Fork` consults the host's spawn filter.
- **Forks with an isolated register frame** (9.3.2, automatic variables of each child).
  - Members that use them run on the operation tier.
  - Each child thread owns a copy of the frame. It is loaded when the thread runs and stored when it parks.
  - **Kernel children are visible to the host:** `design_process`, `dynamic_process_root` and `kill_dynamic_processes` consult the kernel's child-thread table. The assertion engine's pending attempts (`eventually` properties) are keyed by the child process; without this, ct4 failed in `fsim.application.assertions`.
- **Coverage and `$system`** (19, 20.14).
  - Covers sampling, queries, control, coverage-object access and `SystemCommand`.
  - `Impl::run_coverage_control` and `Impl::run_coverage_access` are shared with the reference.
- **Region graph:** a slice alias takes its root's completeness and bindings.

**Validation.**
- Caseruns had 0 losses:
  - c66u (110), c67a (1,241, the c65 list), c68h (163) and c69a (360 assertion, fork and UVM cases);
  - the UVM `ClassAllocate` hosted rows are gone.
- ct4: 1087/1087 in all four variants.
- Sweep `v4c47` (frozen `16555bc5`) has 0 losses vs `b96x1`.
  - nvc `case11` and `issue705` now count as excluded (overlapping matching choices, 10.9 and 11.6), not lost.
  - verilator `t_dpi_open_elem` timed out under sweep load. Run alone on the same archive it passes in 10 s.
  - It has taken 10–23 s on v4 since `v4c46` (b96x1 took 1.6 s): a perf lead for after the hosted work.

| Suite | Passed / in scope | Excluded |
|---|---:|---:|
| nvc | 1259 / 1259 | 223 |
| vhdl-compliance | 65 / 65 | 7 |
| vests | 3663 / 3663 | 2 |
| ivtest | 2638 / 2638 | 273 |
| verilator | 2070 / 2071 | 344 |
| sv-tests | 1495 / 1495 | 2 |

- Hosted processes in the sweep: 60 in 11 cases (v4c46 161).
  - 45 are `container_unowned`: arrays whose elements alias host signals.

**Next** (in progress, uncommitted).
- **Region-written objects** take host access in the next plan, and so do slice views of host-access roots.
- A region member's `#0` waits in the inactive region; a region `WaitFor` is refused only in Postponed.
- **`CoverageDatabaseControl`**.
- **VHDL foreign subprograms** (VHPI, 20.2.1.2) from kernel members.
- **Remaining reasons:**
  - VHDL container and register kinds (`access11`, `issue726`, `vlog1`, `protected10`);
  - `container_unowned` arrays.

### 2026-10-29: hosted kinds into the kernel — process handles, mailboxes, semaphores, dynamic events (`ef472b4f`, sweep `v4c46`)

**`ef472b4f`** (five changesets)
- **Stochastic analysis queues** (IEEE 1800-2023 20.16).
  - Run through `Impl::run_stochastic_queue` over `VhdlApiStorage`, at the kernel's time.
- **Process handles of kernel threads** (9.7, 18.13.3–18.13.5).
  - Covers `process::self`, status, `await`, `kill`, `get_randstate`/`set_randstate` and `srandom`.
  - A handle carries the reference's generation and process number.
  - The thread's `ProcessRecord` keeps its status and random state after it ends, and wakes the threads that await it.
  - The planner's `process_handle` group makes every process that uses handles a member together, or keeps them all on the host.
- **Mailboxes, semaphores and dynamic events** (15.3–15.5).
  - One implementation, `Impl::run_synchronization`, over a `SynchronizationClient` (a reference process or a kernel thread) and the host's object tables.
  - A waiter that is a kernel thread is named by its process order.
  - The kernel writes a delivered mailbox value when the thread resumes, and readies the thread at once in its region.
  - The planner's `synchronization` group keeps the users together.
- **suspend and resume** (9.7).
  - A wake that reaches a suspended thread is held until resume.
  - **Reference fix:** the reference's `resume` requeued its caller even though the caller continues at once (an immediate boundary). The stale queue entry ended the caller's next wait early, so a `#2` after `p.resume()` took no time. Now `resume` does not requeue.
- **Nonblocking `->>`** (15.5.1).
  - A trigger from a kernel thread runs in the host's NBA region, and the kernel's NBA commit joins that region after it.
  - The kernel does not time-warp past it.

**Validation.**
- Caseruns had 0 losses:
  - c63a (122 mailbox, semaphore, event and process cases); the hosted rows left are processes that the group rule keeps with another hosted kind;
  - c64a (1,186 class, switch, process and synchronization cases).
- ct4: 1087/1087 in all four variants.
- Sweep `v4c46` (frozen `ef472b4f`) has 0 losses vs `b96x1`.
  - The memory reaper stopped it during sv-tests; sv-tests through vhdl-compliance were rerun.
  - ivtest `pow_reg_signed` timed out under that load. Run alone on the same archive it passes in 38 s (b96x1 took 49 s).

| Suite | Passed / in scope | Excluded |
|---|---:|---:|
| nvc | 1259 / 1259 | 223 |
| vhdl-compliance | 65 / 65 | 7 |
| vests | 3663 / 3663 | 2 |
| ivtest | 2638 / 2638 | 273 |
| verilator | 2071 / 2071 | 344 |
| sv-tests | 1495 / 1495 | 2 |

- Hosted processes in the sweep: 161 (v4c45 243).

**Next** (built, uncommitted).
- **`Yield`** (the UVM run's wait for its run phase) in the kernel: resumes in the next delta.
- **Host deposits** (`Interpreter::deposit_signal`, generic origin: the class services' `$sv_class_heap_change`, VPI).
  - They reach kernel readers from the next delta, as the host wakes its processes.
  - The UVM `run_test` process is now a member, and its `$finish` lands in the reference's delta.
- **Region members** (assertion actions) may write elements of a private array, meaning a register that no `ReadContainerObject` binds.
- **Remaining reasons:**
  - UVM `ClassAllocate` rows: these were the `Yield` and `ContainerWrite` blockers;
  - port-segment forces;
  - `Fork` with an isolated register frame;
  - nonblocking object and string writes;
  - `RuntimeStringFormat`, `EventAlias`, coverage and `SystemCommand`;
  - a few VHDL container shapes.

### 2026-10-28: hosted kinds into the kernel — switch networks, MOS gates, class services, std::randomize (`de24d715`, sweep `v4c45`)

**`de24d715`** (five changesets)
- **Bidirectional switch networks** (IEEE 1800-2023 28.8).
  - Tran descriptors drop their static sensitivity. The switch network tracks its terminals through its adjacency (`commit_program_switch`).
- **MOS gates as SystemVerilog behavioral members** (28.7).
  - Their source and target stay host signals.
  - The host's switch-source wake readies the member's root thread in a later delta (`wake_switch_reader`, `resume_switch_readers`).
- **Class services in kernel members** (8.5–8.10, 35.5).
  - These run through the `Impl::run_class_operation` overloads that the reference interpreter shares: allocation, constructors, property and static-property reads and writes, method calls, static-method, DPI and user systf calls, and container properties.
  - Their container registers are reference-format.
  - A member that calls a class service sets `host_written`, which disables the time warp.
  - The kernel imports the writes of package-startup callbacks.
  - `refresh_input` counts a repeated SystemVerilog host change between scans as an event even when the value is unchanged.
- **std::randomize** (18.12).
  - Runs through `Impl::run_scope_randomize` over a `RandomizeStorage` that the reference shares (`ProcessRandomizeStorage` and `MemberRandomizeStorage`).
- **Detached fork children** (9.6.1, 9.6.3).
  - A clocking drive with a cycle delay forks detached children, and the kernel honours `Fork::detached`: `wait fork` and `disable fork` leave them alone.
- **Declaration initializers before time zero** (6.8, 10.5).
  - Thread members that are declaration initializers run before the time-zero procedures (`run_behavioral_initializers`).
  - `Interpreter::process_program` returns a host member's original program, so the VPI compiletf scan finds its calls.

**Validation.**
- Caseruns had 0 losses:
  - c58c (1,053 cases);
  - c60a (1,066 class, switch, SV and randomize cases).
- ct4: 1087/1087 in all four variants.
- Sweep `v4c45` (frozen `de24d715`) has 0 losses vs `b96x1`:

| Suite | Passed / in scope | Excluded |
|---|---:|---:|
| nvc | 1259 / 1259 | 223 |
| vhdl-compliance | 65 / 65 | 7 |
| vests | 3663 / 3663 | 2 |
| ivtest | 2638 / 2638 | 273 |
| verilator | 2071 / 2071 | 344 |
| sv-tests | 1495 / 1495 | 2 |

- Hosted processes in the sweep: 243 (v4c44 1,222).
- Largest remaining reasons:
  - ClassAllocate: 51 processes in 51 cases, mostly in UVM;
  - MailboxCreate: 12;
  - DynamicEvent: 20 processes in 9 cases;
  - process handles: Self, Srandom, Await and Kill;
  - SemaphoreCreate and SemaphoreGet.

**Next.**
- StochasticQueue and process handles are built and have passed caseruns with 0 losses. Each process with a process op is grouped so that all of them are members or none are.
- Mailboxes, semaphores and dynamic events through a kernel `service_wake` bridge.
- Suspend/Resume and nonblocking `->>` come last.

### 2026-10-28: hosted kinds into the kernel — commit programs, 'DRIVING, implicit signals, std.env directories and reflection (`e0a34772`, sweep `v4c44`)

**`e0a34772`** (five changesets)
- **Commit programs as resolver members** (IEEE 1076-2019 14.7.3).
  - Every resolution program, its variants, and every port-conversion driver program run as kernel resolver members through `StaticKernel::run_resolver`. This includes the formals' driving-value mirrors.
  - Each pass writes the mirrors the program reads from the host's logical values and restores them afterwards.
  - `run_vhdl_conversion_drivers` evaluates a member's conversion through the kernel.
  - A live wiring or conversion program that the kernel drives is not emitted as a member.
  - The census no longer counts halted, non-initialized stubs as hosted.
- **'DRIVING and 'DRIVING_VALUE** (16.2.4).
  - `Impl::signal_driving` and `signal_driving_value` are shared by the interpreter and the kernel.
  - The prefix stays a host signal (`static_kernel_host_signal`).
- **Implicit signals** (S'DELAYED, S'STABLE, S'QUIET, S'TRANSACTION; 16.2.4).
  - Their drivers are VHDL behavioral members. They run as the host ran them, in the delta after their prefix changes and after the VHDL processes.
  - The plan's `start_waiting` arms such a member on its static sensitivity before time zero without running it, as the reference arms a non-initialized process. The plan format is now `fsim-static-kernel-plan-v8`.
  - A transaction-edge wait keeps its prefix a host signal. The kernel's host process is sensitive to the prefix's transactions, and a scan wakes the waiters when the host's transaction stamp moves (`wake_transaction_waiters`), even when the value did not change.
  - The planner reads that sensitivity from the member specifications. ct4 `fsim.application.vhdl_projected` caught a version that read it from the candidates after they had been moved, so the host never woke the kernel for a transaction that left the value unchanged.
  - The driver's own signal stays a host signal: S'TRANSACTION toggles it from its SystemVerilog domain, as the reference does.
- **std.env directories, call paths and reflection** (16.5.6, 16.6).
  - `run_vhdl_environment_directory`, `run_vhdl_environment_get_call_path`, `run_vhdl_environment_call_path` and `run_vhdl_reflection_api` are shared over `VhdlApiStorage`, which gained container registers, the running program and its call stack.
  - Their container registers are reference-format in kernel members (`static_kernel_vhdl_api_container_operation`).
- `FSIM_KERNEL_TRACE` shows the behavioral members that start and those armed before time zero.

**Validation.**
- Caseruns had 0 losses:
  - c51a and c52a (190 VHDL cases with hosted processes);
  - c53a and c54c (190; the implicit-driver cases are now fully members);
  - c55a (1,267 SV cases);
  - c56a and c56b (320, with every vhdl-compliance case and nvc's std.env, reflection, access and protected cases).
- ct4: 1087/1087 in all four variants.
- Sweep `v4c44` (frozen `e0a34772`) has 0 losses vs `b96x1`:

| Suite | Passed / in scope | Excluded |
|---|---:|---:|
| nvc | 1259 / 1259 | 223 |
| vhdl-compliance | 65 / 65 | 7 |
| vests | 3663 / 3663 | 2 |
| ivtest | 2638 / 2638 | 273 |
| verilator | 2071 / 2071 | 344 |
| sv-tests | 1495 / 1495 | 2 |

- Hosted processes in the sweep: 1,222 (v4c43 1,278). The VHDL suites are down to 9 (nvc), from 56.

**Next.**
- Switch networks: bidirectional descriptors with no sensitivity (commit_program_switch, 440), and MOS gates as members (behavioral_switch, 212). Both are built and have passed caseruns with 0 losses.
- Classes: constructor-less allocations and property writes touch only the heap and `$sv_class_heap_change` (opaque_access:ClassAllocate, 636).
- Process handles, mailboxes, semaphores and dynamic events.

### 2026-10-28: hosted kinds into the kernel — resolvers, proxy waits, host-access arrays, nonblocking host writes, disconnections (`a1783bcd`, sweep `v4c43`)

**`a1783bcd`** (five changesets)
- **Resolution functions of port associations as kernel threads** (IEEE 1076-2019 4.6, 14.7.3.2).
  - A resolver program without sources becomes a resolver member, which never starts or waits on its own.
  - The update commit's `run_vhdl_resolver` runs it through `StaticKernel::run_resolver`: a thread over the driving values that returns the resolved value, coerced as the reference coerces it.
- **Thread waits on alias proxies** (IEEE 1800-2023 9.4.2).
  - A behavioral thread's any-change wait on a kernel-owned alias family (an unpacked net array's aggregate) waits on each leaf it overlaps, with the leaf-local range. The first leaf to wake the thread makes the rest stale.
  - The planner only refuses edge waits on proxies. `assign x = y` over net arrays now runs in the kernel.
- **Host-access arrays.**
  - A fixed array that the kernel cannot hold (forced, observed by VPI, signals otherwise on the host) is reached by SystemVerilog members through the host, as they reach dynamic arrays: its binds and object writes use reference-format registers.
  - The planner plans again with each new set of such arrays (`plan_access`). It first takes arrays the kernel cannot hold, then those kept off the kernel only by a hosted accessor.
  - Static-tier candidates that touch one go to the behavioral tier.
- **Nonblocking writes of host objects** (IEEE 1800-2023 10.4.2).
  - `Impl::write_object` and `Impl::write_object_element` are shared by the interpreter and the kernel's members: a blocking write now, a nonblocking one from the NBA region.
  - A transaction signal, or a nonblocking write into a kernel array, keeps the process hosted.
  - The census splits `dynamic_container_object` into `_type`, `_alias`, `_transaction` and `_nonblocking`.
- **Guarded-signal disconnection** (IEEE 1076-2019 11.6, 10.5.2.2).
  - A VHDL member's `@vhdl-disconnect` call cancels its later transactions and schedules the null transaction on its host driver, through the reference's `try_vhdl_disconnect_call`.
  - The disconnected signal stays a host signal. `vhdl_disconnect_signal` is now shared by the region graph and the kernel.
- `FSIM_PROFILE_KERNEL_PLAN` prints why each container a rejected process uses is unowned.
- A member's `$finish` reports the process's suspension at that instruction, as the reference's halt does. ct4 `fsim.application.sv_functions` caught the missing execution point once host-access arrays made its process a member.

**Validation.**
- Caseruns had 0 losses: c46a (64 resolver cases), c47a (416 SV container cases), c48a (416), c49a (1,267 SV cases with hosted processes), c50a (151 VHDL cases with hosted processes).
- ct4: 1087/1087 in all four variants.
- Sweep `v4c43` (frozen `a1783bcd`) has 0 losses vs `b96x1`:

| Suite | Passed / in scope | Excluded |
|---|---:|---:|
| nvc | 1259 / 1259 | 223 |
| vhdl-compliance | 65 / 65 | 7 |
| vests | 3663 / 3663 | 2 |
| ivtest | 2638 / 2638 | 273 |
| verilator | 2071 / 2071 | 344 |
| sv-tests | 1495 / 1495 | 2 |

- Hosted processes in the sweep: 1,278 (v4c42 1,499). The memory reaper stopped the first sweep during sv-tests; its partial rows were dropped and the suite was rerun on the same archive.

**Next.**
- Implicit 'transaction and 'delayed drivers (behavioral_not_initialized).
- Switch networks (behavioral_switch, commit_program_switch).
- Port-array and slice accesses that the region graph marks unknown (opaque_access:ReadContainerObject).
- Classes last.

### 2026-10-28: hosted kinds into the kernel — VHDL dynamic containers, aliased host containers, host services, postponed processes (`9a46cd7e`, sweep `v4c42`)

**`9a46cd7e`** (five changesets)
- **VHDL reference-format container registers** (IEEE 1076-2019 5.4, 5.3.2): access values and arrays with run-time ranges.
  - VHDL members hold them as the reference does (`static_kernel_dynamic_container_registers` by register use, not by type).
  - `VhdlShaped` is a shared container operation (`execute_container_operation` in `simir_containers_shaped.cpp`) that the interpreter and the kernel both call.
- **Host containers whose elements alias signals** (IEEE 1800-2023 7.4, 7.6).
  - A member writes them through the host. The kernel then rescans its inputs (`StaticKernel::host_object_written`).
  - The aliased signals stay host signals (`container_aliased`), and their writes are never mirrored as a sole writer's update. A mirrored update made the host commit look unchanged, so readers through the object or through another alias never woke.
  - Slice aliases and signal alias families stay on the host.
- **Host services in members.**
  - `$sformat`-style string reports.
  - `$writemem` (21.4) and `$readmem` into dynamic arrays. `Impl::write_memory_file` is shared.
  - `$fread` (21.3.4) through `FileOperationStorage`, which now also reads and writes containers and host objects.
  - std.env (IEEE 1076-2019 16.5): assertion API, time, time image and getenv, through `VhdlApiStorage`. Directory and call-path operations stay hosted.
  - VCD control tasks (IEEE 1800-2023 21.7) through `Impl::control_vcd`.
- **Postponed VHDL processes** (IEEE 1076-2019 11.3, 14.7.5) run in the kernel's postponed phase.
  - The kernel's host stub is never postponed. When the host member was postponed, its stub ran the kernel's activation in phase 7 (ct4 `assert5`, `implicit7`).

**Validation.**
- Caseruns on each changeset's cases had 0 losses.
- ct4: 1087/1087 in all four variants.
- Sweep `v4c42` (frozen `9a46cd7e`) has 0 losses vs `b96x1`:

| Suite | Passed / in scope | Excluded |
|---|---:|---:|
| nvc | 1259 / 1259 | 223 |
| vhdl-compliance | 65 / 65 | 7 |
| vests | 3663 / 3663 | 2 |
| ivtest | 2638 / 2638 | 273 |
| verilator | 2071 / 2071 | 344 |
| sv-tests | 1495 / 1495 | 2 |

- Hosted processes in the sweep: 1,499 (v4c41 1,674).

**Next.**
- Resolution functions of port associations as kernel threads (built).
- Containers whose alias signals are unowned (`assign x = y` over net arrays).
- Implicit 'transaction drivers, switch networks, and classes last.

### 2026-10-28: hosted kinds into the kernel — region members, named disables, programs (`a220537e`, sweep `v4c41`)

**`a220537e`** (five changesets)
- **Observed and Reactive processes as behavioral members** (IEEE 1800-2023 4.4.2, 16.4, 16.5.1).
  - A member's threads resume in its own region through the hosted region lists (`ready_thread_in`).
  - `WaitRegion` moves a thread to a later region of the time step: Observed, Reactive, Re-Inactive or Postponed. A deferred assertion's action uses Reactive or Postponed (16.4.2).
  - Sampled reads and SVA monitors run the reference's code through a storage interface (`AssertionStorage`). The interpreter's process and the kernel's member each implement it. The signals, clocks and gates that sampled reads use stay host signals.
  - Members with assertion operations run on the operation tier (superseded by wave AC: they compile; see the note at the end of this file).
- **Updates from a region member** are staged from its region (`write_host`), outside the kernel's activation flags.
  - The kernel's host process runs its stub in the Active region. When the member it replaces is a region process, `capture_signal_change_origin` keeps that member's region, so its nonblocking writes go to Re-NBA, as the reference's do.
  - Region members may fork, wait constant delays, and write reference-format registers and host containers. A `#0`, forces, disables and writes to kernel arrays keep them on the host.
  - An Active thread woken from a region's run queues the kernel's host.
- **disable of a block or task named by hierarchical name** (9.6.2) in the kernel (`disable_named_scope`).
  - The first name that a member's program declares ends that interval in every thread of the declaring members.
  - The disabling process and the declaring processes are members together or hosted together (planner process groups).
  - Compiled members resume at the ends of named blocks.
- **Program blocks** (24.7).
  - A program ends when the last of its processes ends, or at `$exit`, which kills its threads and their fork descendants. The last program to end stops the simulation (`complete_program_member`, `exit_program`).
  - A program's processes are members together or hosted together.
- **The host member's sampled reads are registered from its original program** (`Impl::record_sampled_dependencies`). ct4 caught the missing histories in `fsim.application.expressions`.
- The concurrent-assertion application test now compares phase shapes, as the deferred-assertion test does: a region's members run in one scheduler callback.

**Validation.**
- Caseruns on the 196 observed, reactive, program and disable cases had 0 losses.
- ct4: 1087/1087 in all four variants.
- Sweep `v4c41` (frozen `a220537e`) has 0 losses vs `b96x1`:

| Suite | Passed / in scope | Excluded |
|---|---:|---:|
| nvc | 1259 / 1259 | 223 |
| vhdl-compliance | 65 / 65 | 7 |
| vests | 3663 / 3663 | 2 |
| ivtest | 2638 / 2638 | 273 |
| verilator | 2071 / 2071 | 344 |
| sv-tests | 1495 / 1495 | 2 |

- Hosted processes in the sweep: 1,674 (v4c40 2,778).

**Next.**
- VHDL reference-format container registers: access values and arrays with run-time ranges. `VhdlShaped` is now a shared container operation.
- Containers whose elements alias signals.
- Nonblocking element writes to host objects.

### 2026-10-28: hosted kinds into the kernel — delayed writes, named events, fork control, dynamic containers (`ac40c7cd`, sweep `v4c40`)

**`ac40c7cd`** (five changesets)
- **SystemVerilog delayed, gate-delay and inertial writes** in behavioral members (IEEE 1800-2023 4.5, 10.3.3, 28.16).
  - Kernel timers order resumptions due at one time by (time, process order, sequence), as the reference's queue does.
- **Named events** (15.5).
  - A member waits on a fixed event (`@ev`), and a trigger bumps the event's revision so the waiter wakes.
  - Once members that trigger an event run in process order within the first Active pass (`start_once_`).
  - `.triggered` (15.5.3) reads the host's event history (`Impl::event_triggered_now`).
- **wait fork and disable fork** (9.6.1, 9.6.3) on a member's threads.
  - An ended child keeps its record while it has live descendants, so a disable fork reaches every descendant.
  - A killed thread's lapsed timer still holds its time step.
- **SystemVerilog dynamic containers** in members (7.5, 7.8, 7.10).
  - The reference's register-only container operations moved to `simir_container_ops.{hpp,cpp}`. The interpreter (`ProcessContainerAccess`) and the kernel (`MemberContainerAccess`) share them.
  - A member holds its non-arena container registers in reference format (`Member::dynamic_containers`, copy-on-write). Frames and fork contexts save them.
  - Fixed-shape design arrays stay kernel storage, written element by element.
  - Other design containers without signal aliases are host objects, which the member reads and writes through the host.
  - Members with dynamic containers run on the operation tier.
- **The time-zero late-start rule** reads the kernel host's original program (`StaticKernel::startup_program`), as the planner does.
  - The host stub's sensitivity had made readers start a delta late. ct4 caught this in `fsim.application.assertions`.

**Validation.**
- Targeted runs on the live build had 0 losses. On the 362 cases blocked by containers, hosted processes went 565 → 319.
- ct4: 1087/1087 in all four variants.
- Sweep `v4c40` (frozen `ac40c7cd`) has 0 losses vs `b96x1`:

| Suite | Passed / in scope | Excluded |
|---|---:|---:|
| nvc | 1259 / 1259 | 223 |
| vhdl-compliance | 65 / 65 | 7 |
| vests | 3663 / 3663 | 2 |
| ivtest | 2638 / 2638 | 273 |
| verilator | 2071 / 2071 | 344 |
| sv-tests | 1495 / 1495 | 2 |

- ivtest `fork3.19A`, `fork3.19B` and `pr1862744a` now print the reference evaluator's output, where v4c39's kernel had diverged from it. They are Icarus process-order races (excluded), so they move from pass to excluded.
- Hosted processes in the sweep: 2,778 (v4c39 3,514).

**Next.** Observed-region assertion processes as members (`behavioral_observed`, 1,031 processes in 141 cases).
- Kernel threads run in the observed and reactive regions through the hosted region lists.
- `WaitRegion`, `SvaOperation` and sampled reads run in the kernel, through shared storage interfaces.
- Open leads:
  - aliased host containers (a member's host write does not wake kernel readers in the same step);
  - nonblocking element writes to host objects;
  - VHDL `ContainerSize`/`ContainerExists`;
  - `DisableBlock`.

### 2026-10-28: hosted kinds into the kernel — package initializers, final writes, drive strength, path drivers (`1bd6bbf4`, sweep `v4c39`)

**`1bd6bbf4`** (five changesets)
- **Package static initializers as members** (IEEE 1800-2023 6.21, 26.3).
  - An SV initializer whose body neither waits nor forks (`static_kernel_startup_operation`) is a behavioral member.
  - The interpreter's package startup lists such members from the kernel (`StaticKernel::startup_members`), and the kernel runs each at its startup action (`run_startup_member`). No initializer runs on the reference evaluator any more; before this, `execute_hosted_startup` called `Impl::execute`.
  - The signals an initializer writes are host signals.
  - The host stub is an ordinary program without startup permissions.
  - A dormant member keeps its initializer's startup metadata. The interpreter's validator rejects a package initializer that does not initialize, which broke the first build in every case.
- **Final procedures may make blocking writes and call `$stop`** (9.2.3, 20.2).
  - Their write targets are host signals, which the host commits at once.
  - A `$stop` in a final member sets the reference's `paused_in_final`, so a batch run still reports "$stop paused the simulation".
- **Drivers with a drive strength** (28.11-28.14) are behavioral members.
  - Their targets stay host signals, which the host resolves by strength from the member's process.
  - A strength driver is never a mirrored sole writer: a `highz0` driver of 0 resolves to z.
- **`%v`** (21.2.1.5) of a host signal reads the host's strength text (`Impl::signal_strength_text`), and that signal is never a sole-writer input.
- **Drivers of module path destinations** (30.4, 30.5) are members.
  - A path source is never a sole-writer input. A member reading it therefore wakes only after the host commits the source's update, and the host measures the path delay from that transition, as for the reference's driver.

**Validation.**
- Targeted runs on the live build had 0 losses: package initializers (110 cases, hosted 314 → 108), finals (247, 661 → 184), drive strength (85, 1,220 → 164), and a combined list including path and timing cases (392, 1,987 → 367).
- ct4: 1087/1087 in all four variants.
- Sweep `v4c39` (frozen `1bd6bbf4`) has 0 losses vs `b96x1`:

| Suite | Passed / in scope | Excluded |
|---|---:|---:|
| nvc | 1259 / 1259 | 223 |
| vhdl-compliance | 65 / 65 | 7 |
| vests | 3663 / 3663 | 2 |
| ivtest | 2641 / 2641 | 270 |
| verilator | 2071 / 2071 | 344 |
| sv-tests | 1495 / 1495 | 2 |

Hosted processes in the sweep: 3,514 (v4c38 5,125).

**Next.** SystemVerilog delayed, gate-delay and inertial writes in members (family D 5b).
- A member's delayed update matures as a host task at the writer's order.
- The kernel's rounds must interleave with those tasks as the reference's Active batches do.
- The kernel's first activation must run in the scheduler's Active region, not in the pre-time-zero static-wait prearm.

### 2026-10-28: hosted kinds into the kernel — final procedures, `$monitor`, undriven actuals, startup order (`9b7961df`, sweep `v4c38`)

**`9b7961df`** (six changesets)
- **Final procedures as members** (IEEE 1800-2023 9.2.3, family F).
  - The behavioral tier admits a final procedure whose body neither writes, forces nor waits (`static_kernel_final_operation`).
  - `run_finals` runs it once in its process's place among the final blocks: through the kernel's hosted Active list when the kernel hosts processes, otherwise as one host task at the process's order.
  - The kernel host's stub is never a final procedure. With the final flag inherited from its member, the host failed "a SimIR final process cannot initialize at time zero".
- **`$monitor`, `$monitoron`, `$monitoroff`** (21.2.3) in behavioral members, on the host's monitor (`Impl::install_monitor` with the member's resolved file handle). The monitored signals stay host signals.
- **Undriven VHDL actuals** (IEEE 1076-2019 14.7.3.1).
  - A signal that no process, resolver, conversion driver or wiring drives keeps its default value for the whole run.
  - The kernel owns it as a source of a live wiring or conversion, unless a force or a foreign library can change it, and converts it once at initialization (14.7.5.2).
- **Sole-writer mirror read.**
  - A member reading a sole-writer input reads the kernel's mirror of its staged update, as the compiled bodies do.
  - An uncompiled member woken by the mirrored update read the host's old value instead (ivtest `wait3` hang).
  - The mirror is read only after the kernel's initialization, which seeds it from the host. The first ct4 run aborted `fsim.application.static-kernel` (width-0 value) while the seed still read itself.
- **Startup order.** The static-wait prearm arms the kernel's host process last.
  - Its first run is the kernel's first activation, which runs the kernel's time-zero processes.
  - Every static wait is now armed before any of those runs (IEEE 1800-2023 4.7, 9.2; ivtest `specify4`, whose `@(posedge c)` missed the x→1 edge).
- **Census.** Live wirings, live conversions and the stubs of live driver wirings count as kernel members, not hosted commit programs: the kernel drives their targets in its update phase. A triage of the 1,028 `commit_program:conversion` rows found 848 of them were live wirings.

**Validation.**
- ct4: the static-kernel abort above, fixed. The test and its four dependent closure matrices then pass in all four variants (52/52 each).
- Targeted runs on the live build had 0 losses: finals and `$monitor` (253 cases) and conversions (160 cases).
- Sweep `v4c38` (frozen `9b7961df`) has 0 losses vs `b96x1`:

| Suite | Passed / in scope | Excluded |
|---|---:|---:|
| nvc | 1259 / 1259 | 223 |
| vhdl-compliance | 65 / 65 | 7 |
| vests | 3663 / 3663 | 2 |
| ivtest | 2641 / 2641 | 270 |
| verilator | 2071 / 2071 | 344 |
| sv-tests | 1495 / 1495 | 2 |

Hosted processes in the sweep: 5,125 (v4c37 5,579). `commit_program:conversion` rows: 144 (v4c37 1,028).

**Remaining conversion residue** (triage):
- sources written by delayed assignments (about 100 programs, mostly nvc issue405);
- conversion functions with container or string operations (35);
- multi-source composer resolvers;
- inout ports with a driving mirror.

**Next.** Package static initializers as members (in the tree). Today they run on the interpreter through `execute_hosted_startup`.
- An SV initializer whose body neither waits nor forks (`static_kernel_startup_operation`) is a behavioral member.
- The kernel runs it at its startup action, and the signals it touches stay host signals.

### 2026-10-28: hosted kinds into the kernel — history queries, strings, `$dist`, `$timeformat`, host registration (`d688d7d8`, sweep `v4c37`)

**`d688d7d8`**
- **SystemVerilog history queries** (`SignalLastValue`, `SignalLastEvent`, `SignalLastActive`) of host signals run in the kernel, on the shared `Impl::signal_*_attribute`. A clocking drive uses one to test whether its clocking event occurred in the current time step.
- **History-read signals are never sole-writer inputs.** The kernel mirrors a sole writer's staged update at once, so it would wake the reading member before the host commits the update and records the event. This was the `t_virtual_interface_nba_assign` loss in the targeted runs: the clocking drive read `$last_event` of its clock before the edge was committed, and the drive never matured.
- **Host registration of the host member.** The kernel's host member registers its original program with the host (`InterpreterProgramAccess::add_substituted_process`). The selections, transaction observation, mailbox checks and delayed-writer state that `add_process` derives from a program's operations now come from the original program, not the stub. This replaces the kernel-side registration of attribute selections from v4c36.
- **More operations in the kernel**, each on the shared reference functions:
  - VHDL `std.env.stop`;
  - posedge/negedge waits on vectors in thread waits (the LSB, IEEE 1800-2023 9.4.2);
  - string equality, `len()`, indexing and byte replacement (6.16);
  - `$countones`/`$countbits` (20.9);
  - `$timeformat` (20.4.2, `Impl::apply_time_format`);
  - `$dist_*` (20.14.2, `random_distribution_step`).
- **SystemVerilog delayed and inertial writes stay hosted.** They were admitted in the tree, but the first ct4 run failed `transition_delays`, `procedural_assignments`, `named_events` and `core_simulation` on change order.
  - The host orders same-time tasks by process, and a matured delayed update runs at its writer's order.
  - The kernel runs all its timer-woken threads in one task at the host member's order, so the two interleave differently from the reference.
  - Making this exact needs kernel-owned delayed updates ordered by process (family D step 5b). The interpreter's delayed-write handlers keep the shared `Impl::schedule_after_update`/`write_delayed_delays`/`schedule_write_delayed`.

**Validation.**
- The four tests pass in all four ctest variants after the change.
- The second full ct4 run was skipped at the owner's direction.
- Targeted runs on the live build (376 cases: the changeset lists and the attribute cases) had 0 losses vs `b96x1`, with 1 gain. Hosted processes in those cases fell from 923 to 386.
- Sweep `v4c37` (frozen `d688d7d8`) has 0 losses:

| Suite | Passed / in scope | Excluded |
|---|---:|---:|
| nvc | 1259 / 1259 | 223 |
| vhdl-compliance | 65 / 65 | 7 |
| vests | 3663 / 3663 | 2 |
| ivtest | 2641 / 2641 | 270 |
| verilator | 2071 / 2071 | 344 |
| sv-tests | 1495 / 1495 | 2 |

Hosted processes in the sweep: 5,579 (v4c36 5,857).

**Next.** Final procedures as members (family F), in the tree:
- The behavioral tier admits a final procedure whose body neither writes, forces nor waits (`static_kernel_final_operation`).
- `run_finals` runs it in its process's place among the final blocks: through the kernel's sorted hosted Active list when the kernel hosts processes, otherwise as a host task at the process's order. A `$finish` therefore stops the finals after it, as in the reference.

### 2026-10-28: hosted kinds into the kernel — conversions, VHDL containers, projected writes, attributes, forces (`65711fa4`, sweep `v4c36`)

**`65711fa4`** (five changesets)
- **Port-association conversions** (IEEE 1076-2019 6.5.7.1, 14.7.3, family E1).
  - A conversion program is a kernel update-phase member. It runs once per update commit of its sources, in FIFO order, and commits at once.
  - Initial values settle to a quiet fixed point at construction, together with the wires (planner `Conversion`, spec `conversion_target`, plan magic v7).
- **VHDL array and protected-type variables** (5.3.2, 5.6.2) in container registers.
  - Private arrays are kernel storage.
  - A bound register that is also element-written gets a private copy of its object (`copy_storage`).
  - One planner container rule now serves both languages and admits fixed packed or scalar logic4 storage only.
- **Delayed, transport and waveform assignments** (10.5.2.2, family D).
  - A member's assignment goes to its host driver of a host signal through `Impl::schedule_projected_waveform`; `projected_element_delay` and `projected_rejection` are shared with the reference.
  - The target stays a host signal.
- **`'EVENT`, `'ACTIVE`, `'LAST_VALUE`, `'LAST_EVENT`, `'LAST_ACTIVE`** (16.2.4) of host signals.
  - `Impl::signal_*_attribute` hold the reference's queries for the interpreter and the kernel.
  - The kernel registers its members' selected ranges and transaction observation itself. The host member's original program is never registered with the host (its stub is), so before this its selections were missing.
- **Force and release** (IEEE 1800-2023 10.6.2, 1076-2019 10.5.2.1, family H).
  - A member forces a host signal through the host's `force_slice_from_process`/`release_slice_from_process`.
  - A SystemVerilog force refreshes the kernel's readers at once; a VHDL force applies in the host's update phase.
  - Port-segment forces stay on the host.
- **Host cycles.** A kernel whose VHDL members stage host updates or read host attributes:
  - queues its first activation;
  - keeps its rounds equal to the host's deltas (no delta collapse);
  - never owns time (`vhdl_host_cycles_`).
  - `static_kernel_host_signal` names the signal each such operation keeps on the host.
- **Debugger.** A debugger read of a member's null-array local returns it empty, as the reference does.

**ct4 findings fixed before the commit.**
- `systemc_matrix_scheduling` showed 59 scheduler callbacks against the reference's 55: a projected host write forced a re-activation every time step. The round already yields when the kernel has work, and the host wakes kernel readers when it applies the update, so the forced yield was removed (the issue1143 reduction still matches).
- `vhdl_arrays` threw "debug local has not been initialized" for a zero-width local once its process became a member.

**Validation.** ctest 1087/1087 in all four gate variants. Targeted runs on the live build had 0 losses vs `b96x1`: the union of the changeset case lists, 801 cases. Within those cases, hosted processes fell from 1,233 to 519 for attributes and forces, and from 1,254 to 744 for changesets 1–3. Sweep `v4c36` (frozen `65711fa4`) has 0 losses:

| Suite | Passed / in scope | Excluded |
|---|---:|---:|
| nvc | 1259 / 1259 | 223 |
| vhdl-compliance | 65 / 65 | 7 |
| vests | 3663 / 3663 | 2 |
| ivtest | 2641 / 2641 | 270 |
| verilator | 2071 / 2071 | 344 |
| sv-tests | 1495 / 1495 | 2 |

Hosted processes in the sweep: 5,857 (v4c35 7,041). The top remaining reasons:

| Reason | Cases | Processes |
|---|---:|---:|
| `opaque_access:ClassAllocate` | 590 | 636 |
| `behavioral_observed` | 141 | 1031 |
| `behavioral_final` | 137 | 576 |
| `behavioral_package_static_initializer` | 110 | 207 |
| `behavioral_drive_strength` | 85 | 1068 |
| `commit_program:conversion` | 82 | 1028 |

**Next.** In the tree:
- SystemVerilog delayed assignments (`WriteAfter*`, `WriteInertial*`, `WriteDelayed`) through shared `Impl::schedule_after_update`/`schedule_write_delayed`;
- SystemVerilog `'LAST_*`-style history queries;
- vector edges in thread waits (the LSB, 9.4.2);
- VHDL `std.env.stop`.

Then family F (final, package initializers, region processes).

### 2026-10-28: hosted kinds into the kernel — callable arrays, strings, file I/O, VHDL-2019 reports (`24f1a3ca`, sweep `v4c35`)

**`24f1a3ca`**
- **Private arrays in callable contexts** (IEEE 1800-2023 6.21, 13.4.2). A suspending automatic task with array arguments or array locals now stays a member; its activation saves the arrays when the thread parks.
- **Array copy-in and copy-out** (13.5). An array argument may be copied in from a design array. A task's output array is copied out to the design array element by element, notifying the array's readers. The planner admits plain copies of equal type and size. These are the rs decoder/parlen and corrbits/param shapes.
- **VHDL strings** (IEEE 1076-2019 5.3.2.4, 9.2.3, 10.9). `'image`/`'value`, concatenation, comparison, length, indexing and computed report messages run on the thread's string registers, and frames may save them.
- **File I/O** (1800-2023 21.3, 1076-2019 16.4).
  - The file operations' bodies move into `Impl::run_file` over a `FileOperationStorage`, which both the reference (`execute_file`) and the kernel (a member's registers and blocking writes) implement.
  - `$fopen`/`$fclose`/`$fdisplay`/`$fwrite`/`$fgets`/`$fscanf`/`$sscanf`/`$feof`/`$ferror`/`$fseek`/`$ftell`/`$fflush` and TEXTIO run in the kernel; `$fread` stays on the host.
  - A file read into a host signal leaves the kernel open, so time does not warp past it.
- **SystemVerilog string variables** (6.16). Blocking reads and writes run in the kernel; `s <= v` stays on the host.
- **VHDL-2019 reports and assertions** (16.5.6).
  - `Impl::report_vhdl` holds the `std.env` controls, counts and message format for both the reference and the kernel.
  - A 2019 member's failure report may be disabled, so its check halts are no longer assumed unreachable.
- **FSIM-ART-0014** names the hierarchy-path table limit it hit.

**Commit-program census.** A role census of the 293 `commit_program` cases:

| Role | Processes | Cases |
|---|---:|---:|
| port-association conversion | 1606 | 100 |
| switch (`commit_program_switch`) | 494 | 39 |
| stub (`commit_program_stub`) | 345 | 36 |
| resolver | 180 | 74 |
| driver | 37 | |
| formal | 12 | |

No other resolution role appears. Conversions are the next family (E1).

**Validation.** ctest 1087/1087 in all four gate variants. Targeted runs on the live build all had 0 losses vs `b96x1`: file I/O 228 cases, string objects 80, VHDL-2019 91. Sweep `v4c35` (frozen `24f1a3ca`) has 0 losses:

| Suite | Passed / in scope | Excluded |
|---|---:|---:|
| nvc | 1259 / 1259 | 223 |
| vhdl-compliance | 65 / 65 | 7 |
| vests | 3663 / 3663 | 2 |
| ivtest | 2641 / 2641 | 270 |
| verilator | 2071 / 2071 | 344 |
| sv-tests | 1495 / 1495 | 2 |

Hosted processes in the sweep: 7,041 (v4c34 7,925). The top remaining reasons:

| Reason | Cases | Processes |
|---|---:|---:|
| `opaque_access:ClassAllocate` | 590 | 636 |
| `commit_program` | 179 | 1848 |
| `behavioral_vhdl_container_register` | 171 | 203 |
| `WriteProjected` | 153 | 296 |
| `behavioral_observed` | 141 | 1031 |
| `behavioral_final` | 137 | 576 |

**Next.** E1 runs port-association conversions as kernel update-phase members:
- each runs once per update commit, in FIFO order, and commits immediately;
- initial values are a quiet fixed point at construction, together with the wires;
- it is in the working tree.

After that come the commit-program stubs and switches, then projected writes.

### 2026-10-28: hosted kinds into the kernel — lane output, fork random, disable, real math, callable contexts (`58b54e17`, `1f30cf98`, sweeps `v4c33`, `v4c34`)

The hosted-process work (owner 2026-10-28), measured on the rs suite, LDPC and the RISC-V SoC first, then the corpus. An agent assessment (`.local-artifacts/v4-migration/hosted-feasibility.md`) finds that every process can become a kernel member. Services held in `Impl` (files, class heap, SVA tables, mailboxes, VPI/DPI) stay host-owned in a serial lane, and forced, strength-resolved and switch signals stay host signals.

**`58b54e17`**
- **Worker-lane output.** `$display`, `$write`, `%t`, time displays and severity reports from MT worker lanes are queued per lane. The leader's replay emits them in serial order; `%t` text is formatted at replay, after any `$timeformat`. Sequential members admit immediate output and `$time`/`$stime`/`$realtime`.
- **Fork-child random.** Each kernel fork child seeds its own stream as the reference seeds the child process (IEEE 1800-2023 18.14).
- **`disable` of a local named block** (9.6.2). Threads record their fork sites, and the kernel mirrors the reference: owner, ancestor and sibling branches, other activations, and killed fork children counted by their join.
- **Real arithmetic and math functions** (`SystemVerilogScalarBinary`, non-time `SystemVerilogMath`; 6.12, 20.8) run on the kernel operation step for SV and VHDL members. Result widths are inferred for compiled members.
- **Native `store_slot_part`.** On the RISC-V SoC this removes 102M slow effect calls: t1 25.6 → 23.6 s, t8 13.7 → 12.25 s.

**`1f30cf98`**
- **Per-thread callable contexts** (6.21, 9.3.2, 13.4.2).
  - Each thread keeps the activations of the automatic callables it is inside. Their packed and string registers are stored when it parks and loaded when it resumes.
  - A fork marks its activation escaping and the children share it, like the reference's escaping contexts. Escaping activations are reloaded after a callee returns.
  - Such members keep their frames and run on the operation tier.
  - The planner no longer hosts these processes except when a suspending callable saves a private array.
- **Time warp and host writes.** A member that writes a signal the kernel does not own (a `real` variable) now leaves the kernel not closed. Before, the warp loop advanced time past the staged host update and the update was lost. The v4c33 sweep found this in 9 cases (pr973, br_gh979, implicit_cast2, verilator real tests); these processes had been hosted until real math moved into the kernel.
- **Out-of-range writes.** A fixed-array element write through an unknown or out-of-range index writes nothing (7.4.6).
- **`#0` loops.** The Active-region iteration limit restarts after each Inactive (`#0`) region (pow_ca_signed and pow_ca_unsigned pass through `#0` millions of times at time 0).

**rs suite** (design census, `FSIM_PROFILE_KERNEL_BLOCKERS`). codec, encoder and thru (SV and VHDL TBs) have no hosted processes, and symsize now has none either (24 PASS on SV and VHDL). The remaining reasons:
- decoder, parlen: copy-out of a task's output array to a design array (`behavioral_container_object_write`);
- corrbits, param: suspending tasks with private array arguments (`fork_callable_frames`);
- rs_param_tb (SV): still fails elaboration with FSIM-ART-0014 (the hierarchy-path table bound).

**Validation.** ctest 1087/1087 in all four gate variants. Sweep `v4c33` (`58b54e17`) had 11 losses vs `b96x1`; all are fixed in `1f30cf98`. Sweep `v4c34` (frozen `1f30cf98`) has 0 losses:

| Suite | Passed / in scope | Excluded |
|---|---:|---:|
| nvc | 1259 / 1259 | 223 |
| vhdl-compliance | 65 / 65 | 7 |
| vests | 3663 / 3663 | 2 |
| ivtest | 2641 / 2641 | 270 |
| verilator | 2071 / 2071 | 344 |
| sv-tests | 1495 / 1495 | 2 |

Hosted processes in the sweep: 7,925 (v4c33 7,939).

Perf runs are deferred until the hosted-process work ends (owner 2026-10-28).

**Next.** Callable contexts gain private arrays (corrbits, param), and output arrays are copied out to design arrays (decoder, parlen); both are in the working tree. After that, the remaining families in the assessment's order: SV string/report, VHDL strings/textio, commit programs, projected writes.

### 2026-10-28: domain time steps (MT Phase 5c), kernel `$readmemh` (`e219e002`, sweep `v4c31`)

**Kernel `$readmemh`/`$readmemb`** (IEEE 1800-2023 21.4). `LoadMemory` and the write-back `WriteContainerObject` of a binding to its own memory run in the behavioral tier, so a memory loaded from an `initial` is kernel-owned and the processes that read it are members. The file loads into the current contents and changed elements are written back as element writes; an I/O error leaves the array unchanged, as on the reference. An element write into a binding of a design memory (`ContainerWrite` on a `ReadContainerObject` register) stays hosted (`behavioral_bound_container_write`): the reference edits a copy and stores it whole, and the kernel binding aliases the memory. The sweep's one loss (verilator `t_mem_packed`) was this case; it is fixed in the follow-up commit.

**Domain time steps** (owner 2026-10-28). Each commit domain owns its sequential members and an NBA queue. One clock edge's triggered batch runs pinned to the domains' lanes:
1. **Triggered.** A private member (it has a domain, and at most four NBA targets outside it) swaps its lane's write queue for its domain's queue while it runs. Writes to targets outside the domain are moved to the lane's shared log after the run.
2. **Commit.** Each domain commits its own queue in serial order, then settles privately (Phase 5). The order is reconstructed from segments `(batch item, position)` merged with the leader's shared queue.
3. **Merge.** Effects the leader must see (foreign NBAs, host-visible changes, wakes of other domains' units) are replayed in batch order. Under `FSIM_KERNEL_MT_SHUFFLE` the plan's ownership claims are checked, and a private write to a foreign target throws `logic_error`.

Other changes:
- per-lane completion flags and epochs instead of clear loops;
- per-lane item state;
- cache-line aligned `LaneRun` and domain state;
- profiling counters no longer store to shared lines from lanes (`x += profile_ ? a : 0` was a shared store on every schedule call);
- `wide_store` sub-word NBAs are now tracked as NBA targets, and packed-array container NBAs key their packed and element slots (both were found by the shuffle ownership check);
- instance clustering for commit domains;
- diagnostics `FSIM_KERNEL_MT_FUSED=0` (log every triggered change instead of domain mode) and `FSIM_KERNEL_MT_TRACE` (pool dispatch TSC trace).

**Measurements.** 8-core PicoRV32 SoC (1,735,537 cycles, checksum `43a243a2`, equal to the host-built reference and xsim; simulate, minimum of 2):

| Simulate | t1 | t4 | t8 |
|---|---:|---:|---:|
| RISC-V SoC before (`v4c30`, `$readmemh` hosted) | 99 s | — | — |
| RISC-V SoC, domain time steps | 25.6 s | 15.8 s | 14.35 s |

- xsim takes 58 s on this design. At t8, simulate is ×1.79 faster than t1 and ×4.0 faster than xsim.
- The SoC's `$display` member stays serial on the leader (generic host op). A TB variant without it runs t8 in 13.25 s.
- Remaining limit is per-dispatch imbalance: the slowest lane averages ~8,950 TSC ticks per dispatch against a ~5,400 mean, with 2 dispatches per cycle. Cross-CCX cache fills at t8 are about 640 per cycle.
- Codec t4 2.45 s vs t1 2.87 s; LDPC unchanged (one domain holds the critical path).

**Validation.** ctest 1087/1087 normal, `FSIM_V4_STRICT=1`, `FSIM_KERNEL_VERIFY=1`, and `FSIM_KERNEL_THREADS=4 FSIM_KERNEL_MT_FORCE=1 FSIM_KERNEL_MT_SHUFFLE=1`. RISC-V, codec and LDPC are identical at t1/t2/t4/t8, with `FORCE`+`SHUFFLE`, inline, `FUSED=0` and `AFFINITY=0`. Sweep `v4c31` (frozen `e219e002`): nvc 1259, vhdl-compliance 65, vests 3663, ivtest 2640, verilator 2070, sv-tests 1495. The one loss against `b96x1` (`t_mem_packed`) is fixed in the follow-up commit and rerun; all 20 `$readmem` and packed-memory cases pass.

**Perf `v4c32b`** (`tools/perf.sh`, frozen `dbab5581`, default single thread): geomean ×3.551 vs xsim (`v4c30` ×3.663). codex 2.27–2.52 s ×4.02–4.58, mixed_codec 9.19 s ×2.74, mixed_throughput 4.52 s ×2.82, original_throughput 5.20 s ×3.11, original_codec 13.28 s ×2.16. The original_codec drop is in elaborate (samples 9.7–10.9 s, `v4c29` 8.4 s); simulate is unchanged at 2.2–2.4 s. A direct A/B of that elaborate (same workspace, phase profile on) takes 12.5 s on `v4c29`, 11.5 s on `v4c30` and 11.5 s on `v4c32`, so the drop is host variance (AOT code generation), not a regression.

**Next.** The hosted-process work (owner 2026-10-28): a census of every reason that keeps a process hosted, then those kinds move into the kernel. `v4c31` still has hosted processes in 3,507 of 7,626 cases (124 first reasons). `FSIM_PROFILE_KERNEL_BLOCKERS=1` (with `FSIM_PROFILE_PHASES`) prints every flag and unsupported operation of each rejected process (`static-kernel-blockers` rows), so the work can be ranked by the cases each step would close.

### 2026-10-28: domain-private settle (MT Phase 5) (`12facb6a`, sweep `v4c30`)

**Domains** (`build_parallel_plan`, proposal §2.4). Union-find joins combinational units in two ways:
- **Shared resources:** units that touch a common slot, container or host signal, where at least one of them writes it.
- **Notifications:** a writer and its whole-slot targets and ranged readers.

A component whose units all pass the lane code scan is a domain. Any other component stays in the global queue, and so does every unit if any combinational unit is opaque (`FSIM_KERNEL_MT_DOMAINS=0`: no domains). By construction no combinational notification crosses a domain boundary.
- The plan also marks the slots whose changes the leader must deliver (`slot_logged_`): a reader outside the domain, an output, edges, or waiters.
- Blocking `mem_write` became lane-eligible: its reference path writes through `slot_changed`.

**Settle.** A settle whose queued domain units span at least two domains and reach the cost threshold works in four steps:
1. **Move.** The queued domain units move into their domains' level queues. The shared queued flags are cleared; a unit's domain bit is its flag while the lanes run.
2. **Run.** Each lane settles whole domains with settle()'s snapshot passes, scheduling only inside its domain. It records each pass (level, first record) and each run (LaneRun). It logs only the changes on marked slots and its queued writes. Domains run largest first.
3. **Leader finish.** The leader finishes, on the domain's lane, what a lane cannot do: deoptimized or two-state runs (`finish_native`), and units without native code. The domain then continues on the leader in lane mode.
4. **Merge.** The leader merges the domains' passes with the serial units' passes by lowest level. Within a pass the order is global queue position, which is the serial kernel's order.
   - Domain records are replayed with combinational scheduling suppressed (`replay_external_`). Serial units run live.
   - A serial unit that wakes a domain unit throws `logic_error`.
   - Errors are rethrown at their record.
   - The evaluation limit counts in the merged order.
   - When nothing was logged and no serial unit is queued, the merge only counts evaluations.

Settle level batches are off when domains exist. Merged and flagged triggered batches stay on.

**Measurements** (simulate; codec `original_codec` seed 1831565813, LDPC `tb_decoder_long`; results identical at every thread count, with `FORCE`+`SHUFFLE`, and inline):

| Simulate | t1 | t2 | t4 | t8 |
|---|---:|---:|---:|---:|
| codec | 2.50 s | 2.37 s | 2.21 s | 2.26 s |
| LDPC | 1.68 s | 1.74 s | 1.77 s | 2.07 s |

- **Codec.** 728 domains plus 1 serial component of 42 units.
  - 12358 domain settles; 36587 settles are declined (below threshold).
  - 1.75M domain runs. Only 22 changes were logged, and 1062 settles needed a full merge.
  - Domain work: 516 ms inline. At t4 it inflates to 654 ms; the critical path is 178 ms and the pool phase 244 ms.
  - Leader time at t4 vs serial: settle 736 → 505 ms, triggered 329 → 229 ms, activations 1345 → 1001 ms (×1.34).
  - The rest of simulate (about 1.25 s) is load and code generation.
- **LDPC.** 9 domains; one domain holds the critical path (292 of 298 ms). No gain until process_28 is lane-sliced (deferred by the owner).

**Plan diagnostics.** `FSIM_KERNEL_MT_STATS` now also prints:
- the components by cost, and which unit makes a component serial;
- per settle, the domain settles, merges, work, critical path and run/merge time;
- the leader's settle, triggered and activation time.

**Validation.** ctest 1087/1087 normal, `FSIM_V4_STRICT=1`, `FSIM_KERNEL_VERIFY=1`, and `FSIM_KERNEL_THREADS=4 FSIM_KERNEL_MT_FORCE=1 FSIM_KERNEL_MT_SHUFFLE=1`. Sweep `v4c30` (frozen `12facb6a`): nvc 1259, vhdl-compliance 65, vests 3663, ivtest 2640, verilator 2071, sv-tests 1495, 0 failures (the same as `v4c29`).

**Perf `v4c29`** (`tools/perf.sh`, the Phase 2–3 commit): geomean ×3.655 vs xsim (`v4c28` ×3.681, noise). mixed_codec 8.93 s ×2.76, original_codec 10.96 s ×2.63, mixed_throughput 4.37 s ×2.88, original_throughput 5.14 s ×3.12, codex 2.06–2.52 s ×3.88–4.77.

**Perf `v4c30`** (`tools/perf.sh`, this commit, default single thread): geomean ×3.663 vs xsim (`v4c29` ×3.655). mixed_codec 9.18 s ×2.75, original_codec 12.07 s ×2.67 (xsim slower by the same factor: host load), mixed_throughput 4.57 s ×2.81, original_throughput 5.19 s ×3.06, codex 2.16–2.41 s ×4.06–4.61.

**Next.** A multi-core RISC-V SoC as the next go/no-go design (owner 2026-10-28): 8 PicoRV32 cores (ISC, downloaded to `.local-artifacts/riscv-mt`), a C program built with clang-22 for rv32im, a host-built reference for every report. The first run matched the reference and xsim (1,735,537 cycles), but simulate took 99 s against xsim's 58 s: `$readmemh` in an `initial` kept the loader on the host, so each core memory was host-owned and its bus process hosted. Kernel `$readmemh` support follows.

### 2026-10-27: snapshot settle, parallel level and triggered batches (MT Phases 2–3) (`85f50430`, sweep `v4c29`)

**Serial order.** Each `settle()` pass now takes a snapshot: every unit queued at the level when the pass starts, with their queued bits cleared first. The pass runs the snapshot in canonical order, and anything queued during it runs in a later pass. This is the last serial-order change the threads need (IEEE 1800-2023 4.7 leaves this order open; owner decision D4, option B).

**Threads.** `FSIM_KERNEL_THREADS=N` (default 1, which is the serial kernel) starts a pool of N lanes (`simir_static_kernel_pool.hpp`, `simir_static_kernel_parallel.cpp`). The calling thread is lane 0. One compare-and-swap on a packed word (epoch, count, next item) both claims items and checks the batch. Workers spin, then wait on the futex.
- **Plan** (`build_parallel_plan`, built at the first activation). Units are grouped by comb level, plus one group for all sequential members. For each unit, the plan collects the slots, containers and host signals its native code touches. It maps generic and step instructions through their SimIR operation: signal reads and writes, container reads and writes through private or `ReadContainerObject`-bound registers, `WriteContainerObjectElement`. A write plus any other touch of the same resource in one group makes every unit involved serial. An unknown operation makes its whole group serial.
- **Batches.**
  - A settle snapshot, or a triggered round (merged dispatch groups, or flagged members), runs its eligible units on the lanes in "lane mode". In lane mode, `slot_changed` logs the change (before and after words for slow-path slots, plus the edge bit), and `push_write`, `push_element_write` and `push_generic_pending` go to the lane's queues.
  - The leader then replays the units in canonical order. It sets the running member, partition and position, delivers each logged change through `slot_changed`, and moves the queued writes into the kernel queues. It also finishes deopts and errors through `finish_native` at the unit's place.
  - Ineligible units run live at their place in the replay.
- **Scratch.** Per-run scratch moved into `RunScratch`, one per lane. The kernel-global wide move and concat scratch caused a codec mismatch at 4 threads.
- **Off for:** VHDL and mixed designs, profiles, traces, the verifier and the debugger.
- **Switches** (all `FSIM_KERNEL_MT_*`):
  - `FORCE`: no cost threshold.
  - `MIN`: the cost threshold, in code size; default 2048.
  - `SPIN`: pause iterations before a worker sleeps; default 20000.
  - `SHUFFLE`: workers take items in a random order.
  - `INLINE`: the leader logs and replays without concurrency.
  - `PHASES`: a mask: 1 settle, 2 merged, 4 flagged.
  - `STATS`: batch statistics and plan diagnostics at teardown.

**Go/no-go on the large design (owner decision 3).** LDPC `tb_decoder_long`: 20 frames, 21440 cycles, checksum `8a01ac745376f2b0` at every thread count, with shuffle. The codec is the `original_codec` simulate phase.

| Simulate | t1 | t2 | t4 | t8 |
|---|---:|---:|---:|---:|
| LDPC | 1.57 s | 1.65 s | 1.71 s | 1.96 s |
| codec | 2.50 s | 2.46 s | 2.42 s | 2.55 s |

Threads give no net gain. The statistics show why:
- **LDPC.** 21440 triggered rounds of 519 sequential members each; 5.55M eligible runs.
  - Run phase: 154 ms inline, 90 ms at t4. Replay: about 125 ms either way.
  - Settle: 8.8M of its 11.8M comb runs fall in snapshots below the threshold. They average about 5 instructions each, so the per-unit batch overhead (about 13 ns) exceeds the work.
  - Inline mode, which has no concurrency, costs 1.75 s against 1.57 s serial. That 180 ms is more than the 70 ms that parallel execution saves.
- **Codec.**
  - Merged rounds: the run phase drops from 338 ms inline to 152 ms at t4. Settle: from 129 ms to 84 ms.
  - Replay costs 63 ms and 127 ms, and the log overhead about 130 ms.
  - Net: about 5% at t4.

Per-level and triggered batches parallelize only the generated code. Notification, scheduling and the replay stay on the leader, as proposal §2.4 predicted. A real gain needs Phase 5 (domain-private settle with push logs) or Phase 1 (VHDL rounds, whose effects are queued writes rather than notifications). The perf cases leave little room either way: elaboration (run with `--jobs 1`) is 3.6–9.6 s of the four RS cases, and simulate is 1.6–2.4 s.

**Validation.** Full ctest passes 1087/1087 in normal mode, with `FSIM_V4_STRICT=1`, with `FSIM_KERNEL_VERIFY=1`, and with `FSIM_KERNEL_THREADS=4 FSIM_KERNEL_MT_FORCE=1 FSIM_KERNEL_MT_SHUFFLE=1`. Sweep `v4c29` shows 0 losses against `b96x1`:
- Passes: nvc 1259, vhdl-compliance 65, vests 3663, ivtest 2640, verilator 2071, sv-tests 1495.

**Next (owner decision 2026-10-28).** Measure the domain structure first: instance subtrees merged across combinational edges, reported per case with the share of runs and notifications inside each domain. That data decides Phase 5.

### 2026-10-27: canonical within-level settle order, MT Phase 0 plan report (`9fe536ac`, sweep `v4c28`)

This is the first step of the multi-threading proposal (`.local-artifacts/v4-migration/design-opt/multithread-proposal.md`), under the owner's option B: canonicalize the serial order first.

**What changed.**
- **Canonical order.** `settle()` used to run each level's bucket in LIFO enqueue order. Each level now has a `LevelQueue`: a bitset over a fixed ascending list (comb members outside partitions by index, then partitions). Enqueue sets a bit and lowers the cursor; settle takes the lowest set bit. The order within a level is therefore a function of the design alone, not of which writer woke a member first. That is what threaded execution has to reproduce. The order among processes that are runnable together is undefined (IEEE 1800-2023 4.7; IEEE 1076-2019 14.7.5), so the change is exact.
  - A first version sorted each bucket before running it. That cost about 6% on LDPC (1.53 → 1.62 s). The bitset version measures 1.56–1.59 s, with identical run counts.
- **Plan report** (`FSIM_PROFILE_KERNEL_MT`, `report_mt_plan`). At kernel teardown it lists the units threading would schedule: partitions, loose comb members and sequential members. It also reports:
  - eligibility, by count and by measured cost (runs × code size);
  - ineligibility reasons: host stores, generic ops other than `Report`, step/deopt/suspend, memory copies, uncompiled members, generic mode, members that rewrite a signal;
  - sequential slots with more than one writer unit;
  - domains: union-find over comb writer → comb reader edges, with deferred-write slots cut. Writers of one comb slot share a domain;
  - a t2..t16 bound from the largest domain, and the top 8 domains with their heaviest unit.

**Phase 0 numbers.**

| Design | Comb units | Eligible comb cost | Seq units eligible | Domains | Largest domain | Comb bound @8 |
|---|---:|---:|---:|---:|---:|---:|
| original_codec | 2798 | 100% | 253 / 100% | 1378 | 6.5% | ×8 |
| LDPC, 20 frames | 1556 | 61% | 519 / 99.8% | 1041 | 43.8% | ×2.28 |

- On LDPC, 39% of comb cost is in 6 units that rewrite a signal. Most of it is `process_28`, the memory-control `always_comb`. Its domain also holds the lanes' port actuals.
- The batch model for original_codec is ×2.24 at 8 threads: settle 764 ms, triggered 417 ms, residue 308 ms.
- The largest single LDPC member is still the lane-math `always_comb` (0.39 s serial).

**LDPC and codec.** The LDPC checksum is unchanged (`8a01ac745376f2b0`), and codec parity holds (ok=11 done=1 pass=75).

**Validation.** Full ctest passes 1087/1087 in normal mode, with `FSIM_V4_STRICT=1`, and with `FSIM_KERNEL_VERIFY=1`. Sweep `v4c28` shows 0 losses against `b96x1`:
- Passes: nvc 1259, vhdl-compliance 65, vests 3663, ivtest 2640, verilator 2071, sv-tests 1495.

`tools/perf.sh` campaign `v4c28` (3 samples, `v4_o2_aot`) is within noise of `v4c27` on every case. The geometric mean of the × xsim ratios is 3.68 (was 3.66):

| Case | v4c27 fsim | × xsim | v4c28 fsim | × xsim |
|---|---:|---:|---:|---:|
| mixed_codec | 9.14 s | 2.79 | 9.95 s | 2.77 |
| original_codec | 11.47 s | 2.62 | 12.02 s | 2.67 |
| mixed_throughput | 4.48 s | 2.93 | 4.78 s | 2.84 |
| original_throughput | 5.30 s | 3.15 | 5.50 s | 3.16 |
| codex reference/throughput (6 cases) | 2.22–2.57 s | 3.98–4.67 | 2.17–2.47 s | 3.96–4.66 |

**Next.** The serial order changes once more before threads run: `settle()` will run a snapshot of each level (every unit queued at that level when the pass starts) before anything queued during the pass. Units of one level share no slot, so a snapshot can run on worker threads that log their notifications, and the leader replays the logs in canonical order.

### 2026-10-27: SV calls in static members, SCC levels, always_comb written exclusion (`965ac9e7`, sweep `v4c27`)

The work came out of multi-threading Phase 0 on LDPC. The batch profile showed that LDPC's time sits in a few processes that were not static members, and in levelization that serialized everything downstream of a cycle.

**What changed.**
- **SCC-condensed levels** (`static_kernel_detail::condensed_levels`; used by the kernel constructor and `build_partitions`).
  - Kahn layering used to give every node it could not place its own level, in index order: a cycle's members and everything after them. On LDPC that was 128 lane port actuals per time step, run as 4.66M batches of one.
  - A member outside every cycle now takes its longest-path depth. The members of one cycle take consecutive levels in index order, and the nodes after a cycle start past its last level.
- **SystemVerilog calls in static members** (`static_kernel_inline_calls`, `simir_static_kernel_analysis.cpp`). A combinational or sequential SV member may now call functions:
  - Each non-recursive call whose frames are `native_isolated` is expanded in place: the callee's code replaces the `Call`, each `Return` becomes a jump to the return target, and the frame push and pop are dropped. The compiled kernel already elided those frames, so the expanded program runs the same operations in the same order (IEEE 1800-2023 13.4).
  - The planner checks operation support on the expanded program. The kernel applies the same deterministic rewrite at construction, so the plan format is unchanged.
  - LDPC's lane-math and v-math `always_comb` blocks and its main `always_ff` used to run as behavioral threads, because they call `sat_msg`, `magnitude` and similar functions. They are now static members.
- **`always_comb`/`always_latch` sensitivity** (`lowerer_hir_process.cpp`). The implicit sensitivity now leaves out what the block, or a function it calls, writes at static positions: whole-signal or constant-slice writes that cover the dependency (IEEE 1800-2023 9.2.2.2.1 a), 9.2.2.3). The new flag `excludes_written_dependencies` is set only for source `always_comb`/`always_latch`, not for the derived driver processes that share `always_comb_or_latch`. LDPC's module-scope loop temporaries (`lane_math`, `variable_index`, `q_wide`, …) then have no readers and become silent slots (plain stores).
- **Partitions.** A member with a loop in its body stays out of its instance's partition. Otherwise the lane-math loop joined all 128 lanes' cones into one 1163-member component, which reran whole 114k times (simulate 2.8 s).
- **Assertions.** Non-failure `Report` (an immediate assertion's `$info/$warning/$error`) is admitted in SV sequential members. The per-lane RAM assertion blocks were behavioral threads only because of it.
- **Profiles.**
  - `FSIM_PROFILE_KERNEL_BATCHES` now also names the members behind batches of one (count and time).
  - `FSIM_PROFILE_KERNEL_SLOTS` ranks slots by change count, with their notify shape.
  - `FSIM_PROFILE_KERNEL` prints `levels=` and `cyclic_members=`.

**LDPC, 20 frames.** The checksum is unchanged (`8a01ac745376f2b0`).
- Simulate: 1.77 s → 1.53 s.
- Slot changes: 58.3M → 33.4M.
- Batch model at 8 threads: ×1.32 → ×1.86. Settle is 1.14 s and triggered 0.40 s; the residue is 0.22 s (was 0.67 s).
- The largest remaining batch of one is the lane-math `always_comb`: 21.6k runs, 0.39 s. It is one member that loops over 128 lanes, so member-level threading cannot split it.

**Validation.** Full ctest passes 1087/1087 in normal mode, with `FSIM_V4_STRICT=1`, and with `FSIM_KERNEL_VERIFY=1`. Codec parity holds (ok=11 done=1 pass=75). Sweep `v4c27` shows 0 losses against `b96x1`:
- Passes: nvc 1259, vhdl-compliance 65, vests 3663, ivtest 2640, verilator 2071, sv-tests 1495.

`tools/perf.sh` campaign `v4c27` (3 samples, `v4_o2_aot`, end-to-end median; noise clear on every case). Every case is within noise of `v4c26`; the campaign designs gain little from this change:

| Case | v4c26 fsim | × xsim | v4c27 fsim | × xsim |
|---|---:|---:|---:|---:|
| mixed_codec | 9.29 s | 2.76 | 9.14 s | 2.79 |
| original_codec | 11.92 s | 2.56 | 11.47 s | 2.62 |
| mixed_throughput | 4.47 s | 2.91 | 4.48 s | 2.93 |
| original_throughput | 5.20 s | 3.16 | 5.30 s | 3.15 |
| codex reference/throughput (6 cases) | 2.11–2.57 s | 3.94–4.56 | 2.22–2.57 s | 3.98–4.67 |

The geometric mean of the × xsim ratios went from 3.65 to 3.66.

### 2026-10-27: SystemVerilog module-function body memo, end of the codec elaboration work (`a8e0eda7`, sweep `v4c26`)

**What changed.**
- **Module-function bodies** (`lowerer_hir_callable.cpp`, `lowerer_hir_callable_memo.cpp`, `hierarchy_sv_processes.cpp`). A SystemVerilog function declared at module level is now recorded and replayed like a package VHDL function. The key adds the instance path: `module-function|<frame key>|instance:<path>`. `HierarchyBuilder` sets the path for the processes of the unit's root scope; generated-scope processes stay unscoped. Formal debug names are logged and replayed too (`hir_callable_formal_debug_name`), since the first version refused every body over them. original_codec still refuses 11 bodies each for side state and for `CallableFramePush`.
- **Region graph** (`simir_region_graph.cpp`). `ownership_matches_operations` expands each operation at most once; it used to expand some three times. That cost about 0.8G per elaboration.
- **Path codec** (`application_hierarchy_path_codec.cpp`). `validate_path` skips 8-byte words that are all printable ASCII.
- original_codec elaboration: 35.83G → 34.69G instructions.

**Validation.** Full ctest passes 1087/1087 in normal mode, strict mode, and with `FSIM_HIR_BODY_MEMO_VERIFY=1` (0 mismatches). Sweep `v4c26` shows 0 losses against `b96x1`:
- Passes: nvc 1259, vhdl-compliance 65, vests 3663, ivtest 2640, verilator 2071, sv-tests 1495.

`tools/perf.sh` campaign `v4c26` (3 samples, `v4_o2_aot`, end-to-end median; noise clear on every case). xsim ran slower than in `v4c25` as well, so compare the ratios:

| Case | v4c25 fsim | × xsim | v4c26 fsim | × xsim |
|---|---:|---:|---:|---:|
| mixed_codec | 9.39 s | 2.76 | 9.29 s | 2.76 |
| original_codec | 11.31 s | 2.55 | 11.92 s | 2.56 |
| mixed_throughput | 4.52 s | 2.91 | 4.47 s | 2.91 |
| original_throughput | 5.35 s | 3.13 | 5.20 s | 3.16 |
| codex reference/throughput (6 cases) | 2.22–2.62 s | 3.86–4.45 | 2.11–2.57 s | 3.94–4.56 |

The geometric mean of the × xsim ratios went from 3.59 to 3.65.

**Where original_codec's time goes now, and why this line of work stops here.** In the campaign, elaborate takes 8.4 s of the 11.3 s:
- **Front end and publish, about 4.9 s.** The remaining costs are spread out:
  - SV expression queries (width, signedness, domain) total about 3.0G. Each is a chain of classifier probes.
  - 7.8k SV concurrent-template misses cost about 4.9G. They come mostly from generate iterations whose overlays really do differ.
  - The rest is flat.
- **AOT native code generation, about 3.3 s** under `--jobs 1`. Cold templates take 2.46 s even at O0 with fast ISel:
  - The cold module holds 983k LLVM instructions. Five testbench processes of about 85k each are one testbench compiled once per parameter set (register widths differ).
  - The fixture's `perf_seed_for` case table is only about 16k of each. A switch lowering of `case` would save about 4% of cold IR.
  - Removing duplicate constant GEPs within a block would save under 2%.
  - In `llc -time-passes`, instruction selection takes 35%, the fast register allocator 13% and the assembly printer 10%, roughly in proportion to IR size.
- **The AOT reload, about 0.5 s.** `--aot` reloads the artifact it has just written. The in-memory project cannot stand in for it, because publishing moves the design and the HIR out of it.

None of these is a contained cut, so the codec elaboration work stops at this point and multi-threading Phase 0 starts.

**Multi-threading Phase 0, first measurement.** `FSIM_PROFILE_KERNEL_BATCHES=1` (with `FSIM_PROFILE_KERNEL`) reports the batches a parallel kernel could run at once. A batch is one visit of a settle level, or one triggered round. For each size class (log2) the report gives the batches, units and time. It also models the time per thread count: each batch's time is divided over min(threads, size) workers, a barrier pair is added, and the serial residue outside batches is kept. `FSIM_PROFILE_KERNEL_BARRIER_NS` sets the barrier cost (default 500).
- **Barrier micro-benchmark** (spin fork/join, scratchpad `mt/barrier_bench.cpp`). Per pair with no work: 98 ns at 2 threads, 188 ns at 4, 380 ns at 8. With 2 µs of work per worker the overhead is 248, 322 and 512 ns.
- **original_codec.** Activation time is 1.80 s:
  - in batches: settle 0.73 s, triggered 0.69 s;
  - residue 0.38 s;
  - batches of 128+ units: 0.77 s;
  - modeled speedup: ×1.49 at 2 threads, ×2.08 at 4, ×2.55 at 8, ×2.85 at 16.
- **LDPC, 20 frames.** Activation time is 2.65 s:
  - batches of one: 0.99 s, from 4.66M batches (47 per time step);
  - residue: 0.94 s;
  - modeled speedup: ×1.29 at 8 threads.
  - Cause: the per-lane memories (`g_lane[*].u_app`, `u_channel`) run as behavioral threads, 256 per time step. Each thread run wakes its own combinational unit, which runs as a batch of one before the next thread runs. Level batching therefore finds no width.
  - So LDPC needs the threads of a time step batched first (all ready threads, then one settle), or their processes made members.
- These models are upper bounds. They ignore commit serialization and intra-batch blocking-write order.

### 2026-10-27: compiled SystemVerilog constant functions (`0a3d90ef`, sweep `v4c25`)

**What changed** (`src/elaboration/hierarchy_sv_constant_program.{hpp,cpp}`, `hierarchy_sv_constant_evaluator.cpp`). A constant function whose formals, locals and result hold at most 64 bits is now compiled once per specialization to register code, which later calls run in place of the interpreter.
- **Folding.** Subexpressions that read no frame value are folded at compile time by `evaluate()` itself. A fold is refused if it read a frame active at compile time, a hierarchy identity, or work units. Frames pushed by calls inside the fold are its own (`frame_read_floor_`), so a fold may call other constant functions.
- **Semantics.** The remaining expressions mirror the evaluator: binary operand contexts and extensions (`evaluate_binary`, `small_binary`), unary operators, `?:`, `$signed`/`$unsigned`, bit-selects and part-selects (`normalized_index`), and concatenation/replication.
- **Statements.** Assignments are converted to an explicit integral type as `assign_target` does, and bit and part writes are supported. So are `return`, `if`, blocks with locals, `for`/`while`/`do`/`repeat` with `break`/`continue`, and exact or wildcard `case`.
- **Value profiles.** Each slot's profile (width, signedness, domain, nominal type, packed range) is fixed at compile time. A slot that takes more than one profile is checked at every read.
- **Fallback.** A run is abandoned, and the call interpreted as before, whenever its value would hold an x or z bit, a profile it was not compiled for, a negative shift count, or a non-integer part-select index.
- **Sharing.** Programs are shared like `unit_calls` (`SpecializationConstants::unit_programs`).
- **Controls.** `FSIM_SV_CONST_PROGRAM=0` disables the path. `FSIM_SV_CONST_PROGRAM_VERIFY=1` runs both paths on every call and aborts on any difference. `FSIM_SV_CONST_PROGRAM_TRACE` reports compiled and refused functions.
- original_codec: 80 functions compiled. `gen_poly` and `gen_table` were refused because they hold wide values. Elaboration instructions went from 41.25G to 35.83G (−13%). In callgrind, constant evaluation went from 6.68G to 1.33G.

**Measured.** original_codec elaborates in 9.62 s with AOT and simulates in 2.31 s, and the transcript is unchanged (ok=11, done=1, pass=75). LDPC simulates in 1.98 s, and checksum `8a01ac745376f2b0` is unchanged.

**Validation.** Full ctest passes 1087/1087 in normal mode, strict mode, and with `FSIM_SV_CONST_PROGRAM_VERIFY=1` (0 mismatches). Sweep `v4c25` shows 0 losses against `b96x1`:
- Passes: nvc 1259, vhdl-compliance 65, vests 3663, ivtest 2640, verilator 2071, sv-tests 1495.

`tools/perf.sh` campaign `v4c25` (3 samples, `v4_o2_aot`, end-to-end median). The host was quieter than for `v4c24`, and the unchanged codex cases ran 4–8% faster, so the ratios are the better comparison:

| Case | v4c24 fsim | × xsim | v4c25 fsim | × xsim |
|---|---:|---:|---:|---:|
| mixed_codec | 10.14 s | 2.68 | 9.39 s | 2.76 |
| original_codec | 12.97 s | 2.48 | 11.31 s | 2.55 |
| mixed_throughput | 4.93 s | 2.79 | 4.52 s | 2.91 |
| original_throughput | 5.65 s | 3.10 | 5.35 s | 3.13 |
| codex reference/throughput (6 cases) | 2.42–2.72 s | 3.81–4.26 | 2.22–2.62 s | 3.86–4.45 |

The geometric mean of the × xsim ratios went from 3.48 to 3.59.

**Next.** callgrind on `v4c25` totals 37.4G instructions:
- 2.99G go to lowering SystemVerilog function bodies. Most of it is `mul_by_basis`, called from generate-loop continuous assigns; one body is lowered 160 times.
- 1.6G go to expression widths.
- 1.0G go to the interpreted constant calls that remain.

### 2026-10-27: generate-iteration sharing (`52b7fc26`, sweep `v4c24`)

**Elaboration item 3: queries shared between generate iterations.** Every iteration of a VHDL `for ... generate` gets its own specialization, which differs from its siblings only in hierarchy identity values (the iterator). Two parts:
- **Family memo** (`src/semantic/compiled_design_specialization.cpp`, `compiled_design_resolver.cpp`). Sibling iterations now share one resolution memo, registered by their identity names. A query uses the shared memo only when it reads nothing that varies by iteration:
  - type identities always;
  - an effective subtype when its type mark, resolution function, attribute dimension and constraint expressions are iteration-independent;
  - an integral expression when it names no iterator and no declaration of an enclosing iterative region.
- **Statement templates** (`src/elaboration/hierarchy_builder.cpp`). A concurrent statement inside a generate body is *iteration-invariant* when it names no iterator, no non-signal region declaration, and no signal whose subtype varies. Such a statement takes a template key with each `(...)` of its path replaced by `(*)`, so the second and later iterations replay the first one's lowering. Replay requires the overlay to be equal apart from hierarchy identities.
- `FSIM_VHDL_ITERATION_TEMPLATES=0` disables the statement templates and `FSIM_VHDL_ITERATION_TRACE` prints the decisions. The `concurrent-process-template` census prints `iteration_hits=`.
- mixed_codec: the family memo saves 3.0% of elaboration instructions (34.05G to 33.04G). Only 13 of 58 generate-body statements are invariant. Their 146 iteration hits replaced existing cross-instance hits, so the number of lowered statements stayed at 3928. Snapshots are byte-identical to `v4c23`.

**Measured**, `--jobs 1`: mixed_codec elaborates in 7.65 s and simulates in 1.85 s; original_codec 10.50 s and 2.35 s; LDPC simulates in 2.04 s with its checksum unchanged. The wall times are noisy under host load, so the instruction count is the better comparison.

**Validation.** Full ctest passes 1087/1087 in normal and strict mode. `vhdl_composite_operation_application_test` gains a generate body with per-iteration constants, slices and a subtype that varies by iteration. Sweep `v4c24` shows 0 losses against `b96x1`:
- Passes: nvc 1259, vhdl-compliance 65, vests 3663, ivtest 2640, verilator 2071, sv-tests 1495.

`tools/perf.sh` campaign `v4c24` (3 samples, `v4_o2_aot`, end-to-end median). Both simulators ran 2–9% slower than in `v4c23` on a busier host, so the ratios are the better comparison:

| Case | v4c23 fsim | × xsim | v4c24 fsim | × xsim |
|---|---:|---:|---:|---:|
| mixed_codec | 10.09 s | 2.61 | 10.14 s | 2.68 |
| original_codec | 12.12 s | 2.44 | 12.97 s | 2.48 |
| mixed_throughput | 4.83 s | 2.83 | 4.93 s | 2.79 |
| original_throughput | 5.45 s | 3.01 | 5.65 s | 3.10 |
| codex reference/throughput (6 cases) | 2.26–2.72 s | 3.84–4.28 | 2.42–2.72 s | 3.81–4.26 |

The geometric mean of the × xsim ratios is 3.48, unchanged.

**Next: the SystemVerilog side of original_codec** (callgrind on `v4c24`, 42.7G instructions):
- The constant evaluator costs 6.4G. Lowering folds `alpha_pow_fn(PRIM_POW * apg)` in every generate iteration. Each call has distinct arguments and loops up to 255 times, at about 20k instructions per iteration.
- 3.0G go to lowering 431 SystemVerilog function bodies again in every process that calls them. The item 2 body memo covers VHDL package functions only.
- 1.6G go to uncached SystemVerilog expression widths.
- 1.1G go to SHA-256 of object source payloads and cache keys.

### 2026-10-27: shared package function bodies, fast-tier codegen cuts (`c620a92d`, sweep `v4c23`)

**Elaboration item 2: callable body sharing** (`src/elaboration/lowerer_hir_callable_memo.cpp`). Process lowering now keeps the SimIR body of an automatic VHDL package function, keyed by its callable key. A later process calling the same function with the same key replays that body: registers are renumbered, frame push sites patched, and debug locals, scalar ranges and expression profiles restored.
- A body is recorded only when it is self-contained. That means:
  - it has no signal or shaped formals;
  - it has no class, interface or protected receivers;
  - it has no static variables or enclosing identity;
  - generic bindings are limited to static integer actuals;
  - its operations are all pure register operations or control flow.
- Recording is refused when lowering the body changed any other lowerer state, for example when it lowered nested callables.
- `FSIM_HIR_BODY_MEMO_VERIFY=1` lowers every body fresh and aborts if the replay differs. `FSIM_HIR_BODY_MEMO_TRACE` prints refusals.
- mixed_codec: 694 of 1314 bodies are replayed, and body lowering went from 593 to 419 ms. The remaining refusals:
  - 53 bodies lower nested calls;
  - 53 bind non-integer generics;
  - 50 are not declared in a package.

**Codegen.** These cuts apply to the fast tier only:
- `dag-maps-huge-region` defaults to 100.
- Reductions no longer use `ctpop`.
- An i1 select with a constant arm becomes and/or.

**Measured**, `--jobs 1`:

| Design | Elaborate | Simulate | Before (v4c22) |
|---|---:|---:|---:|
| mixed_codec | 7.52 s | 1.86 s | 9.34 s elaborate |
| original_codec | 10.18 s | 2.29 s | |
| LDPC (checksum unchanged) | | 2.03 s | |

All transcripts are unchanged.

**Validation.** Full ctest passes 1087/1087 in normal mode, strict mode, and with `FSIM_HIR_BODY_MEMO_VERIFY=1` (0 mismatches). Sweep `v4c23` shows 0 losses against `b96x1`:
- Passes: nvc 1259, vhdl-compliance 65, vests 3663, ivtest 2640, verilator 2071, sv-tests 1495.

`tools/perf.sh` campaign `v4c23` (3 samples, `v4_o2_aot`, end-to-end median). xsim ran 4–8% slower than in `v4c22`, so the ratios are the better comparison:

| Case | v4c22 fsim | × xsim | v4c23 fsim | × xsim |
|---|---:|---:|---:|---:|
| mixed_codec | 10.39 s | 2.39 | 10.09 s | 2.61 |
| original_codec | 11.67 s | 2.44 | 12.12 s | 2.44 |
| mixed_throughput | 5.27 s | 2.40 | 4.83 s | 2.83 |
| original_throughput | 5.35 s | 3.04 | 5.45 s | 3.01 |
| codex reference/throughput (6 cases) | 2.31–2.72 s | 3.67–4.11 | 2.26–2.72 s | 3.84–4.28 |

The geometric mean of the × xsim ratios rose from 3.31 to 3.48. The codec cases are still below 3×. Item 3, query sharing across generate iterations, is next.

### 2026-10-27: elaboration items, runtime-bounded slice actuals (`af8506f6`, `9dfccd9c`, `91424a92`, `a0584d31`, sweeps `v4c21`, `v4c22`)

This entry covers the six architectural elaboration items the owner ordered before multi-threading, plus kernel work on the LDPC decoder.

**Kernel** (`af8506f6`, `91424a92`). LDPC decoder, 20 frames: simulate went from 5.96 s to 4.15 s, then to 2.0 s. The checksum is identical.
- Slots with many ranged readers index those readers by bit chunk.
- Blocking element and dynamic stores write in place.
- Template tiers weigh loop bodies by estimated trip count. A loop template of up to 4096 instructions gets the optimizing backend.
- Locals stay in registers across call/ret and resume entries.

**Lowering** (`9dfccd9c`).
- A rank-one array read with a dynamic index uses the index as is; an out-of-range read yields the default (IEEE 1800-2023 7.4.6).
- A rank-one write is guarded by one range compare.
- Static VHDL for loops run as loops however short. `FSIM_VHDL_UNROLL_FOR_LIMIT` and `FSIM_SV_UNROLL_FOR_LIMIT` are diagnostic overrides.

Sweep `v4c21` lost nvc `issue351`. A procedure call whose array actual is sliced by the loop parameter was lowered only with static slice bounds.

**Runtime-bounded slice actuals** (`a0584d31`). An unconstrained array formal whose slice actual has bounds known only at run time now takes the slice's own index range (IEEE 1076-2008 4.2.2.2, 8.5).
- The actual is passed as a shaped value, using the new `VhdlShaped` `slice` operation. The body reads its attributes and elements at run time.
- This holds for procedures and functions, and for slices of static length with dynamic bounds (`q(k to k + 4)`), which v4c21 rejected even with unrolling.
- `issue351` passes with loops kept. A regression case is in `fsim.application.vhdl_composite_operations`.
- One gap remains: an ieee function on a type-converted runtime-length slice, e.g. `to_integer(unsigned(v(a downto 4)))`. v4c21 rejects it too.

**Elaboration items**, all in `a0584d31`. Details are in `.local-artifacts/v4-migration/elab/`.
1. SystemVerilog constant functions: a call memo per distinct argument values, shared across a unit's derived specializations. It applies only when the call read no hierarchy state, and a hit charges the stored work units. The effect on original_codec is small, because the generate iterations pass different arguments.
2. Callable body sharing across processes: not yet done.
3. Generate query sharing: not yet done.
4. Native kernel codegen splits the template set across `--jobs` and builds the modules in parallel.
5. Runtime-state encoding into an in-memory buffer: original_codec encode went from 681 to 665 ms, within noise. It is kept as a cleanup.
6. The large original_codec templates are different parameterizations (decoder widths 8 and 4, immediates 255 and 15), not near-duplicates. Merging them would need width-parametric templates; item 4 covers their cost. `FSIM_KERNEL_DIFF_TEMPLATES` prints field-wise template differences.

**Measured.** mixed_codec, unroll limit 0 vs 7: elaborate 9.9 s vs 10.1 s, simulate 1.93 s for both, transcript ok=11 pass=75.

`tools/perf.sh` campaign `v4c22` (3 samples, `v4_o2_aot`, end-to-end median against `v4-c21a`):

| Case | v4-c21a fsim | × xsim | v4c22 fsim | × xsim |
|---|---:|---:|---:|---:|
| mixed_codec | 17.32 s | 1.45 | 10.39 s | 2.39 |
| original_codec | 19.04 s | 1.52 | 11.67 s | 2.44 |
| mixed_throughput | 5.23 s | 2.47 | 5.27 s | 2.40 |
| original_throughput | 5.30 s | 3.07 | 5.35 s | 3.04 |
| codex reference/throughput (6 cases) | 2.37–2.72 s | 3.64–4.27 | 2.31–2.67 s | 3.67–4.11 |

The codec cases are still below 3×. Their remaining cost is elaboration, which items 2 and 3 address.

Full ctest passes 1087/1087 in normal and strict mode. Sweep `v4c22` shows 0 losses against `b96x1`.
- Passes: nvc 1259, vhdl-compliance 65, vests 3663, ivtest 2640, verilator 2071, sv-tests 1495.

### 2026-10-27: elaboration cuts, lookup indexes and lowering memos (`e9532075`, `f5ff3314`, sweeps `v4c19`, `v4c20`)

This continues the end-of-plan elaboration work (owner ordering: elaboration first, then multi-threading). Measurements are mixed_codec elaborate without `--aot`, `--jobs 1`.

**Lookup indexes and container copies** (`e9532075`, 47.04G → 42.06G instructions).
- `CompiledDesign`'s lookup indexes now record each unit's identity check and each scope's visible VHDL units. `find_unit` and `vhdl_lookup_units` no longer re-derive them per query.
- A scratch VHDL elaboration program copies the design's container objects only when it actually runs, not when the memo already holds its value.
- Container validation scans element unknown bits only for two-state or scalar element types, the only case where they are rejected. It had called `bval_words` 27M times.
- The per-scope expression resolution cache holds 16384 entries.

**Lowering memos** (`f5ff3314`, 42.06G → 40.07G).
- `hir_vhdl_array_selection` results, absent ones included, are kept under the VHDL query key that widths and shapes already use (scope, callable, binding frames, unrolled loops).
- `hir_generic_actual` uses the expression resolution cache that `hir_referenced_declaration` keeps.
- A VHDL simple name the resolver leaves unresolved outside any package keeps its root lookup per binding-frame state. A generate parameter used to be resolved about 40 times per statement.
- On a trivial generate of 64 `o(i) <= '1' when sel(i) = '1' else '0'` statements, lowering went from 15.5 to 10.1 ms.

**Measured** (elaborate without `--aot`, best of 3 task-clock):

| Case | v4c18 instructions | v4c20 instructions | v4c18 task-clock | v4c20 task-clock |
|---|---:|---:|---:|---:|
| mixed_codec | 47.04G | 40.07G | 4.72 s | 4.34 s |
| original_codec | 46.64G | 45.78G | 5.59 s | 5.65 s |
| mixed_throughput | 13.78G | 12.75G | 1.62 s | 1.52 s |

**What remains** (callgrind). Each item needs an architectural change rather than another memo:
- **Callable bodies are lowered once per process.** On mixed_codec that is 8.3G (19%). One small `numeric_std`-style function is lowered 845 times, because each concurrent statement is its own process with its own program. Sharing a body needs a replay that remaps every operand kind (registers, frames, instruction targets); `offset_registers` in cone fusion covers only a subset.
- **Generate iterations share nothing.** Each iteration has its own Lowerer and its own specialized unit with the parameter folded in. Every subtype, shape and selection is therefore recomputed per iteration, about 600k instructions for a trivial statement. Sharing needs a proof that a query does not read the iteration's actual.
- **SystemVerilog constant functions** (original_codec 10G, 21%). Loop-heavy GF(2^m) functions such as `alpha_pow_fn` are evaluated per generate iteration at about 13k instructions per loop iteration. Repeat evaluations already hit the per-specialization memo. A cross-instance call memo would need every specialization read the evaluator makes recorded as a dependency.
- Runtime-state encoding: 4.3G on original_codec, about 1.2G of it single-field `Writer::raw` appends.

Full ctest passes 1087/1087 in normal and strict mode at both commits. Sweeps `v4c19` and `v4c20` show no losses against `b96x1` (nvc `case11` and `issue705` excluded) or against the previous sweep.
- Passes: nvc 1259, vhdl-compliance 65, vests 3663, ivtest 2640, verilator 2071, sv-tests 1495.

### 2026-10-27: `%m` in shared templates, workspace file root (`b6c49426`, sweep `v4c18`)

Two bugs found while building the larger multi-threading benchmark (the LDPC P=128 decoder, `.local-artifacts/v4-migration/mt-bench/ldpc/tb_decoder_long.sv`). Both are older than v4 and affect the interpreter and the v4 kernel alike.

**`%m` in instances that share a specialization** (IEEE 1800-2023 21.2.1.6).
- Lowering writes the scope's path into the program text of `$display("%m")`, `$fwrite`, `$sscanf` with `%m`, `'path_name`/`'instance_name` and context DPI call identities.
- The process-template caches then replayed that program for later instances of the same specialization, remapping only signals. Every `always` block in such instances printed the first instance's path.
- The Lowerer now counts lowerings that read the instance path (`hir_instance_path_uses`). The SystemVerilog process, generated-process and concurrent-statement caches, and the VHDL process/concurrent cache, refuse to share a process whose lowering read it.
- Fixture `sv_hierarchy_format_shared_instances` covers this: two plain instances and two generate-loop instances.

**User files resolve in the workspace** (owner decision, 2026-10-27).
- Files a simulation names (`$fopen`, `$readmemh`, `$coverage_save`) resolve against the workspace, the directory the run starts in. This holds for design and snapshot runs alike; `--file-root` overrides it.
- Before, a design elaborated without a file root read every file as missing, so `$readmemh` silently loaded nothing. Snapshot runs resolved files against the snapshot's revision directory.
- A run with no file root now raises an error instead of returning a zero handle. A `$readmemh` file that cannot be opened is reported as `cannot open read-memory file`.
- `workspace_application_test` now expects the coverage database in the workspace.

With these fixes, the LDPC testbench (10 frames) matches xsim: checksum `bea9da86287aabd0`, 10720 cycles. It runs in 3.2 s on v4.

Full ctest passes 1087/1087 in normal and strict mode.
- **Sweep `v4c18`:** no losses against `b96x1`.
  - Passes: nvc 1259, vhdl-compliance 65, vests 3663, ivtest 2640, verilator 2071, sv-tests 1495.
  - nvc `case11` and `issue705` stay excluded.

### 2026-10-27: end-of-plan perf, elaboration cuts (`d4ab0a42`, `ea052048`, sweeps `v4c16`, `v4c17`)

The design-level phases are done, so the perf work held for the end of the plan begins. It targets elaboration, the largest phase. The baseline is `v4c15`; a callgrind profile of `original_codec` elaborate without `--aot` showed 51.6G instructions.

**Kernel codegen at elaborate (`--aot`).**
- **Lazy operation tiers.** A compiled member, VHDL included, no longer gets an AOT operation tier. A VHDL member that deoptimizes compiles its tier on demand; the perf cases have no deopts. On mixed_codec this removed a 480-tier batch (0.62 s).
- **VHDL shape sharing.** VHDL units now join step-2 shape groups. Where group members differ in a `load_field`, `load_field9` or `store_vhdl` offset, the offset becomes a binding: `with_bound_offset` at run time, a bound-offset plane read and a deferred store in codegen. Constants stay unparameterized when a VHDL unit carries a `'U'`-tracking flag (`imm_b`), so the two-state rule for unknown constants holds.
- On mixed_codec: eager templates 1963 → 864, eager KInsts 250k → 173k, full templates 1256 → 636, native stage 4.77 → 3.31 s.

**Trusted reload.** `elaborate --aot` reloads the design it has just published through `load_design_artifact_for_simulation`, which is trusted, as in simulate. Artifact load: original_codec 1.27 → 0.53 s, mixed_codec 0.37 → 0.16 s.

**Frontend.**
- `truth()` in the constant evaluator reads the aval/bval planes a word at a time instead of calling `get_logic9` per bit. That was 13.4M calls on original_codec.
- `pack_container_signal_value` writes four-state leaves into the planes a word at a time instead of one `insert_bits` per leaf. That was 2.6M calls (1.76G) from declaration materialization.
- **Library-object checksums** use XXH64 (owner, 2026-10-27). The checksums of compiled-HIR, native and auxiliary payloads are now `xxh64:`; verifying them with SHA-256 cost about 1.5G per codec elaborate. Validators accept either spelling.
  - Source entries stay SHA-256, because an object source's checksum is also its `CheckedSource` content digest. That digest must equal the direct path's, or specialization cache keys depend on how the design was loaded (`mixed_conversions` test).

**Measured** (perf stat, elaborate with `--aot`, quiet host):

| Case | v4c15 instructions | v4c16 instructions | v4c15 task-clock | v4c16 task-clock |
|---|---:|---:|---:|---:|
| mixed_codec | 113.5G | 87.8G | 11.55 s | 9.1–9.6 s |
| original_codec | — | 89.0G | 12.20 s | 11.3 s |

Simulate is unchanged: instruction counts are within 1%, and simulate compiles no new code. The three perf cases are byte-identical; object paths in messages differ only by digest.

**What remains in elaboration** (callgrind, without `--aot`):
- constant-function evaluation of generate-local localparams: about 11.5G, from loop-heavy GF(2^m) functions (`alpha_pow`, `calc_alpha_pow`) evaluated per generate iteration;
- HIR process lowering: about 16G;
- runtime-state encoding: about 4.3G;
- `CacheKeyBuilder` SHA-256: about 0.37G.

**Long constant-bound `for` loops** (`ea052048`). Sweep `v4c16` timed out on verilator `t_for_local`. That case had been slow since `v4c3`: 4.6 s before, 37–57 s after, and a timeout at `v4c11` as well.
- Lowering unrolled a SystemVerilog `for` loop with constant bounds whatever its length, so the case's 100000-iteration loop became an 800k-operation body.
- Elaboration took 7 s. Since `v4c3` compiles every member natively, simulate also spent 31 s in LLVM on that body.
- Past 256 iterations, the cap `repeat` loops already use, such a loop now takes the existing run-time `for` lowering used for dynamic bounds (IEEE 1800-2023 12.7.1). `foreach` keeps its unrolled form, because run-time `foreach` covers strings only.
- The case now takes 0.05 s to elaborate and 0.06 s to simulate.

Full ctest passes 1085/1085 in normal and strict mode for both commits.
- **Sweep `v4c16`:** no losses against `b96x1` except the `t_for_local` timeout.
- **Sweep `v4c17`:** no losses against `b96x1`.
  - Passes: nvc 1259, vhdl-compliance 65, vests 3663, ivtest 2640, verilator 2071, sv-tests 1495.
  - The two nvc cases `case11` and `issue705` remain excluded (strict 10.9 reading, owner).

### 2026-10-27: design-level phase 5, per-signal access plan (trace selection) (`9adf4431`, sweep `v4c15`)

Until now, a run that wrote a trace file set `observe_all`, which made every signal a host signal. Plan §3.6 asks for a per-signal plan: only what a client can observe needs the host's storage.

**Selection.** The CLI `simulate` knows its trace selection before planning, and the selection is fixed for the run. `plan_trace_access` (app) computes it from the same rules `attach_trace` applies:
- signal-bearing DesignIR objects;
- the `--trace-filter` globs, matched against both the design path and the canonical FST path, so the result is a superset of either format's selection.

The result is `StaticKernelAccessPlan::observed`, which replaces `observe_all`. Its SHA-256 (`observed_identity`) joins the persisted-plan key.

**What stays global:**
- The debugger, Tcl sessions, the library API and foreign libraries keep `foreign`/`observe_all`, because their access is not known in advance.
- `$dumpvars` (a run-time observer) keeps `observe_all`.
- With an observed set, dead-logic removal, VHDL delta collapse and time warp stay off.
- An opaque VHDL process widens the set to every signal, as before.
- `FSIM_STATIC_KERNEL_TRACE_SELECTION=0` restores whole-design observation.

**Planner.** The observed signals are marked `host_touched`, exactly as signals a host process writes. Everything downstream already reads that per signal.

**Exactness fixes found on the way.** Both concern a member's NBA to a host signal. The reference applies every NBA of a time step, then runs what they wake, in the same delta.

1. **Split commit.** With only some signals on the host, one clock edge can give a member NBAs to both a host signal and a kernel-owned signal. Before this fix:
   - the host applied the host-signal NBA in its own NBA region;
   - the kernel committed its own NBAs and settled in its activation, ahead of the host's;
   - so a net reading both (`arr[1] = acc ^ rd` in the test) changed twice, a delta apart.
2. **Late wake.** With every signal on the host, kernel readers of such a signal ran again a delta late, through `yield_requested_` and the next delta. The test fixture saw this at its mid-run reset.

Now a member's NBA-region update to a host signal (`host_nba_staged_`, `host_nba_wakes_`) defers the kernel's NBA region into the host's update phase:
- the deferred task is ordered last (`StableOrder` max);
- the task first scans the host's applied updates, then commits the kernel's own writes, then settles.

The SystemVerilog regions of a mixed (VHDL) kernel (`sv_drain`) keep the previous behavior.

**Test.** `static_kernel_test` traces five signals of its fixture: a wide register, a race register, the net above and two more. It requires:
- the selection plan owns 20+ more signals than the all-host plan;
- under both the all-host plan and the selection plan, every traced signal changes exactly as in the reference engine (value, time and delta).

**Glitches remain a race.** Compared as VCDs against the reference, both plans also match every signal's value at each time step on the SV fixture and on a mixed variant with one VHDL instance. What still differs is intermediate values within a time step on combinational chains (`dead0`, `dead1`, `dead_parity`), plus the time-0 record order:
- the reference evaluates continuous assignments event by event, in its process order;
- the kernel settles levelized;
- IEEE 1800-2023 4.7 leaves that order arbitrary, so these are races under D4, like open issue 3.

v4c14 gives the same differences.

Full ctest passes 1085/1085 in normal and strict mode. The three perf cases are byte-identical. Sweep `v4c15` has no losses against `b96x1`. Passes: nvc 1259, vhdl-compliance 65, vests 3663, ivtest 2640, verilator 2071 (one more than `v4c14`), sv-tests 1495.

### 2026-10-27: design-level phase 4, sequential dispatch groups (`26b04641`, sweep `v4c14`)

Until now, an edge scheduled every sequential member sensitive to it, one by one. Each `schedule()` set the member's flag and pushed it to the triggered list. The Active pass then sorted that list and ran the members in index order. The owner's condition (2026-10-27) is that grouping must keep that order.

**Groups.** `build_dispatch_groups` forms a group from sequential SystemVerilog members that meet both conditions:
- they share an identical edge-sensitivity set, such as `posedge clk` or `posedge clk or negedge rst_n`;
- they have no other wake-up: no any-edge or ranged readers, and they are not VHDL.

Each slot or input edge list then holds one reader per group and edge in place of the members' readers. An edge does one `edge_matches` check and queues one group token.

**Running.** `run_triggered` drains the triggered list in one of two ways:
- **Group tokens only (up to 8).** It merges the groups' member lists by member index, which is the same order the sorted list gives, with no flags and no sort.
- **Otherwise.** It expands each group into its members, skipping members already pending (their flags dedupe), then sorts and runs as before.

**Exactness.** Two cases fall back to per-member `schedule()`, so the member flags give today's semantics:
- *An edge on a group that is being merged.* The members that ran (or are running) in this pass are scheduled again; the rest are still pending.
- *An edge on an expanded group, or one arriving while a mixed round commits.* The members are scheduled individually; in the mixed case they wait for the next delta as before.

`FSIM_STATIC_KERNEL_DISPATCH_GROUPS=0` disables grouping, and `FSIM_PROFILE_KERNEL` prints `dispatch_groups=`. `static_kernel_test` adds two registers on `posedge clk or negedge rst_n` whose blocking writes read each other. Their values depend on the members' run order and must match the reference mid-run and at the end.

**Measured** (simulate instructions:u, against `v4c13`); outputs are byte-identical on all three cases:

| Case | v4c13 | Groups | Change |
|---|---:|---:|---:|
| original_codec | 29.24G | 28.27G | −3.3% |
| mixed_codec | 28.50G | 28.52G | flat |
| mixed_throughput | 25.74G | 25.72G | flat |

On original_codec, all 253 sequential members form one group, and schedules fall from 24.8M to 17.2M. The mixed cases' clocked logic is VHDL, so they have no groups.

Full ctest passes 1085/1085 in normal and strict mode. Sweep `v4c14` has no losses against `b96x1`. Passes: nvc 1259, vhdl-compliance 65, vests 3663, ivtest 2640, verilator 2070, sv-tests 1495.

### 2026-10-27: design-level phase 3, native wide values (`ed621e15`, sweep `v4c13`)

Before this change, every register operand or result wider than 64 bits went through the generic fallback. That fallback copies operands into the reference register file as `PackedLogic4` and runs the reference step. The only exceptions were field slots, family proxies and the source of a narrow selection.

**Storage.** A *chunked* register has a fixed width above 64 and is not polymorphic, not a field slot and not a family proxy. It keeps its SimIR index for analyses. Its storage moves to the end of the instance register file:
- `CompiledBody::wide_base[r]` holds the first storage index, plus a flag when masks are present;
- chunk `j` is `registers[base + j]` as `{aval, bval}`;
- 'U' mask words sit at `registers[base + n + j]`.

Every chunked VHDL register has masks. A VHDL register can hold Logic9 values whatever its declared kind, because only ReadSignal, LoadConstant and CopyRegister coerce to the kind. SV Logic9 registers have masks too. Bridges assemble and split `PackedLogic4` for generic operands, deopt, verify and the behavioral tier.

**Ops.** Each SimIR op still lowers to one KInst. The new ops replace the generic path for ReadSignal, CopyRegister, LoadConstant, Concatenate, DynamicPartInsert and signal writes:
- `wide_load` reads a signal; a Logic9 slot is read exactly, or coerced for a Logic4 register;
- `wide_copy` copies a register;
- `wide_const` loads from the `body.wide_constants` pool;
- `wide_concat` builds a value from narrow or wide operands;
- `wide_store` writes a signal per chunk, as an SV blocking or NBA write, or a VHDL `store_vhdl` write with 'U';
- `wide_part_insert` inserts a narrow value at a dynamic position.

Extract, dynamic_extract and dynamic_part_select read chunked sources in place (`sub 3`). Codegen emits copies, constants, exact loads and static extracts inline. It calls `fsim_sk_wide_<op>` helpers for the rest. Arithmetic, compares, shifts, conditionals, dynamic slice writes, proxies and host signals stay generic.

**Partitions and caches.** Partition concatenation rebases `wide_base` and appends `wide_constants`. The native object cache key (`template_key`) now includes `wide_base`, `wide_constants` and concat 'U' operands. Without them, partition templates that differed only in their wide constants shared code; this broke original_codec. `verify_run` merges adjacent chunk writes to a slot so they compare against one reference write. `FSIM_KERNEL_WIDE_MASK` (diagnostic) selects the wide lowerings: bit 0 ReadSignal, 1 CopyRegister, 2 LoadConstant, 3 Concatenate, 4 DynamicPartInsert, 5 writes.

**Tests.** Both static kernel tests gain wide registers:
- SV: an NBA register, a blocking concat and a dynamic part-select;
- VHDL: a wide variable process with a 132-bit concat, and an entity instantiated twice whose wide constant depends on a generic, so the two instances share a template but not constants.

**Measured** (simulate instructions:u against `v4c12`); outputs are byte-identical on all three cases:

| Case | v4c12 | v4c13 | Change |
|---|---:|---:|---:|
| original_codec | 29.25G | 29.24G | flat |
| mixed_codec | 29.82G | 28.50G | −4.4% |
| mixed_throughput | 26.98G | 25.74G | −4.6% |

Generic runs on mixed_codec fall from 382,332 to 22,641.

Full ctest passes 1085/1085 in normal and strict mode. Sweep `v4c13` has no losses against `b96x1`. Passes: nvc 1259, vhdl-compliance 65, vests 3663, ivtest 2640, verilator 2070, sv-tests 1495.

### 2026-10-27: design-level phase 2, VHDL delta collapse (exact-only subset) (`11dc5c30`, sweep `v4c12`)

The owner chose the exact-only subset on 2026-10-27. A collapsed VHDL combinational member runs in the update phase that woke it, instead of in the next round. Other members still use one round per delta.

**Planner (elaboration, plan v6).** A member is admitted only if all of these hold:
- it is a VHDL combinational member that runs at start, is not lazy, uses no container and has known dependencies;
- its any-edge sensitivity covers every signal it reads (owned or constant inputs, no aliases);
- it is the sole writer of plain owned outputs that nothing observes;
- every reader of those outputs is a collapsed member or a **first-delta** member, i.e. one whose sensitivity holds only time-only signals.

A **time-only** signal is written only by delay-only SystemVerilog threads (static `#d > 0` waits, no event controls, a whitelist of operations) or by time-zero initializers, or it is a constant input. Such a signal changes only before a time step's first round, so a first-delta reader never sees the deltas in between. Admission repeats to a fixed point. Kahn's algorithm then drops cycles.

**Kernel.** It drops a planned member when any of these apply:
- a host boundary or hosted process could run between rounds;
- the compiled code is impure: loops, state carried between runs, checks or assertions that could fail, generic or integer operations, calls, or partial or dynamic stores.

A drop propagates to the collapsed writers of what the member reads. Collapse is off at time 0 and when `FSIM_STATIC_KERNEL_DELTA_COLLAPSE=0`. Diagnostics: `FSIM_PROFILE_KERNEL_PLAN` prints admission and reject reasons, `FSIM_PROFILE_PHASES` prints kernel drop reasons, and `FSIM_PROFILE_KERNEL` prints `collapsed=`.

**Region graph.** `RegionSignalNode::writes_undeclared` separates undeclared or unattributable writes from declared writes whose range is unproven (`ownership_mismatch`). Those unproven ranges no longer mark the signal unknown-observed. Existing consumers still use `writers_unknown`.

**Measured on mixed_codec:**
- the planner admits 553 members; the kernel keeps 335 in 3 levels;
- kernel drops: 92 code shape (calls), 36 assertions, 23 generic, 22 `integer_binary`, 11 `integer_check`;
- 175,157 runs move into the update phase that woke them;
- outputs are byte-identical to `v4c11` on both mixed cases;
- simulate instructions are unchanged: mixed_codec 29.72G against 29.68G, mixed_throughput 26.88G against 26.85G.

Moving runs earlier saves no round, because each delta still holds non-collapsed members. The planner's remaining rejections are:
- 2,564 outputs with several disjoint writers (slice drivers);
- 1,146 port-conversion driver readers;
- 2,356 cascaded from rejected readers.

None of these can be admitted without relaxing the exact rule. `static_kernel_vhdl_test` adds a two-member chain read only by a clk register; it must collapse and match the reference exactly.

Full ctest passes 1085/1085 in normal and strict mode. Sweep `v4c12` has no losses against `b96x1`. Passes: nvc 1259 (the two owner-excluded cases), vhdl-compliance 65, vests 3663, ivtest 2640, verilator 2070, sv-tests 1495.

### 2026-10-27: design-level phases measured (constant propagation rejected)

This entry covers the remaining design-level items measured against the perf cases, using instructions:u and kernel counters on `v4c11`.

**Constant propagation across bindings: tested and rejected.** The patch is saved as `.local-artifacts/v4-migration/design-opt/constant-propagation-rejected-2026-10-27.patch`. It had four parts:
- one shared evaluator for constant programs;
- `initialize_constant_driven_nets` extended to merged constant drivers and to tied-port actuals. Continuous assignments and `always_comb` evaluate at time zero, so they no longer count as waiters needing the time-0 event;
- a planner list of signals that stay at their constant;
- members' `ReadSignal` of those signals rewritten to `LoadConstant`.

On original_codec it folded 8,544 signals into 63,257 members, and outputs stayed byte-identical. It still does not pay:

| Variant | original_codec sim | original_throughput sim | Elaboration |
|---|---:|---:|---:|
| Constants bound per instance (template sharing kept) | +0.4% | +1.3% | +1.1%, +3.1% |
| Constants as immediates (LLVM folds them) | +1.3% | +2.2% | +38%, +26% |

In the bound variant, partition templates went from 550 to 795 because tied and untied instances now differ in shape. The ALU work in the folded operands is not where the run time is.

**Port and alias collapsing: already done.** Elaboration aliases a port connected to a simple net, so a hierarchy plans the same members as its flat equivalent. Explicit whole-signal copies (`assign y = x`) are 483 of 96,886 combinational members in original_codec, 209 of 50,746 in original_throughput, and 0 in mixed_codec.

**Sequential supernodes.** Every perf case has one trigger set: 253 sequential members in original_codec and mixed_codec, 152 in original_throughput, 45 in codex_throughput_default. Grouping them saves only per-member dispatch, about 7.65M schedule and run calls, or 2–3% of original_codec simulate. It would also reorder same-level Active-region evaluation, which race-order corpus cases see.

**Wide values.** The remaining wide work on the kernel's generic path is under 1% of simulate. On mixed_codec it is about 350k reference operations against 17M member runs: 256- and 264-bit dynamic part inserts, reads and copies. original_codec has no wide members.

**VHDL delta collapsing.** On mixed_codec the per-delta machinery is the largest cost:
- `commit_round` takes 15% of simulate instructions;
- `activate_mixed`, `sort_round`, `schedule` and `store_planes_word` take another 7%;
- VHDL combinational runs are 9.1M, against 0.55M combinational plus 1.67M partition runs for the Verilog build of the same design.

An exact as-if collapse needs every observer of a collapsed signal to be blind to its delta. A process woken in the same delta by another event, such as a flop on a delta-delayed clock (`clk_int <= clk`) when a testbench input changed in that delta, reads the collapsed value one or more deltas early. A process sensitive to a collapsed chain's output runs once instead of once per glitch. Neither can be ruled out statically in general. This needs an owner decision on its semantics.

### 2026-10-27: design-level phase 1, dead logic as lazy members (`6adcb28e`, sweep `v4c11`)

The planner runs a liveness pass over the region graph.
- **Roots:** every process that cannot be lazy, every signal the host owns, touches or observes, and aliased containers.
- **Propagation:** liveness flows from a live process to what it reads, and from a live signal or container to its writers.
- **Cycles:** a member on an activation cycle stays live (Tarjan over the dead candidates' trigger edges).

A dead member becomes **lazy** only if it meets all of these:
- it is a SystemVerilog combinational member that runs at start;
- it has only immediate writes (blocking, or a continuous assignment's Active update);
- it uses no container;
- its any-edge sensitivity covers every bit it reads.

A lazy member is never scheduled. `StaticKernel::materialize` evaluates it from current inputs when one of its outputs is read, after its lazy inputs' writers. This keeps §3.6 on-demand reads exact.

Removal is off when any of these apply:
- foreign, trace, coverage, debug and publish-all runs;
- the access inventory is incomplete;
- `FSIM_STATIC_KERNEL_DEAD_LOGIC=0`.

The persisted plan format is v5.

Lazy members: original_codec 83 of 99,752, original_throughput 23, codex_throughput_default 11. The mixed cases have none, because VHDL members are excluded. Results on the 10 perf cases:
- outputs are byte-identical to `v4c10`;
- simulate instructions are within +0.03%, so these designs carry little dead logic;
- time warps are intact.

`static_kernel_test` adds an unread chain. It must be lazy, and it must read back exactly mid-run and at the end. Full ctest passes 1085/1085, normal and strict.

Sweep `v4c11` against `b96x1`:
- **Losses:** none in five suites. nvc `case11`/`issue705` are excluded as before. verilator `t_for_local` timed out under the load of a concurrent profile; alone it passes on both `v4c11` (31.2 s) and `v4c10` (31.6 s).
- **Gains:** the same 5 ivtest and 5 verilator gains as `v4c10`.

Profile of original_codec simulate on `v4c11` (instructions:u):
- native code 40%;
- notification and scheduling about 17% (`native_notify`, `slot_changed_general`, `write_slot_word`, `schedule`);
- setup and snapshot decode about 20%.

Kernel counters for original_codec:

| Counter | Value |
|---|---:|
| sequential runs | 7.65M |
| combinational runs | 0.55M |
| partition runs | 1.67M |
| schedules | 24.8M |
| notifications | 15.1M |
| once members | 2,311 |

Simple port connections are already aliased at elaboration: a hierarchy and its flat equivalent plan the same members. Port collapsing is therefore mostly done. The next phase is constant propagation of tied ports such as `gf_mult`'s constant `b`.

### 2026-10-26 (night): G5 campaign `v4-g5-1026b` on `v4c10` (db81054a), rs-suite check

The timed campaign used 3 samples, CPU 9, ASLR off, with xsim in the same session and nothing else running. Preflight passed. Against the D6 exit criteria:
- every simulate ratio is now at least 3× xsim;
- the geomean end-to-end ratio is 3.19× (3.17× in `v4-g5-1026a`).

The tool's own `passed_timing` flag covers only the `llvm_o2` configuration, so it stays false for `v4_o2_aot`.

| Case | e2e × | fsim sim s | xsim sim s | sim × (1026a) |
|---|---:|---:|---:|---:|
| original_codec | 2.22 | 2.385 | 7.652 | 3.21 (3.17) |
| original_throughput | 3.01 | 1.681 | 7.753 | 4.61 (4.60) |
| mixed_codec | 2.05 | 2.134 | 6.701 | 3.14 (2.98) |
| mixed_throughput | 2.58 | 1.683 | 6.147 | 3.65 (3.49) |
| codex_reference_mode0_frames1 | 3.84 | 0.127 | 3.940 | 31.03 |
| codex_reference_mode0_frames2 | 3.85 | 0.128 | 4.041 | 31.46 |
| codex_reference_mode1_frames1 | 3.94 | 0.128 | 3.991 | 31.12 |
| codex_reference_mode1_frames2 | 4.01 | 0.128 | 3.941 | 30.88 |
| codex_throughput_default | 3.64 | 0.429 | 4.041 | 9.42 |
| codex_throughput_direct_syndrome | 3.63 | 0.377 | 4.038 | 10.70 |

**G5 (b).** The rs suite was elaborated with `b96x` and with `v4c10`, interleaved, 2 repetitions on CPU 9; the comparison uses the minimum over the repetitions:
- 8 testbenches × VHDL/Verilog: instructions −5.4% to +1.3%, CPU −5.9% to +3.2% (the largest CPU increases are on sub-second cases);
- `rs_param_tb` VHDL: 13.55 → 13.79 s (+0.3% instructions);
- `rs_param_tb` Verilog: 18.72 → 18.02 s;
- the four frontend compile jobs: unchanged or faster.

Both binaries return rc=1 for `rs_decoder_tb` VHDL and `rs_param_tb` Verilog. In `rs_decoder_tb`, the Verilog testbench leaves VHDL input `parity_syms` unassociated, and that port has no default (FSIM-ELAB-BIND-027). These are workload issues, not regressions.

**G2/G3.** The six-suite `--engine v4` sweep `v4c10` was compared against `b96x1`. It has 0 losses, apart from nvc `case11` and `issue705`, which are excluded under the strict 10.9 reading (owner). It gained 5 ivtest cases (br1008, br988, fork3.19A, fork3.19B, pr1862744a) and 5 verilator cases (t_interface_input_port_assign, t_interface_input_port_assign_noinl, t_math_eq, t_tri_select_eqcase, t_udp_sequential).

The census (`census/v4c10`) found:
- host processes 0 in every suite;
- all 7,648 kernel runs report `interpreted=0`;
- 36 kernel deopts across 9 cases, all on the operation tier.

| Suite | b96x1 | v4c10 | Planned = admitted = host=0 |
|---|---:|---:|---:|
| ivtest | 2635 | 2640 | 2273 |
| sv-tests | 1495 | 1495 | 387 |
| verilator | 2065 | 2070 | 2087 |
| vests | 3646 | 3646 | 1606 |
| nvc | 1261 | 1259 | 1208 |
| vhdl-compliance | 65 | 65 | 65 |

G1-G5 are all met on `v4c10` (db81054a). The design-level optimizations follow as v4 phases (owner, 2026-10-26).

### 2026-10-26 (night): mixed_codec deopts removed

`mixed_codec` failed the per-case simulate clause at 2.98× because 7,613 kernel deopts ran members on the operation tier. Almost all of them came from `gf_mult` under the Euclid key-equation solver, where `'U'` operands reach code that only handles Logic4. Two changes clear every deopt in both mixed cases:

- **Register-source selections.** `DynamicExtract` and `DynamicPartSelect` with a Logic4 register source are `'U'`-aware. The selected 'U' bits pass into a tracked destination; the index is an integer and is never `'U'`. Tracking propagation marks such a destination tracked when its source is, so 'U' no longer reads as X.
- **Case equality.** VHDL `=` on `std_ulogic` lowers to `case_equal`. That op now also compares the operands' 'U' masks in codegen and in the bytecode interpreter, so it no longer requests a 'U' check.

`commit_round` also prefetches upcoming commit slots and arena values. `bodies_magic` is now `fsim-static-kernel-bodies-v3`.

Results:

- Deopts fell from 7,613 to 0 (`mixed_codec`) and from 8,205 to 0 (`mixed_throughput`).
- Simulate output is byte-identical against the `v4c9`-equivalent replay on all ten campaign cases.
- On the quiet host, the interleaved simulate median over 7 runs (CPU 9, ASLR off) against `v4c9` was:
  - `mixed_codec`: 2.265 → 2.162 s (−4.5%);
  - `mixed_throughput`: 1.735 → 1.660 s (−4.3%);
  - `original_codec`: 3.185 → 3.115 s (−2.2%).

### 2026-10-26 (evening, host quiet): G5 campaign `v4-g5-1026a` on `v4c9` (e4373678)

e4373678 committed the parked setup and cache cuts. Object cache envelope V2 uses XXH64, and older
envelopes miss. Against `v4c8`, instruction counts (instructions:u) fell by 1.0-5.6% for elaborate
and 0.3-5.2% for simulate, with simulate output byte-identical. Full ctest passed 1085/1085 in normal
and `FSIM_V4_STRICT=1` mode.

The timed campaign (3 samples, CPU 9, ASLR off, xsim in the same session) passed preflight but not
timing:

| Case | fsim e2e s | xsim e2e s | e2e × | fsim sim s | xsim sim s | sim × |
|---|---:|---:|---:|---:|---:|---:|
| original_codec | 12.67 | 27.96 | 2.21 | 2.33 | 7.40 | 3.17 |
| original_throughput | 5.25 | 15.87 | 3.03 | 1.63 | 7.50 | 4.60 |
| mixed_codec | 12.30 | 24.62 | 2.00 | 2.18 | 6.49 | **2.98** |
| mixed_throughput | 4.97 | 12.59 | 2.53 | 1.73 | 6.04 | 3.49 |
| codex_reference_mode0_frames1 | 2.41 | 9.23 | 3.82 | 0.13 | 3.84 | 29.98 |
| codex_reference_mode0_frames2 | 2.42 | 9.28 | 3.84 | 0.13 | 3.84 | 30.12 |
| codex_reference_mode1_frames1 | 2.47 | 9.89 | 4.01 | 0.13 | 3.84 | 30.02 |
| codex_reference_mode1_frames2 | 2.47 | 9.78 | 3.97 | 0.13 | 3.79 | 30.06 |
| codex_throughput_default | 2.72 | 9.84 | 3.62 | 0.43 | 3.94 | 9.23 |
| codex_throughput_direct_syndrome | 2.42 | 8.73 | 3.61 | 0.38 | 3.94 | 10.42 |

Geomean e2e is 3.17×, which meets its ≥3× criterion. mixed_codec simulate is 2.98×, below the ≥3× bar,
and original_codec is thin at 3.17×.

The mixed_codec simulate split is about 1.66 s run and 0.55 s setup. The kernel census reports
interpreted=0. The run is affected by:
- 7,613 deoptimizations, mostly 'U' operands in the VHDL `gf_mult` instances under `u_euclid`;
- about 2M slow-op helper calls: extract from wide registers 729k, `mem_write` 602k, dynamic
  part-select 428k;
- 240k wide `DynamicPartInsert` helper runs.

Owner, 2026-10-26: the design-level optimizations (P6 collapsing, constant propagation, dead logic;
cross-instance partitions; VHDL delta collapsing; native wide values) are now v4 scope after these
cuts.

### 2026-10-26 (late night): SystemC matrix compiler work cut (`57b96ae0`)

The SystemC matrix shards spent nearly all their time in clang child processes (about 94% of the
scheduling shard's profile). Two changes cut the compiler work:

- A process remembers each `-M` dependency scan, keyed by command and working directory. Before the
  result is reused, size and write-time stamps of the scanned headers and searched directories are
  checked. This covers `plugin_compiler_dependencies.cpp` (cache key) and `incremental_compiler.cpp`
  (input digest).
- Shards that compiled the same models into one cache per case now share caches. The interpreter
  references keep their own cache, so the compiled pairs' cold builds still miss.

| Matrix | Before | After |
|---|---:|---:|
| Plug-in compiles (`-c`), all parts | 29 | 15 |
| Dependency scans (`-M`), all parts | at least 84 | 29 |
| `scheduling` shard: compiles / scans | 10 / 54 | 3 / 5 |

Counts come from `strace -f -e execve`. Wall times were not measured because the host was heavily
loaded. Full ctest passed in normal and `FSIM_V4_STRICT=1` mode, apart from `fsim.native-path-io`,
which was then fixed (stamps go through `support::native_fs`). Commit message correction: it says
"77 scans"; the before count is at least 84.

### 2026-10-26 (night): every feature on v4; full ctest clean, strict included (sweep `v4c8`)

Owner gate (2026-10-26): every feature runs on v4 (SystemC, coverage, the
library API, the debugger), and the whole ctest passes with no known-failure
allowance.

- **SystemC on v4.**
  - SystemC processes stay with the Accellera kernel. A design whose only
    processes are SystemC keeps its static kernel, with nothing to schedule.
  - SystemC can instantiate HDL at any level: top, nested, and with HDL
    instances below it. A native module marked with
    `fsim::systemc::hdl_module` stands for an HDL instance, and its ports are
    that instance's port map (IEEE 1666-2011 4.1.3; association by name).
  - The ABI host struct gains `mark_hdl_module` and `set_hdl_module_actual`.
    The bridge is at revision 3, and diagnostics are `FSIM-BIND-066`..`068`.
  - The root kernel process waits on the channels its HDL descendants drive.
  - The SystemC hierarchy matrix covers every placement.
- **Coverage** runs as a kernel operation. The library API and the Tcl
  debugger plan kernel access through `plan_kernel_access`, with debug points
  and locals.
- **Strict mode.** `FSIM_V4_STRICT=1` throws when a process runs on the
  reference interpreter in a v4 run, or when the kernel refuses a design.
  - The full ctest passes under it.
  - A halted process is no longer counted as interpreted.
- **Kernel scheduling.**
  - Hosted and native processes that are ready in the same Active round run
    in process order (`run_merged_active`).
  - A host task of the running batch that is ahead of a ready thread runs
    first. Example: a delayed gate update maturing in the time step, as in
    `t_risefall_delay` (IEEE 1800-2023 4.7).
  - SystemVerilog late starters run from their own task (`queue_late_start`).
  - After `$finish`/`$stop`, the final blocks run and the kernel's pending
    threads are discarded.
- **LRM fixes that ctest and the sweep found.**
  - A constrained generic actual must match the formal's length
    (1076-2019 14.3.3.2; `FSIM-ELAB-GENERIC-008`).
  - An object's initial value must have its type and its subtype's length
    (14.4.2.5; new `FSIM-ELAB-VHINIT-002`).
  - Element subtypes resolve in the type's own declaration scope (12.3).
  - String literal actuals take a constrained formal's length.
  - SystemVerilog forward parameter references are rejected (1800-2017
    6.20.2), but only for a use written inside the declaring scope. A class
    parameter's actual, substituted into the class body, keeps the body's
    source.
  - The matching-case overlap rule is read strictly (1076-2019 10.9). nvc
    `issue705` and `case11` are excluded as non-LRM.
- **Elaboration-time evaluation budget.** A function evaluated at elaboration
  runs within a budget of 2^30 units, so a value too costly to fold is
  rejected rather than run indefinitely.
  - Each operation costs one unit, plus the 64-bit words it produces.
  - An operator over values wider than a word costs 8 units per bit, because
    it visits each bit.
  - A run that exhausts the budget is memoized as a failure.
  - Lowering that reports errors leaves no value.
  - nvc `elab35` (a 64 K-entry memory initializer) elaborates in 1.1 s; the
    2 M-element rejection test trips in 2 s, and `fsim_elaboration_tests`
    takes 4.7 s.
- **ctest closure.** Stale expectations and governance pins were updated.
  Examples: the 1 fs auto resolution, the XXH64 payload index
  (plug-in payloads keep their SHA-256 provenance), schema pins, and the
  removed native cache. Each update was checked against the LRM, and product
  bugs were fixed:
  - the hierarchy path table overran on a path longer than a chunk;
  - hard-linked producers were deduplicated;
  - a VHDL package reference had no resolved target;
  - an external name's subtype width was not checked;
  - BOOLEAN loop parameters were wrong in `'pos`.
  - The diagnostic catalog is 2975.

Full ctest: 1085/1085, and 1085/1085 with `FSIM_V4_STRICT=1`.

Sweep `v4c8`: the frozen binary `fsim-archive/v4c8`, `--engine v4`, against
`b96x1`.

| Suite | Pass (base) | Pass (v4) | Planned | Admitted | host=0 | Host processes | Hosted processes | interpreted=0 | Runs interpreted>0 |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| ivtest | 2635 | 2640 | 2273 | 2273 | 2273 | 0 | 2592 | 2263 | 0 |
| sv-tests | 1495 | 1495 | 387 | 387 | 387 | 0 | 422 | 386 | 0 |
| verilator | 2065 | 2070 | 2087 | 2087 | 2087 | 0 | 3647 | 2072 | 0 |
| vests | 3646 | 3646 | 1606 | 1606 | 1606 | 0 | 973 | 1596 | 0 |
| nvc | 1261 | 1259 | 1208 | 1208 | 1208 | 0 | 1059 | 1148 | 0 |
| vhdl-compliance | 65 | 65 | 65 | 65 | 65 | 0 | 86 | 65 | 0 |

- **Losses against `b96x1`: 0 (G2 met).** The two nvc cases that `b96x1`
  passed, `issue705` and `case11`, are now excluded as non-LRM (strict 10.9
  reading, owner decision 2026-10-26). Every in-scope case passes in all six
  suites.
- **No run interprets (G3).** The run-time counters left are `kernel_deopts`
  (14 cases, 48 deopts) and `specialize_folding` (131 cases).
- **G4 met:** full ctest, normal and strict.
- Census: `.local-artifacts/v4-migration/census/v4c8/census.md`.

### 2026-10-26: no interpreted runs; XXH64 snapshot checksums; ctest (sweep `v4c6`)

- **Designs whose only programs are commit programs** (port conversion,
  resolvers: `nvc_issue1161`, `bounds43`) now get a kernel without members.
  Its host process is shaped from the first valid process (`host_shape`), and
  the kernel's hosted tier runs the commit programs natively. Before, the
  plan was trivial, there was no kernel, and the commit programs ran in
  `Impl::execute`.
- **Snapshot payload checksums** (owner decision 2026-10-26): `.fsimdesign`
  payloads (runtime, DesignIR, hierarchy paths, HIR, coverage, UVM) are
  checksummed with XXH64, spelled `xxh64:<16 hex>`
  (`support/payload_checksum`). The verifier and the design validator still
  accept SHA-256 hex. Library objects and source identities stay SHA-256.
  Simulate had spent 70–100 ms re-hashing about 130 MB with SHA-256.
- **Warm-tier codegen knobs** for experiments: `FSIM_STATIC_KERNEL_WARM_LEVEL`,
  `FSIM_STATIC_KERNEL_WARM_FAST_ISEL`. The hot threshold is now part of the
  codegen identity. The ahead-of-time experiments on the codec cases (CPU 9,
  three samples each):

  | Setting | mixed build | mixed simulate | original build | original simulate |
  |---|---:|---:|---:|---:|
  | default | 10.6 s | 2.32 s | 11.4 s | 2.61 s |
  | `CODEGEN_LEVEL=1` (all templates) | 34.6 s | 2.07 s | 22.9 s | 2.40 s |
  | warm level 1, `OPT_MAX_SIZE=4096` | 18.1 s | 2.04 s | 17.0 s | 2.40 s |
  | full instruction selection at O0 | 11.8 s | 2.36 s | 14.0 s | 2.57 s |
  | `instcombine` in the cold pipeline | 21.4 s | 2.32 s | 20.9 s | 2.58 s |

  Greedy register allocation is the only setting that pays, and it costs
  6–23 s of elaboration (the e2e geomean would drop below 3×). The defaults
  are unchanged.
- **Test expectation.** `vhdl_logic9`'s slice-sharing design has 641
  elaborated processes since `v4a11`. Each indexed output formal is now a
  source stub of the resolved actual plus one conversion driver for its
  element run (IEEE 1076-2008 6.5.7.1, 14.7.3.2).

Sweep `v4c6`: the frozen binary `fsim-archive/v4c6`, `--engine v4`, against
`b96x1`.

| Suite | Pass (base) | Pass (v4) | Planned | Admitted | host=0 | Host processes | Hosted processes | interpreted=0 | Runs interpreted>0 |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| ivtest | 2635 | 2642 | 2273 | 2273 | 2273 | 0 | 2592 | 2263 | 0 |
| sv-tests | 1495 | 1495 | 387 | 387 | 387 | 0 | 422 | 386 | 0 |
| verilator | 2065 | 2070 | 2087 | 2087 | 2087 | 0 | 3647 | 2072 | 0 |
| vests | 3646 | 3646 | 1606 | 1606 | 1606 | 0 | 973 | 1596 | 0 |
| nvc | 1261 | 1261 | 1209 | 1209 | 1209 | 0 | 1059 | 1149 | 0 |
| vhdl-compliance | 65 | 65 | 65 | 65 | 65 | 0 | 86 | 65 | 0 |

- **Losses against `b96x1`: 0 (G2 met).**
- **No run interprets (G3).** Run-time counters left:
  - `kernel_deopts` (14 cases, 48 deopts), which resume in the operation
    tier;
  - `specialize_folding` (133 cases). That is constant folding while the
    kernel is built. The corpus elaborates with `--no-aot`, so the folding
    runs in the simulate process; ahead of time it runs at elaborate.
- **G4 met:** the labelled ctest fails only the 18 known tests
  (`.local-artifacts/v4-migration/tools/ctest-known-v4.txt`).
  `fsim.scv.artifact` (unlabelled) fails on a library metadata format
  expectation that predates this work.
- Census: `.local-artifacts/v4-migration/census/v4c6/census.md`.

### 2026-10-25 (late night, later): nothing interpreted at run time; hosted tier (sweep `v4c5`)

Toward the owner gate (no interpretation in a compiled simulation), from `v4b8`:
- **Census instrumentation.** Static `static-kernel-interpreted` rows and a
  dynamic `static-kernel-run` line after each run: `interpreted=` (kernel
  `step_generic`), `executes=` (`Impl::execute` loops), `kernel_bytecode_runs=`,
  `kernel_operations=`, `kernel_deopts=`, `constant_drivers=`. `census.py`
  reports them per suite.
- **Operation tier.** A member, thread or deopt resume that has no
  compiled body runs native step code: one `KOp::step` per SimIR operation,
  calling the helper of that operation's kind (`fsim_sk_step_<K>`,
  `fsim_sk_thread_step_<K>`), chosen when the code is generated
  (`simir_operation_kinds.hpp`). Step code is shared by content.
- **Hosted tier.** `Impl::execute` is split into `execute_operation<Op>` and
  `continue_after_boundary`. Hosted processes, commit and resolver programs
  and startup run native step code over their operation list
  (`fsim_sk_hosted_step_<K>`), built ahead of time at adoption and cached
  per process (validated by list, body identity and size).
- **Compiled-thread suspension.** Generated code stores the suspending
  operation's boundary helper (`fsim_sk_boundary_<K>`) in the native frame;
  the runner calls it instead of visiting the operation.
- **Compact constant drivers** are a fixed-shape routine, now counted as
  `constant_drivers=`.
- **Long repeat loops.** A SystemVerilog `repeat` with a constant count above
  256 is lowered as a runtime loop rather than unrolled (IEEE 1800-2017
  12.7.2). `t_randomize_real` (`repeat (1000)` around a 64-iteration `for`)
  had unrolled to 2.4M operations and a 1 GB LLVM module, and timed out on
  `v4c4`. It now simulates in 0.45 s.
- **Codegen.** Return steps share one dispatch block per body. Template keys
  hash the codegen identity once (xxh3).
- **Load.** A hierarchy-path table carries its canonical digest, so runtime
  and design artifacts bind external paths by digest and do not re-encode them.
  `Reader::read_exact` has an inline fast path.

Sweep `v4c5`: the frozen binary `fsim-archive/v4c5`, `--engine v4`, against
`b96x1` (`v4c4` lost `t_randomize_real` to a timeout; fixed above).

| Suite | Pass (base) | Pass (v4) | Planned | Admitted | host=0 | Host processes | Hosted processes | interpreted=0 | Runs interpreted>0 |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| ivtest | 2635 | 2642 | 2273 | 2273 | 2273 | 0 | 2592 | 2263 | 0 |
| sv-tests | 1495 | 1495 | 387 | 387 | 387 | 0 | 422 | 386 | 0 |
| verilator | 2065 | 2070 | 2087 | 2087 | 2087 | 0 | 3647 | 2072 | 0 |
| vests | 3646 | 3646 | 1606 | 1606 | 1606 | 0 | 973 | 1596 | 0 |
| nvc | 1261 | 1261 | 1209 | 1209 | 1209 | 0 | 1059 | 1148 | 1 |
| vhdl-compliance | 65 | 65 | 65 | 65 | 65 | 0 | 86 | 65 | 0 |

- **Losses against `b96x1`: 0 (G2 met).**
- Runs that still interpret: `nvc_issue1161` (2 `Impl::execute` runs). Its only
  programs are commit programs, so the plan was trivial and no kernel ran
  them. Run-time counters elsewhere: `specialize_folding` in 133 cases (7814
  operations), `kernel_deopts` in 14 cases (48; resumed by the operation
  tier, not interpreted).
- Census: `.local-artifacts/v4-migration/census/v4c5/census.md`.

G5 quiet timings on the live build (CPU 9, single runs, ±4% build-to-build
layout noise): `mixed_codec` simulate 2.37–2.45 s (target ≤2.27 s),
`original_codec` 2.65–2.76 s (≤2.53 s). Generated code is 44% of the
`mixed_codec` profile, spread over 8035 templates.

### 2026-10-25 (late night): no host processes; port wiring; owner gate: nothing interpreted (sweep `v4b8`)

From sweep `v4b7` (`v4a9`):
- **Language of a design without native members.** The drivers of implicit
  signals (`S'STABLE`, `S'QUIET`, ...) run in the SystemVerilog scheduling
  domain but belong to the VHDL signal they observe; they now count as VHDL
  processes when the planner picks the design's language. Eight designs with
  one VHDL process beside such drivers had been planned in SystemVerilog
  mode, which left the VHDL process on the host.
- **SystemVerilog-domain processes of a VHDL kernel.** A VHDL or mixed
  kernel hosts every Active-region SystemVerilog-domain process it cannot run
  natively, not only implicit-signal drivers (`vlog1`, `issue1285`: a Verilog
  process that reads a `std_logic` port into a `logic9` register). A wake from
  the other domain runs in the next delta, one from its own domain in the
  current Active region, as on the host.
- **Trivial plans.** A design whose only processes are commit programs counts
  them as commit-program rows, like a planned kernel (`bounds43`,
  `issue1161`).
- **Mixed kernel, out-of-round SystemVerilog work.** The G5 rerun's preflight
  found a stimulus-parity mismatch on `mixed_codec` (fsim 117619 events,
  Vivado 117638). The Euclid decoder's RAM read port is a hosted VHDL process
  and its address counter a native member. An SV clock edge drained at the
  start of an activation woke the counter for the next loop iteration, in the
  same host delta, while the hosted read port, woken through the host
  fanout, ran a host delta later and read the advanced address. With a host
  boundary, the members and threads woken by SystemVerilog work outside a
  round now wait for the next host delta (`sv_drain_outside_round`;
  1076-2019 14.7.5.3, S16). New compliance case
  `mixed_vhdl_delta_after_sv_write` (fails on `v4a8`, passes now).
  `mixed_codec` had not run in the migration's campaigns before (the
  first one stopped at the VHDL compatibility flag); this bug arrived with
  hosted VHDL processes (`v4a5`), when the design was first admitted.

Since then (`v4a10`, `v4a11`):
- **Planner driver wiring.** A VHDL conversion driver or resolved-signal
  stub whose program only routes bits becomes a kernel wire, copied in the
  commit round with its target offset. The wired programs no longer count
  as host readers of their sources. Before that, `mixed_codec` reported 1201
  boundary outputs; it now reports 0.
- **Element associations to resolved actuals.** A formal associated with a
  slice or element of a resolved actual (`y => r(1 downto 0)`) is one source
  of those elements (IEEE 1076-2019 6.5.7.1, 14.7.3.2). The resolved-actual
  adapter used to accept whole actuals only. It now splits the placed routes
  into contiguous runs and makes one conversion driver per run, with the
  run's offset. Initialization inserts each run into the driver's slot.
  Before this, such ports kept a `port_result` process and resolved one delta
  late. New compliance cases: `vhdl_port_element_wiring`,
  `vhdl_port_element_resolved`, `mixed_vhdl_port_element_wiring`.
- **Runtime word paths.** `$display` formatting reads Logic4 digits word by
  word (IEEE 1800-2017 21.2.1.3 for x/z digits), with a decimal fast path up
  to 64 bits. `dynamic_part_write_value` takes the base from the known word.
  Scheduler queues swap instead of moving their contents, and the
  readiness-ticket recycler stops at the highest ticket in use.
- **Harness note.** The perf harness's `.sim` files had passed
  `+PERF_PREFLIGHT`, which the campaign's timed samples do not. The `1008d`
  numbers cannot be reproduced: the pre-LRM build recompiles kernel native
  code at simulate, and `1008d` ran the legacy JIT for non-kernel processes.

Sweep `v4b8`: the frozen binary `fsim-archive/v4a11`, `--engine v4`, against
`b96x1`.

| Suite | Pass (base) | Pass (v4) | Planned | Admitted | host=0 | Host processes | Hosted processes |
|---|---:|---:|---:|---:|---:|---:|---:|
| ivtest | 2635 | 2642 | 2273 | 2273 | 2273 | 0 | 2592 |
| sv-tests | 1495 | 1495 | 387 | 387 | 387 | 0 | 422 |
| verilator | 2065 | 2070 | 2087 | 2087 | 2087 | 0 | 3647 |
| vests | 3646 | 3646 | 1606 | 1606 | 1606 | 0 | 973 |
| nvc | 1261 | 1261 | 1209 | 1209 | 1209 | 0 | 1059 |
| vhdl-compliance | 65 | 65 | 65 | 65 | 65 | 0 | 86 |

- **Losses against `b96x1`: 0 (G2 met).**
- **Host processes: 0 in every suite.** Commit programs (port conversion,
  resolvers, inout adapters) are counted as kernel-owned rows. They still
  run inside the host's update commit.
- Census: `.local-artifacts/v4-migration/census/v4b8/census.md`.

Campaign `v4-mig-1025f` (`v4a11`, `v4_o2_aot`, CPU 9, three paired samples;
all 40 pair verdicts pass):

| Case | fsim e2e | xsim e2e | e2e ratio | fsim simulate | xsim simulate | simulate ratio | fsim elaborate |
|---|---:|---:|---:|---:|---:|---:|---:|
| codex_reference_mode0_frames1 | 2.47 s | 9.99 s | 4.05x | 0.13 s | 4.04 s | 31.54x | 1.23 s |
| codex_reference_mode0_frames2 | 2.32 s | 9.38 s | 4.05x | 0.13 s | 3.84 s | 30.07x | 1.18 s |
| codex_reference_mode1_frames1 | 2.47 s | 9.84 s | 3.99x | 0.13 s | 3.84 s | 30.01x | 1.28 s |
| codex_reference_mode1_frames2 | 2.47 s | 9.89 s | 4.01x | 0.13 s | 3.84 s | 30.41x | 1.28 s |
| codex_throughput_default | 2.82 s | 10.19 s | 3.61x | 0.48 s | 3.99 s | 8.33x | 1.28 s |
| codex_throughput_direct_syndrome | 2.62 s | 9.24 s | 3.52x | 0.43 s | 4.09 s | 9.52x | 1.03 s |
| mixed_codec | 13.36 s | 26.64 s | 1.99x | 2.39 s | 6.80 s | 2.85x | 10.26 s |
| mixed_throughput | 5.28 s | 13.45 s | 2.55x | 1.78 s | 6.25 s | 3.51x | 2.84 s |
| original_codec | 16.98 s | 28.81 s | 1.70x | 2.69 s | 7.60 s | 2.83x | 14.02 s |
| original_throughput | 5.91 s | 16.28 s | 2.76x | 1.83 s | 7.60 s | 4.14x | 3.79 s |

Geomean end-to-end ratio: 3.09x

G5a holds for the geomean (3.09×) but not for every simulate: `mixed_codec`
(2.85×) and `original_codec` (2.83×) still need about 6% and 9%.
Elaboration of the codec designs (10-14 s) is the G5b concern.

**Owner direction (2026-10-25): the interpreter is never invoked in a
compiled simulation.** This is strict. Nothing dispatches over SimIR
operations or kernel instructions at run time:
- no `Impl::execute`, which covers hosted processes, commit and resolver
  programs, and startup;
- no kernel `step_generic`, `behavioral_step` or generic instructions;
- no kernel bytecode members;
- no helper that switches over kernel instructions.

Native code may call a dedicated helper per operation. G3 is now
"interpreted sites 0", which implies host=0 and hosted=0. The plan is in
`.local-artifacts/v4-migration/hosted-plan.md`. Its first step is
instrumentation: static `static-kernel-interpreted` rows, and a dynamic
`static-kernel-run interpreted=` line after each run.

### 2026-10-25 (night): legacy JIT gone, debugger on the kernel, perf regressions fixed (sweep `v4b6`)

The legacy per-process LLVM JIT and its runtime are deleted, and the kernel
runs every SystemVerilog and VHDL client.
- **Retirement bundles 1-3.** Bundles 1-2 removed the JIT code (non-test and
  tests). Bundle 3 removed the runtime machinery that only the JIT reached:
  - the native frontier, the A4 signal state and the region-graph runtime;
  - region activation and programs, the fused static graph and the owned
    drivers;
  - the scheduler frontier-batch API.
  `RegionGraph` keeps only the build and the access and alias analyses.
  Signal driver inventories moved to `simir_signal_driver_inventory.cpp`, and
  the surviving observation barriers to `simir_observation.cpp`.
- **Debugger on the kernel.** `fsim debug` and every Tcl session now plan the
  kernel's access the same way as the run command (`plan_kernel_access`):
  foreign and observing, and the debugger also gets stoppable threads. Before
  this, the Tcl path never set an access plan, so the debugger ran on the
  interpreter. `FSIM_DEBUG_KERNEL=0` still selects the interpreter. The SV and
  VHDL debugger scripts produce identical transcripts on both (breakpoints,
  step, frame, signal breakpoints, inspect).
- **Simulate regressions found by the G5 campaign.**
  - **`fork_callable_frames` (M1) was too broad.** It is now
    `fork_holds_suspended_frame`: a process is refused only when a fork child
    can enter an automatic callable that may suspend, or when a join_any or
    join_none fork coexists with such a callable (IEEE 1800-2023 9.3.2,
    13.4.2).
  - **The sole-writer partition rule (M1) ignored bit ranges.** Writers of
    disjoint bits of one vector now stay partitioned (one continuous
    assignment per bit, as in `gf_mult`).
  - **The cycle exclusion (M1) was too broad.** It applies only to a cycle
    with a member that assigns one signal more than once per run.
  - **`CopyContainerRegister`.** The whole-array copy that B81 lowering emits
    is supported in behavioral members (`KOp::mem_copy`).
- **Kernel correctness.**
  - Private containers of the member in the host stub's slot.
  - Final blocks see the values a `$finish`-ed activation staged (the end of
    simulation commits every output at once).
  - Behavioral waiters on a part-select wake only when the selected bits
    change (9.4.2).
- **Audits.** The diagnostic codes only the JIT emitted (FSIM-AOT-002,
  FSIM-CACHE-0004, FSIM-COV-011) are retired. Inventory anchors and pins
  follow the moved code, and the closure witness `fsim.llvm` is replaced by
  `fsim.application.static-kernel`.

| Case (simulate, CPU 9) | v4a1 | v4a7 | v4a8 |
|---|---:|---:|---:|
| original_throughput | 2.08 s | 15.3 s | 2.4 s |
| original_codec | >250 s | 120 s | 3.1 s |

Labelled ctest: 18 failures, all known (`tools/ctest-known-v4.txt`). The
`.compiled` names on the B96 list are now `.v4`, and five entries named
deleted tests.

Sweep `v4b6`: the frozen binary `fsim-archive/v4a8`, `--engine v4`, against
`b96x1`.

| Suite | Pass (base) | Pass (v4) | Planned | Admitted | host=0 | Host processes | Hosted processes |
|---|---:|---:|---:|---:|---:|---:|---:|
| ivtest | 2635 | 2642 | 2273 | 2273 | 2273 | 0 | 2592 |
| sv-tests | 1495 | 1495 | 387 | 387 | 387 | 0 | 422 |
| verilator | 2065 | 2070 | 2087 | 2087 | 2087 | 0 | 3647 |
| vests | 3646 | 3646 | 1606 | 1606 | 1605 | 1 | 980 |
| nvc | 1261 | 1261 | 1209 | 1209 | 1198 | 12 | 1058 |
| vhdl-compliance | 65 | 65 | 65 | 65 | 65 | 0 | 86 |

- **Losses against `b96x1`: 0 (G2 met).** Every planned simulate admits the
  kernel; no design-level refusal remains.
- **Host processes (G3 open, 12 cases).**
  - Eight designs have no native member and one VHDL process beside
    implicit-signal drivers (SystemVerilog scheduling domain). The planner
    counts the drivers as SystemVerilog processes and plans the design in
    SystemVerilog mode, which leaves the VHDL process on the host.
  - Two designs (`bounds43`, `issue1161`) have only port-conversion
    programs; the trivial plan counts them as host processes.
  - Two mixed designs (`vlog1`, `issue1285`) have a Verilog process with
    non-`logic` registers in a VHDL kernel.

### 2026-10-25 (later): M1 — no losses on `--engine v4` (sweep `v4b3`)

`--engine v4` selects the static kernel with no per-process JIT. Every
gate sweep now runs on it; the runner and the suite tools take
`--engine v4`/`ENGINE=v4`. The planner logs a census under
`FSIM_PROFILE_PHASES`, one `static-kernel-host reason=` row per reason that
keeps processes on the host. The kernel-on fixes:
- **Package initializers.** Package static initializers run before the
  kernel's first activation.
- **Dynamic indices.** Out-of-range dynamic indices follow the LRM default
  values.
- **Behavioral divergences.**
  - Pause, Report and string operations in the behavioral tier.
  - Access completeness checks.
  - Gold-file output ordering.
- **VHDL behavioral tier.** VHDL processes may run as behavioral members
  (`FSIM_STATIC_KERNEL_VHDL_BEHAVIORAL=0` turns this off).
- **Kernel NBA commit.** While the host still has Active or Inactive work in
  the slot, the kernel's NBA commit waits for a host update-region task
  (IEEE 1800-2023 4.4.2.4); inside that task kernel updates commit at once.
- **Levelization.**
  - Combinational members are ordered by every signal they read, not only
    by their sensitivity.
  - Writers of one signal are ordered by process id.
- **Host inputs.**
  - A host signal whose only writer is one kernel member is mirrored into
    the kernel when the write is staged.
  - Designs with force/release do not use this mirror.

Sweep `v4b3`: the frozen binary `fsim-archive/v4a3`, `--engine v4`, against
`b96x1`. In the table below, "Pass (base)" is the `b96x1` count.

| Suite | Pass (base) | Pass (v4) | Planned | Admitted | host=0 | no_members | vhdl_partial | unknown_dependencies | gate | other refusals | Host processes |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| ivtest | 2635 | 2640 | 2273 | 1738 | 1367 | 321 | 0 | 102 | 79 | 33 | 3343 |
| sv-tests | 1495 | 1495 | 387 | 234 | 130 | 77 | 0 | 74 | 0 | 2 | 684 |
| verilator | 2065 | 2071 | 2087 | 1508 | 1032 | 35 | 0 | 484 | 54 | 6 | 4929 |
| vests | 3646 | 3646 | 1606 | 937 | 937 | 507 | 98 | 11 | 0 | 53 | 4838 |
| nvc | 1261 | 1261 | 1209 | 646 | 578 | 372 | 145 | 5 | 29 | 12 | 2974 |
| vhdl-compliance | 65 | 65 | 65 | 0 | 0 | 59 | 6 | 0 | 0 | 0 | 96 |

- **Losses against `b96x1`: 0 (M1 met).**
- **Top host reasons.**

  | Reason | Cases | Processes |
  |---|---:|---:|
  | `opaque_access:ClassAllocate` | 587 | 633 |
  | `behavioral_string_register` | 563 | 726 |
  | `design_unknown_dependencies` | 442 | 1139 |
  | `SystemVerilogScalarBinary` | 339 | 598 |
  | `behavioral_not_initialized` | 290 | 2796 |
  | `shape_vhdl_once` | 201 | 317 |
  | `design_vhdl_partial` | 162 | 3127 |

- **Next (M2/M3).**
  - Design: processes the kernel cannot run natively become "hosted
    members". The kernel schedules them in its own regions and runs them
    with the reference operation semantics.
  - Opaque processes stop refusing the design: the kernel publishes every
    owned signal and imports host writes to it.
  - Coverage, trace, foreign-library, specify and `vcd_control` stop being
    gates; an access plan takes their place.

### 2026-10-25: resumption after the LRM closure; corpus census

The migration resumes after the LRM closure (Batch 96, `d7dfa257`). The owner's
direction:
- the legacy per-process compiled engine no longer needs to work;
- at the end, the whole six-suite LRM corpus runs on v4.

The baseline census ran the closure binary (`6803a2de`) over the corpus with
`FSIM_STATIC_KERNEL=1`, on the runner's default `--engine interpreter`. Kernel
members run as native code; the remaining processes run on the reference
evaluator.

| Suite | Pass, kernel off | Pass, kernel on | Kernel planned | Admitted | no_members | vhdl_partial | unknown_dependencies |
|---|---:|---:|---:|---:|---:|---:|---:|
| ivtest | 2635 | 2567 | 2194 | 1723 | 215 | 0 | 223 |
| sv-tests | 1495 | 1495 | 387 | 225 | 40 | 0 | 120 |
| verilator | 2065 | 2052 | 2033 | 1290 | 82 | 0 | 655 |
| vests | 3646 | 3646 | 1606 | 24 | 1244 | 164 | 174 |
| nvc | 1261 | 1259 | 1180 | 219 | 689 | 199 | 73 |
| vhdl-compliance | 65 | 65 | 65 | 0 | 0 | 0 | 65 |

- **Admission.** 47% of the planned cases admit the kernel; "admitted" still
  leaves some processes on the host.
- **Losses.** Switching the kernel on loses 97 passing cases. The largest
  group is 37 package static initializer failures; the rest are behavioral
  divergences (31), dynamic-index errors (7), force/release and `$stop`
  cases (13), and singles.
- **Gaps.** VHDL has no behavioral tier, so VHDL testbenches are refused
  (`no_members`, `vhdl_partial`). `unknown_dependencies` refuses 1310 cases.
- **Plan of record.** The resumption plan sets milestones M0–M4: plumbing and
  census, kernel-on correctness, admission, full ownership, then switch and
  retirement. Gates G1–G5 are the definition of done. The plan is in the
  local handoff `.local-artifacts/v4-migration/HANDOFF.md`.
- **Owner decisions (2026-10-25).**
  - Every process runs inside the v4 engine; no host processes remain.
  - `--engine compiled` becomes an alias of v4.
  - Excluded race cases stay excluded, even where the kernel happens to pass
    them.
  - Gate sweeps run on `--engine v4`; the interpreter sweep becomes a
    periodic oracle check.

### 2026-10-08 (later): exit criteria met — campaign `v4-corpus-1008d`

Candidate 847d6c56, frozen as `v4cand-corpus-1008d`. Configuration `llvm_o2_aot`
(elaborate `--aot --aot-scope all`), 3 samples, CPU 9, xsim measured in the same session.
All 30 pair verdicts passed; the correctness lines are identical to xsim's.

| Case | xsim total | xsim simulate | fsim total | fsim simulate | e2e | Simulate ratio |
|---|---:|---:|---:|---:|---:|---:|
| original_codec | 29.66 | 7.49 | 12.20 | 2.48 | 2.43× | **3.02×** |
| original_throughput | 15.85 | 7.44 | 4.88 | 1.63 | 3.25× | 4.58× |
| mixed_codec | 24.96 | 6.54 | 10.52 | 2.08 | 2.37× | **3.15×** |
| mixed_throughput | 12.52 | 5.99 | 4.14 | 1.42 | 3.02× | 4.20× |
| codex_reference_mode0_frames1 | 9.09 | 3.83 | 2.53 | 0.12 | 3.60× | 32.8× |
| codex_reference_mode0_frames2 | 9.29 | 3.83 | 2.58 | 0.12 | 3.61× | 32.8× |
| codex_reference_mode1_frames1 | 9.79 | 3.83 | 2.63 | 0.12 | 3.73× | 32.8× |
| codex_reference_mode1_frames2 | 9.89 | 3.83 | 2.63 | 0.12 | 3.77× | 32.8× |
| codex_throughput_default | 10.25 | 4.03 | 2.83 | 0.27 | 3.63× | 15.1× |
| codex_throughput_direct_syndrome | 8.79 | 3.98 | 2.48 | 0.22 | 3.55× | 18.3× |

**Both exit criteria (plan §9 D6, 2026-10-08) are met:**
- the geometric mean of the e2e speedups is **3.25×** (≥3×);
- every case's simulate phase is **≥3×** faster than `xsim -R`.

**Margins are thin.** original_codec simulate passes at 3.02×, and the machine's speed
drifts about 5% over hours (`1008c` measured 2.94× for nearly the same code).
mixed_codec has 5% headroom.

### 2026-10-08 (later): plain stores for silent slots in templates

**What changed.** Canonicalization marks a narrow `store_slot` to a silent slot
(`aux = 1`). The mark is part of the template's shape, so units whose slot is not silent
get their own template. Codegen emits a plain store for these: no old-value load, no
comparison, no notification. Before, the silent bit came only from the bindings at run
time, so even the hot tier kept the comparison and both branches for every
partition-internal net.

**Results**, interleaved A/B against the 1008c binary, output identical:
- original_codec: 2.63 → 2.53 s.
- original_throughput: 1.76 → 1.69 s.

**Not kept: a higher tier for clocked templates.**
- Giving all of them the hot tier cuts original_codec by 0.14 s, but costs +3.2 s of
  elaborate there and +7.9 s on mixed_codec: the geomean would drop to about 2.8×.
- A units × size weight gains only 0.03 s.

### 2026-10-08 (later): confirming AOT campaign `v4-corpus-1008c`

Candidate 01590e32, `llvm_o2_aot`, 3 samples, CPU 9, xsim measured in the same session.
The machine ran slower than during `1008b`: xsim original_codec simulate 7.59 s against
7.34 s.

| Case | xsim simulate | fsim simulate | Simulate ratio | e2e |
|---|---:|---:|---:|---:|
| original_codec | 7.59 | 2.58 | **2.94×** (needs ≤2.53 s) | 2.11× |
| mixed_codec | 6.59 | 2.13 | 3.10× | 2.32× |
| mixed_throughput | 6.14 | 1.48 | 4.16× | 3.01× |
| original_throughput | 7.65 | 1.78 | 4.31× | 3.26× |
| codex (six) | 3.88–4.08 | 0.12–0.27 | 15–34× | 3.55–3.81× |

- **Geometric mean e2e: 3.23×.**
- **Simulate ≥3×:** nine of ten cases. original_codec misses by 0.05 s.

### 2026-10-08 (later): persisted canonical templates; partition store forwarding

- **Canonical templates and per-unit bindings are persisted** (kind `native`, keyed
  by the canonicalization build).
  - `build_native` skips canonicalization and grouping when a recorded image fits: the
    unit count, the template indices and each template's code length must match.
  - Native stage: original_codec 70 → 26 ms.
  - Interleaved A/B against the campaign binary: original_codec 2.61 → 2.55 s,
    mixed_codec 2.19 → 2.10 s.
- **Partition store-to-load forwarding.** A load of a whole narrow slot that a
  branch-free member of the same partition stored earlier in the pass becomes a register
  copy; the store stays. 15,000 loads in original_codec, about −0.03 s.
- **Smaller changes:**
  - The VHDL commit's per-slot record is 16 bytes. Prior values always go to
    `round_before_`.
  - Restored specializations are moved, not copied.
  - The body-image varint decoder skips per-byte bounds checks when it can.
  - `from_aval_bval` masks inline words directly.

Parity is identical on all ten cases, and ctest matches the baseline.

### 2026-10-08 (later): confirming AOT campaign `v4-corpus-1008b`

- Candidate a37af095, frozen as `v4cand-corpus-1008b`.
- Configuration `llvm_o2_aot`: elaborate `--aot --aot-scope all`, simulate
  `--compiled-processes all`.
- 3 samples, CPU 9, xsim measured in the same session.
- All runs pass their correctness patterns.

| Case | xsim total | xsim simulate | fsim total | fsim simulate | e2e | simulate |
|---|---:|---:|---:|---:|---:|---:|
| original_codec | 28.04 | 7.34 | 12.50 | 2.53 | 2.24× | **2.90×** |
| original_throughput | 15.70 | 7.44 | 4.98 | 1.78 | 3.16× | 4.19× |
| mixed_codec | 24.19 | 6.38 | 10.46 | 2.18 | 2.31× | **2.93×** |
| mixed_throughput | 13.53 | 6.24 | 4.45 | 1.53 | 3.04× | 4.09× |
| codex (six cases) | 8.95–10.25 | 3.88–3.98 | 2.48–2.83 | 0.12–0.27 | 3.56–3.81× | 15–34× |

- **Geometric mean e2e: 3.23×** (criterion met).
- **Simulate ≥3×:** eight of ten cases.
  - mixed_codec needs ≤2.13 s.
  - original_codec needs ≤2.45 s.

### 2026-10-08 (later): more codegen effort ahead of time

Code built by `elaborate --aot` puts its compile time in elaborate, where the e2e
geometric mean has room. Two new defaults apply only when building ahead of time:
- cold templates also run `simplifycfg`;
- hot (partition) templates use the full instruction selector.

Code compiled while simulating is unchanged. The cache identity covers the knobs, not the
mode, so AOT objects are found at simulate.

original_codec, paired A/B on the same binary (old settings through a wrapper):
simulate 2.80 → 2.65 s, elaborate +0.57 s.

**Rejected:** a lower hot threshold (−0.03 s for +0.5 s).

### 2026-10-08 (later): persisted specializations and compiled member bodies

`elaborate --aot` now also stores two more results beside the kernel plan, and
`simulate` restores them:
- **VHDL specializations** (`StaticKernelSpecializations`): each member's appended
  specialized operations and origins, or "not specialized". The bytes are written with
  the artifact codec's operation encoder.
- **Compiled member bodies** (KIR): varint-encoded field by field, about 30 MB for
  mixed_codec; a direct struct copy was 135 MB.

How restore is guarded:
- A body is restored only if its member's process and operation count match.
- Keys cover the artifact digest and the planner, specializer and compiler builds.
- `FSIM_STATIC_KERNEL_PLAN_CACHE=<plan|specializations|bodies>` skips one kind;
  `=0` skips all three.
- `FSIM_KERNEL_VERIFY_BODIES=1` also compiles each restored member and reports any
  field that differs.

mixed_codec compile stage: 302 → 66 ms.

**A latent interpreter bug, now fixed.** `execute_body` treated `load_slot9`'s slot index
as a register (`registers[inst.x]`). The value was unused, but the read could fall
outside the register file. With the new allocation layout it segfaulted on mixed_codec;
valgrind showed the invalid read also happened before this change.

Parity is identical on all ten cases, and ctest matches the baseline.

| Case | Simulate | Target |
|---|---:|---:|
| mixed_codec | 2.16 s | 2.25 s (**met**) |
| original_codec | 2.66 s | 2.58 s |
| original_throughput | 1.87 s | 2.62 s |
| mixed_throughput | 1.48 s | 2.10 s |

The machine ran faster during this measurement than in earlier ones.

### 2026-10-08 (later): trusted artifact load, persisted kernel plan

**Owner decision (2026-10-08).** `fsim simulate` trusts a checksummed artifact from a
matching build. It does not re-derive and cross-check it:
- The serialized driver inventory is adopted. Before, it was recomputed through a full
  region-graph build and compared.
- The DesignIR validity and runtime-projection checks are skipped.
- `FSIM_VERIFY_ARTIFACT=1` restores the checks (`elaboration::detail::TrustedArtifactLoad`).
- Checksum verification itself is unchanged.

**The static-kernel plan is persisted.**
- `elaborate --aot` stores the plan in the workspace's `static-kernel` object cache. Its
  key covers the artifact's content digest, the planner build and the plan's environment
  knobs.
- `simulate` restores it instead of planning: original_codec planning goes from 275 ms
  to 10 ms. With the inventory check gone, simulate no longer builds the region graph.
- A plan that does not fit the design (formats or references out of range) is
  discarded, and the planner runs. `FSIM_STATIC_KERNEL_PLAN_CACHE=0` always plans.

Parity is identical on all ten cases, and ctest matches the baseline.

| Case | Simulate | Target |
|---|---:|---:|
| original_codec | 2.85 s | 2.58 s |
| mixed_codec | 2.43 s | 2.25 s |
| original_throughput | 2.00 s | 2.62 s |
| mixed_throughput | 1.59 s | 2.10 s |

### 2026-10-08 (later): VHDL commit skips unchanged Logic9 writes

- **The VHDL commit's unchanged-write skip now covers 4-plane (Logic9) slots.**
  `std_logic` signals are Logic9, so the skip never fired in mixed designs before.
  - It compares the planes `store_planes_word` would write.
  - mixed_codec, interleaved A/B with frozen binaries: 2.68 → 2.56 s.
- **The fast member run caches the register-file pointer** in its `FastRun` entry. This
  removes one dependent cache miss per run. Interleaved A/B: 2.69 → 2.65 s.
- **Not kept:** prefetching the next members' run entries and register files (2.64 vs
  2.66 s).

Parity is identical on all ten cases, and ctest matches the baseline.

| Case | Simulate | Target |
|---|---:|---:|
| mixed_codec | 2.53 s | 2.25 s |
| mixed_throughput | 1.61 s | 2.10 s |
| original_codec | 3.27 s | 2.58 s |
| original_throughput | 2.14 s | 2.62 s |

### 2026-10-08 (later): report output buffering; replay measures like the campaign

- **The replay tool overstated simulate.** `r37-analysis/tools/replay.py` captured output
  through a pipe to Python. `perf_campaign.py` writes it to files. The tool now does the
  same: mixed_codec read 2.90 s through the pipe and 2.66 s with a file.
- **VHDL reports flushed standard output twice per report.** mixed_codec prints 11k
  numeric_std metavalue warnings, which cost 11k `write` calls. They now flush only when
  standard output is a terminal. Reports and `$display` share stdio's buffer, so their
  order is unchanged. Write calls: 11,204 → 580. Output is byte-identical.
- **A failed check (integer range, assertion) in two-state code** now hands over to the
  full code too.

Simulate phase, writing output to files (as the campaign does):

| Case | Simulate | Target |
|---|---:|---:|
| original_codec | 3.16 s | 2.58 s |
| original_throughput | 2.07 s | 2.62 s (**met**) |
| mixed_codec | 2.59 s | 2.25 s |
| mixed_throughput | 1.74 s | 2.10 s (**met**) |
| codex cases | ≤0.26 s | **met** |

The estimated e2e geometric mean (AOT) is about 3.5×.

### 2026-10-08 (later): two-state code hands slow paths to the full code

**What changed.** In two-state VHDL code, a value that is not all 0/1 no longer goes
through a slow path that calls the evaluate helper and merges back. Instead the full
code takes over at that instruction (frame status 4, `reserved` = the instruction). This
applies to Logic9 slot reads (`load_slot9`), exact field reads (`load_field9`) and every
`with_fallback` fallback such as integer overflow.
- This is safe because the instruction has no effects before its fallback, and every
  earlier result is already in the register file.
- The fast path now continues in its own block, with no merge or phis. At the cold tier
  that block boundary was the cost.
- **Exception:** container reads of elements outside the arena take their slow path
  every time, so they keep it.
- Hand-overs are rare: about 16k per mixed_codec run, all of them reads of X or 'U'
  values. `FSIM_PROFILE_KERNEL` counts them by instruction.

Results:

| Case | Simulate before | Simulate after | Target |
|---|---:|---:|---:|
| mixed_throughput | 2.15 s | 2.03 s | 2.10 s (**met**) |
| mixed_codec | 3.23 s | 2.86 s | 2.25 s |

### 2026-10-08 (later): setup costs at load and kernel construction

Three setup costs that grew with instance count:
- **Kernel compile cleared dense flags over all slots.** For each member it zeroed
  `slots_.size()` and `families_.size()` arrays (47k slots × 100k members on
  original_codec). These are now sorted lists of the slots and families the member
  writes. Compile stage: 145 → 96 ms.
- **Signal values were decoded bit by bit** (`PackedLogic4::from_msb_string`, one
  plane-storage write per bit). They are now decoded a word at a time.
- **The string intern pool's shards were `unordered_map<string, weak_ptr>`.** Each call
  hashed twice and copied the key. They are now open-addressed tables of (hash, string)
  that reuse stored hashes when they grow. Interning restores about 100k hierarchy paths
  at load.

original_codec simulate is 3.21 s (from about 3.40). The setup that remains is spread
over many per-instance analyses of 30–120 ms each:

| Item | original_codec |
|---|---|
| Region-graph program analyses at load (needed by the driver-inventory check and the plan) | ≈0.20 s |
| Runtime program decode | ≈0.30 s |
| Kernel construction | ≈0.39 s |
| Host population | ≈0.15 s |
| Kernel plan | ≈0.08 s |

The run loop is real work: 10.7M native runs, 15M change notifications and 25M
schedules. Slots with nothing to notify are already silent.

### 2026-10-08 (later): generated-IR quality at the cold tier

Most template code is compiled at the cold tier (O0, fast instruction selection, fast
register allocator). The emitted IR was examined against what LLVM's passes remove
(mixed_throughput's cold module: 455k IR instructions for 50k KIR instructions):
- About 28% of the IR is GEPs, 15% loads and 14% stores.
- The run-time cost is in block structure. The fast allocator spills every live value at
  each block boundary, and the emitter made blocks it did not need:
  - an X-check block before each branch on a known condition (`br i1 false`);
  - a slow-path diamond for fast paths that are always taken;
  - deopt checks on operands without 'U' bits.
- Register-file loads are rare (6.5k), so the per-block value cache works. Register-file
  stores are many (38.6k): VHDL deoptimization needs them.

mixed_codec, AOT (run = interpreter time; codegen = both AOT groups):

| Variant | Run | Codegen |
|---|---:|---:|
| Before | 2.33 s | 4.39 s |
| Codegen O1 (fast instruction selection) | 1.76 s | 25.3 s |
| Codegen O1 with the fast register allocator | 1.74 s | 23.5 s |
| O0 with the greedy allocator | 1.97 s | 15.6 s |
| Pipeline `sroa,simplifycfg` | 2.18 s | 4.76 s |
| Pipeline `sroa,early-cse<memssa>,simplifycfg` | 2.16 s | 5.52 s |
| Pipeline `sroa,instcombine,simplifycfg` | 1.95 s | 15.1 s |
| **Emitter folds constant conditions (kept)** | **2.19 s** | **3.97 s** |
| Folding plus `simplifycfg` | 2.10 s | 4.40 s |

- **Register allocation is not O1's lever.** O1 with the fast allocator keeps the whole
  gain, so the gain comes from the other machine passes.
- **The emitter now folds conditions the builder proves constant.** A branch on a known
  value has no X check. A `with_fallback` whose fast path always holds has no slow path.
  A deopt or 'U' guard on operands without 'U' bits is dropped. This is faster to run
  and faster to compile.
- **Not taken:** removing the write-queue capacity check per deferred store; the check
  stays.
- **The VHDL commit skips writes that don't change the slot.** This applies to an
  untouched slot (two planes, one word): there is no prior-value copy and no change check.
  `commit_round`'s slot-touch time halved in the profile. The gain is within the noise on
  mixed_throughput.
- **Wide part inserts no longer go through the reference path.** A narrow, known field
  written into a wide Logic4 register at a dynamic index (`DynamicPartInsert`, 256- and
  264-bit targets in mixed_codec, about 240k per run) is written in place. Before, the
  reference path copied the whole value twice. mixed_codec simulate: 3.24 → 3.17 s.
- `FSIM_STATIC_KERNEL_LLVM_ARGS` (diagnostic) passes LLVM options. `DUMP_IR` now names
  each function's template index. The perf map also covers code loaded from the AOT
  cache.

### 2026-10-08: new exit criteria, static-kernel AOT, elaboration memos

**Exit criteria (owner, plan §9 D6).**
- The geometric mean of the per-case e2e speedups over xsim must be at least 3×.
- In every case, `fsim simulate` must be at least 3× faster than `xsim -R`.
- Elaborate may build the kernel's native code (`--aot`).
- On `v4-corpus-1008a` the geometric mean was 3.63×. The simulate-phase ratios were:

  | Case | Simulate-phase ratio |
  |---|---:|
  | mixed_codec | 1.39× |
  | original_codec | 1.54× |
  | mixed_throughput | 2.30× |
  | original_throughput | 2.98× |
  | codex | 8.7–18.6× |

**Static kernel AOT.**
- `fsim elaborate --aot` now sets up a simulation without trace or coverage. The kernel
  is built inside it (`StaticKernelAheadOfTimeScope`), and every template is compiled,
  including lazy and full-code templates.
- Objects go to `<cache>/static-kernel`, one per tier group. They are stored with an
  index named by the keys of all the kernel's templates. Each template key covers:
  - its body, tier and form;
  - the resume points its full code continues at;
  - the code generator's identity: the build stamp, LLVM version, host CPU and
    features, and the codegen environment.
- Simulate looks up the same templates (`StaticKernelCodegen::available`). It links the
  objects with JITLink, restores two-state resume points, and runs templates natively
  from the start.
- Generated code calls the runtime helpers by name (`fsim_sk_*`, defined with
  `absoluteSymbols`) instead of by address.
- Measured simulate phase:

  | Case | Before AOT | With AOT |
  |---|---:|---:|
  | mixed_throughput | 2.73 s | 2.22 s |
  | mixed_codec | 4.84 s | 3.6 s |
  | original_codec | 5.04 s | 3.6 s |

  AOT elaborate costs +1.1 s on mixed_throughput, about +5.5 s on mixed_codec and about
  +5.4 s on original_codec. That includes the artifact reload, kernel setup and
  compiling every template.
- Outputs match the frozen ones.

**Elaboration.**
- **Type-mark lookups.** `effective_vhdl_subtype` skips name resolution for a type mark
  that has no type, subtype or generic-type declaration in the design, such as a
  predefined or IEEE type. This uses `vhdl_type_declarations_named`. Saves 0.26 s on
  mixed_codec.
- **Design-wide call memo.** It is shared through `VhdlInitializerMemoContext` and
  covers:
  - pure functions of non-generic packages, in both the typed and the integral
    evaluator, keyed by callable and argument values, with the work replayed;
  - the callable declaration a call expression names, for units whose actuals are all
    generic constants;
  - per evaluator, the value declaration a name resolves to.

  mixed_codec elaborate went from 4.3 s to 3.5 s and mixed_throughput from 1.39 s to
  1.24 s. The elaborated artifacts are byte-identical.
- **Codegen.** Binding words and slot pointers are hoisted into the entry block: 6% less
  codegen time.

**Runtime state.**
- Packed memories of one narrow Logic4 width are written as two dense bit planes
  (runtime-state schema 77).
- runtime.bin went from 88 MB to 66 MB on original_codec. Decode got 0.04–0.06 s faster.

**Rejected.**
- Word-plane encoding of every packed value: runtime.bin grew to 132 MB, and decode was
  barely faster.
- Compiling cold templates at LLVM Default: it crashes, and codegen took 23 s on
  mixed_codec.
- Lowering the hot threshold under AOT: no run-time gain.

**Where mixed_codec's simulate phase goes, with AOT (3.6 s):**

| Item | Time |
|---|---:|
| Load (decode 0.28 s) | 0.42 s |
| Kernel setup (plan 0.05, members 0.06, KIR and member specialization 0.31, native link 0.09) | 0.58 s |
| Interpreter start (time-zero runs, mostly on the reference evaluator) | 0.2 s |
| Run | 2.28 s |

Within the run, generated code is 53%, `commit_round` about 11% and scheduling about
7%. The rest is generic operations and the testbench threads. The owner chose to do
the architecture work this needs: fusing VHDL combinational members with exact
delta-depth publication, a persisted kernel image, and load and commit cuts.

### 2026-10-07: corpus (codec elaboration, testbench threads in the kernel)

The corpus run above showed where the codec cases spend their time. For
original_codec (30.9 s against 27.6 s for xsim):
- **Elaborate: 13.5 s.** A third of it was constant folding during expression
  lowering: 54 k fold attempts at about 110 µs each.
- **Simulate: 16.8 s.**
  - 7.0 s waits for the old JIT, which compiles the 11 testbench `initial` processes
    (121 k operations at O2) with a cold cache.
  - The kernel takes 4.7 s.
  - The host runs the testbench for about 2.9 s.

Changes:
- **Constant evaluation caches** (`specialization_cache.hpp`).
  - Each constant name's declaration is memoized per specialization and expression
    record.
  - Each declaration's value is cached. A unit-scope declaration whose evaluation reads
    no hierarchy identity is shared with derived generate-occurrence specializations
    (`derive_occurrence_specialization`). Values that read one stay per
    specialization, and reading such a cached value marks the outer evaluation too.
  - Specializations in one overlay class, when their overlay determines them, share
    all constant results. `overlay_class` now runs as soon as an instance's
    specialization exists.
  - The trigger: `GEN = gen_poly(PAR)` in `rs_encoder_top` was evaluated once per
    generate tap (145 times, 20 ms each) for only 8 distinct parameter sets.
  - Result: folding went from 6.0 s to 0.2 s, and original_codec elaboration from
    13.5 s to 6.6 s.
- **Private arrays in behavioral members.**
  - The planner admits `ContainerWrite` when its register is a fixed packed array
    that no `ReadContainerObject` binds. The interpreter copies a bound memory into
    the register, which the kernel would alias instead.
  - The kernel gives each such register its own elements-storage container,
    initialized to the type's default.
  - `ContainerWrite` compiles to a blocking `mem_write`, and the reference path
    handles it.
  - Frames that list private arrays save and restore their contents, keeping
    preserved results, exactly as the interpreter's frames do. Such a member runs every
    frame operation through the generic bridge, compiled code included.
  - The 64-container-register compile limit is removed; nothing depended on it.
  - The codec testbench threads now run in the kernel. The old JIT's 7 s wait is gone,
    and original_codec simulate went from 16.8 s to 9.95 s, of which kernel code
    generation is now 3.0 s.
- **Parity.**
  - Nine cases print exactly what the frozen build printed (sorted lines).
  - mixed_codec prints 11 fewer `numeric to_integer detected a metavalue` warnings
    (decoder lines 263 and 265 before reset). The default engine without the kernel
    prints the new counts (24 and 9), so the frozen v4 build's extra warnings came from
    running the testbench on the host.
  - Vivado prints none of these warnings.
- **Element-net families read and written per leaf.**
  - The codec RTL's unpacked arrays (Chien–Forney `spe`, `se`, `sigma_next`; syndrome
    `s_mult`; encoder `fbm`; 32–33 leaves of 8 bits) are kernel families. Every whole
    read assembled a 264-bit `PackedLogic4`, and every element write rewrote the family:
    60% of original_codec's run.
  - A family read whose register feeds only constant extracts, each inside one leaf,
    now loads those leaves in place (`field_family`). This applies when the member
    writes neither the family nor its leaves and no barrier lies between the read and
    its last selection.
  - A SystemVerilog slice write that covers exactly one leaf stores that leaf.
  - original_codec's kernel run went from 5.2 s to 2.95 s, with output unchanged.
- **Kernel-held memories in native code.**
  - Elements-storage containers (behavioral members' private arrays) get
    `StaticKernelContainerInfo` storage 3.
  - Native code reads them, and writes them in place when blocking; nothing observes
    them.
  - Frames save private arrays per thread (the interpreter gives each fork branch its
    own frame stack) and only for callables whose frames list one.
- **Signal-backed memories written inline.**
  - Blocking element writes of element-slot memories (storage 1) and packed memories
    (storage 2) are now native.
  - Storage 1: the element table carries each slot's silence. Storage 2: the info
    carries the packed slot's silence (`packed_silent`). Writes follow the slot-store
    sequence: written when changed or silent, readers notified, the packed case with
    the field's offset.
  - The throughput testbench's 578 k helper calls went away, with no measurable time
    change: they were cheap.
- **Two-state code for SystemVerilog (`FSIM_STATIC_KERNEL_TWO_STATE=2`, opt-in).**
  - Enabling it for SystemVerilog gave wrong results, found by bisecting templates. Local
    registers live in allocas, but the handover continues full code from the register
    file. VHDL never hit this because its two-state templates always have a
    `shadow_base`.
  - Fixed: no local registers in two-state code, nor in full code with continuations.
  - It stays off by default. SystemVerilog members commonly hold X until reset, so most
    templates also need their full code. On the throughput case, code generation went
    from 250 ms to 540 ms and simulate from 2.53 s to 2.96 s.
- **Constant evaluation, continued.**
  - Specialization actuals are parsed lazily in the semantic `HirIntegralEvaluator`.
    Each construction used to parse every parameter.
  - Widths of declaration and callable types are cached per specialization
    (`record_type_widths`).
  - Constant functions whose bodies use `if`, loops or `case` over call-free expressions
    that only assign locals may now fold. An example is `alpha_pow_fn(PRIM_POW*apg)` in
    a 256-way generate. Before, 3456 callable bodies were lowered per elaboration, about
    0.57 s.
  - The evaluator gained a word-level path for Logic4 operands up to 64 bits, matching
    the general path's semantics (operand extension, wrap, signed division). The
    general path handles the rest, including errors.
  - The recursion guard is a small stack, not a hash set.
  - original_codec elaboration went from 6.4 s to about 5.0 s.
- **Process canonicalization.**
  - Representatives already passed the shareability check, so `share_operations` no
    longer rescans both lists (`shareable_checked`).
  - A template instance tries the template's last representative before building its
    grouping key.
  - Canonicalization went from 13.6% of codec elaboration to 3%.
- **Behavioral templates compile lazily, by work.**
  - Testbench threads are large and mostly cold: the codec testbench has six templates
    of about 11 k instructions, and almost none of the kernel's work.
  - Their templates are now lazy. The KIR interpreter runs them until their interpreted
    instructions reach size × (200 + size / 10), roughly the compile cost, which keeps
    the choice within about twice the better one (`note_lazy_work`).
    `FSIM_STATIC_KERNEL_LAZY_BEHAVIORAL=0` compiles them at once.
  - original_codec simulate went from 6.4 s to 5.0 s. The throughput testbench template
    (2 k instructions, 11 M instructions of work) is still compiled early, so the
    throughput cases are neutral.
- **Reference `binary_value` on words.**
  - Logic4 operands of at most 64 bits use `kernel_word::binary`, as kernel-compiled
    code does for every operator except `vhdl_match_equal`.
  - The VHDL time-0 prologue runs on the reference path. On mixed_codec the time before
    the interpreter starts went from 471 ms to 205 ms, and the run from 4.0 s to 3.6 s.
- **VHDL initializer memo across generate occurrences.**
  - Memo entries record whether their evaluation read a hierarchy identity (generate
    parameters, named hierarchy identities). Entries that did not serve overlays that
    differ only in hierarchy identities, with the same selected generates.
  - The trigger: `GEN := gen_poly(...)` in `rs_encoder_top.vhd`, sliced per tap in a
    for-generate, was evaluated 145 times (787 ms); now it is evaluated 8 times.
  - mixed_codec elaboration went from 4.9 s to 4.15 s.
- **Lazy codegen threshold checked.** Interpreting lazy templates instead of compiling
  them costs far more: throughput simulate 2.5 → 3.6 s, mixed 2.7 → 5.0 s.
- **overlay_class** indexes classes by unit; the linear scan was quadratic in the class
  count.
- **Diagnostics.**
  - `FSIM_PROFILE_KERNEL_PLAN` now names the rejected operation and lists every
    unsupported kind.
  - New replay tool `r37-analysis/tools/replay.py`: it reruns a campaign sample's
    recorded commands with another binary.

### 2026-10-07: Verilator reference (D6 second clause)

Verilator 5.052 (conda-forge, installed under `~/.local/opt/verilator`) on the Verilog
throughput round-2 fixture:
- **Build.** `--binary --timing -O3 --x-assign fast --x-initial fast`, C++ at
  `-O2 -march=native`, single-threaded. The build takes 25 s.
- **Parity.** Its `THRU` and `STIM_SUMMARY` lines match the Vivado transcript exactly.
- **Speed.** It runs in 0.30 s on CPU 9: 4.09 G instructions, 1.49 G cycles.

fsim's simulate phase on the same fixture (HEAD `d0c96e87`):

| Part | Time |
|---|---|
| Whole phase | 2.65–2.73 s: 35.2 G instructions, 12.1 G cycles |
| Process start | 0.08 s |
| Design load | 0.38 s |
| Kernel build | 0.53 s, of which code generation 0.26 s |
| Run | 1.67 s |

- **Ratios.** 8.8× Verilator for the phase, 5.5× for the run alone. The clause needs
  at most 2×, which is about 0.6 s.
- **Run-phase profile.**
  - Generated code: 45%.
  - Kernel runtime: 37% (notify, slot changes, slot writes, scheduling).
  - Lazy cold code generation: 15%.
  - Counts: 10.8 M native runs, 17.6 M notifications, 28.2 M schedules and 3.64 G
    SimIR operations over 44.7 k clock cycles.
- **Two-state code for Verilog templates fails.** Enabling the VHDL two-state path for
  Verilog templates gave wrong results: instance 2 reported `errs=22`. It was also
  slower: 39.9 G instructions. Reverted.
- **What closing the gap needs.** The plan's static scheduling of synthesizable logic
  (P2), ahead-of-time code generation at elaborate (P1), zero-copy artifact load, and a
  known-value fast path that is exact for Verilog (P5).
- **Commercial evidence.** Public evidence that commercial simulators reach 2× of
  Verilator is thin: Verilator's documentation claims "similar or better performance"
  than VCS and Xcelium, and the OpenHW CVW project reported Verilator more than twice
  as fast as VCS. Licence terms forbid published vendor benchmarks.

### 2026-10-07: D6 qualification (`v4-d6b-pair-1007`)

Frozen candidate `.local-artifacts/v4cand-d6b-1007` (the state of this commit). The full
suite fails only the control's 37 tests, and both kernel transcripts are identical to the
reference engine's.

| Case | Compile | Elaborate | Setup + simulation | Total | HEAD control | xsim |
|---|---:|---:|---:|---:|---:|---:|
| Verilog | 0.29 | 1.95 | 2.65 | **4.94** | 31.84 | 18.63 |
| Mixed | 0.54 | 1.49 | 2.75 | **4.82** | 26.06 | 15.10 |

Preflight, the absolute targets and the anti-slowdown guard passed. Against the control,
the paired ratios are 0.155 (Verilog) and 0.186 (mixed); `v4-d6a` gave 0.151 and 0.194.
The lazy codegen threshold costs Verilog a little and gains mixed more.

### 2026-10-07: paired D6 measurement, kernel dispatch and commit trims

**Paired campaign `v4-d6a-pair-1007`** (7 pairs, CPU 9, frozen candidate
`.local-artifacts/v4cand-d6a-1007`: mimalloc, two-state VHDL code, the fast dispatch
below). Preflight and the anti-slowdown guard passed.

| Case | Compile | Elaborate | Setup + simulation | Total | HEAD control |
|---|---:|---:|---:|---:|---:|
| Verilog | 0.29 | 1.90 | 2.40 | **4.58** | 30.36 |
| Mixed | 0.53 | 1.44 | 2.75 | **4.72** | 24.33 |

Verilog meets D6 (about 5.6 s). Mixed was 0.12 s over its 4.6 s, so these followed:
- **Fast dispatch.**
  - An ordinary member run touched the roughly 600-byte member record first, and that
    load was a cache miss (47% of `run`).
  - A compact `FastRun` record per member now holds the entry, bindings, program and
    body. It is refreshed after every other run, and anything unusual takes the old
    path.
  - Mixed simulate cycles fell 5.7% (14.20G to 13.39G). The rounds' vectors also keep
    their capacity (no allocation per round).
- **Commit records.** `commit_round` reads a 64-byte `CommitSlot` per slot (arena
  location, before-image, touched flag) instead of the slot record, and skips the
  `last_writer` store for single-writer slots. Cycles fell 2.3%.
- **Round order.** Rounds of more than 32 members are ordered through a member bitmap
  instead of a comparison sort. Cycles fell 1.9%.
- **Lazy codegen threshold** went from 256 to 1024 runs. Mixed simulate needs 2.3% fewer
  cycles, Verilog 1.2% more; Verilog has the margin.
- **Measured but not kept.**
  - Continuing two-state handovers in the KIR interpreter instead of compiling full code
    on the first one halved the single-template compiles (95 to 42) but cost 1.6% more
    cycles.
  - Zeroing 'U' literals that inserts overwrite completely made more templates two-state,
    but they then handed over more often: 0.8% more instructions.

### 2026-10-07: two-state VHDL code, simplifying IR builder

`e2e.py`, interleaved with the frozen build `.local-artifacts/v4ref-mimalloc-1007`
(mimalloc, before these two changes):

| Case | Build | Compile | Elaborate | Simulate | Total |
|---|---|---:|---:|---:|---:|
| Mixed | reference | 0.49 | 1.40 | 3.33 | 5.21 |
| Mixed | current | 0.50 | 1.41 | 3.16 | **5.07** |
| Verilog | reference | 0.40 | 1.92 | 2.63 | 4.95 |
| Verilog | current | 0.41 | 1.90 | 2.60 | **4.91** |

Parity holds on both designs: transcripts are identical, and mixed matches earlier builds
byte for byte. `FSIM_KERNEL_VERIFY` found no mismatch in five minutes of the mixed run.
- **Simplifying IR builder.** The emitter builds with `InstSimplifyFolder`, so `x | 0`,
  `x & ~0` and constant branches fold as they are created; the cold tier runs no clean-up
  passes. Eager cold codegen went from about 0.48 s to 0.45 s, with mixed simulate about
  0.04 s faster.
- **Two-state VHDL code.**
  - An upper-bound experiment that drops the X plane and 'U' mask in VHDL templates
    (unsound, but its transcript was identical) took mixed simulate from 3.27 s to 2.77 s.
  - In the real version, every VHDL template, except those with X- or U-carrying
    literals, compiles to two-state code that assumes every register's X plane and 'U'
    mask are zero.
  - An instruction whose result has X or 'U' bits (a load, a helper result, a generic
    operation) stores them and hands over to the template's full-semantics code at the
    next instruction (frame status 4, the instruction in `reserved`).
  - The full code is compiled on first need, with those instructions as entries. Both
    versions come from the same KIR, so the state is consistent.
  - A member runs two-state code only while its registers are known. The kernel rechecks
    after other runs and clears the planes of registers that are not live at entry.
  - A member that keeps meeting X or 'U' values switches to the full code: more than 15
    handovers covering at least an eighth of its two-state runs, or 64 runs with unknown
    registers.
  - Mixed simulate went from 3.26 s to 3.04 s (`FSIM_STATIC_KERNEL_TWO_STATE=0` versus on).
- **What did not work.** Resuming the reference evaluator after a guard (a SimIR
  operation) gave wrong values. The specializer fuses a wide `ReadSignal` into a KIR load,
  so the SimIR register it fills never exists in compiled state. Continuing in compiled
  full code at the KIR level avoids that.

### 2026-10-07: mimalloc, more exact VHDL templates, lazy cold codegen

Measured with `e2e.py` (medians of 3), parity identical on both designs, and the mixed
transcripts byte-identical to earlier builds.

| Case | Compile | Elaborate | Simulate | Total |
|---|---:|---:|---:|---:|
| Verilog | 0.40 | 1.84 | 2.47 | **4.71** |
| Mixed | 0.49 | 1.43 | 3.40 | **5.32** |

- **Allocator.** The owner asked about mimalloc and chose to vendor it.
  - Source: `third_party/mimalloc-3.5.3`, the unmodified upstream release archive with a
    manifest, SBOM and supply-chain rows. `cmake/FsimMimalloc.cmake` verifies and
    extracts it.
  - The `fsim` executable links mimalloc's `static.c` as its C and C++ allocator.
    `FSIM_MIMALLOC` controls it, and it is off for sanitizer and allocation-profiling
    builds.
  - On Windows a DLL with the upstream redirection module does the same. That path has
    not been built or run on a Windows host.
  - The glibc `hugetlb` re-exec in `main.cpp` is removed.
  - Preload A/B in fresh workspaces:

    | Allocator | Verilog | Mixed |
    |---|---:|---:|
    | glibc with `hugetlb` | 5.49 s | 5.69 s |
    | mimalloc 2.1.7 with large OS pages | 4.85 s | 5.45 s |
    | mimalloc 3.5.3 | 4.77 s | 5.18 s |

  - mimalloc 3.5.3 gains the same with or without large OS pages, so Windows needs no
    special privilege.
  - The extra glibc tunables (`mmap_threshold`, `trim_threshold`, `top_pad`) gained only
    about 0.03 s.
- **Exact VHDL templates, second step.**
  - Scalar entries keep their original restrictions. Any occurrence they exclude
    (variables, calls, partial drivers, unit processes in architectures with if-generates)
    is stored as an exact entry.
  - The remap now maps clock and gate reads, signal attribute queries (`'event`,
    `'last_value` and the like), projected and dynamic slice writes, and `Assert`.
  - VHDL process lowering went from 0.20 s to 0.11 s of CPU (61 of 170 replay), and mixed
    elaboration from 1.76 s to 1.64 s before mimalloc.
- **Lazy cold codegen.**
  - Cold member templates are compiled once they have run `FSIM_STATIC_KERNEL_LAZY_RUNS`
    times (default 256; 0 compiles everything at once), in batches of 32. Until then they
    run on the KIR interpreter, which is about 3× slower than native code.
  - Mixed codegen went from 0.53 s to 0.28 s (286 templates in 11 batches) and simulate
    by about 0.07 s; Verilog is unchanged.
  - Thresholds: 64 gave no gain, 256 and 1000 gained about 0.07 s, 4000 lost.
- **Measured but not changed.**
  - Static warm and hot tiers for more member templates: no gain on mixed at hot
    thresholds of 8192 or 2048.
  - Word loops instead of `memcpy`/`memcmp` in `commit_round`: neutral, because the cost
    is memory access to the slots.
  - Element port actuals (`a => S(gi)`) are copied by processes that add a delta the LRM
    does not have (about 2.4M mixed runs). Aliasing them would change elaboration
    semantics, so it is not done.

### 2026-10-07: D6 work after Phase 1 (compile, elaboration, runtime state)

End-to-end harness `r37-analysis/tools/e2e.py` (fixture roots, fresh workspaces, CPU 9,
static kernel, medians of 3). The frozen Phase 1 binary measured 6.48 s (Verilog) and
7.88 s (mixed) in the same harness.

| Case | Compile | Elaborate | Simulate | Total |
|---|---:|---:|---:|---:|
| Verilog | 0.47 | 2.10 | 2.66 | **5.23** |
| Mixed | 0.60 | 1.76 | 3.51 | **5.87** |

Both kernel transcripts match the reference engine (`kernel_parity.py`), and the mixed
transcripts are byte-identical to those of the build before the template changes. The
full suite fails only the control's 37 tests.
- **Compile.**
  - Per-object source mappings no longer re-normalize every source span's file name.
  - The workspace checks the design's structure once for all its objects (new
    `extract_compiled_object_set`).
  - `normalize_compiled_design` indexes HIR records by ID instead of searching linearly.
  - Span interning remembers canonicalized source paths while one model is built. The
    fixture roots reach the sources through a symbolic link, so each span cost several
    `readlink` calls.
  - Fixture VHDL compile went from 0.88 s to 0.50 s, Verilog compile from 0.84 s to 0.47 s.
    The compiled HIR objects are byte-identical.
- **VHDL validation memo.** Type and declaration validation is a pure function of the
  unit, its entity and the specialization actuals. Combinations that validated without a
  diagnostic are skipped when another instance repeats them. Mixed elaboration went from
  2.88 s to 2.33 s.
- **Exact VHDL templates.**
  - An occurrence whose specialization overlay equals a cached one's replays the cached
    process, including generated concurrent statements, any statement kind, processes
    with calls and local variables, and the unit's own signals.
  - Signal layouts now compare array element types structurally.
  - Templates are indexed by unit, statement, process and generate position.
  - Mixed elaboration went from 2.16 s to 1.76 s. 2,245 of 2,989 exact occurrences replay.
- **Constant-driver merge.** Each instance's constant generated drivers become one process
  (`FSIM_MERGE_CONSTANT_DRIVERS=0` keeps one each). Verilog went from 2.43 s to 2.35 s
  elaborate and from 2.87 s to 2.70 s simulate. The reference engine loses its compact
  startup writes; the owner accepted that, since it will be replaced. Elaboration tests
  that check per-statement shapes run with the merge off, and a new test covers the
  merged form.
- **Runtime state schema 76.**
  - Shared operation bodies are written verbatim.
  - Instances store override indices and debug-scope remaps.
  - Plain strings use a table.
  - With an external path table, any string-table entry that spells a hierarchy path is
    written as its path ID, so payloads carry no paths.
- **Profiling switches.** `FSIM_PROFILE_LOWERING=0` keeps the lowering census out of phase
  profiles; the census otherwise still follows `FSIM_PROFILE_PHASES`.
- **Remaining mixed costs** (simulate 3.5 s):
  - setup: decode 0.13 s, KIR compile 0.18 s, cold codegen 0.52 s;
  - run: about 2.65 s, with 10.8M combinational and 6.8M sequential member runs;
  - `commit_round` with its small `memcpy`/`memcmp` is about 11%;
  - about 1.3M helper or generic calls (container writes from the testbench,
    `dynamic_part_select`, 256-bit generic inserts).

### 2026-10-07: local registers, heap huge pages, host and planner trims

Both transcripts stay identical after every change (`kernel_parity.py`), and the three
static-kernel test targets pass.
- **Local registers in native code.** A KIR register that every run writes before reading
  (a must-defined forward dataflow over basic blocks, loops included) carries nothing from
  one run to the next. In bodies that never resume from the register file (not VHDL, so no
  deoptimization; not behavioral; no `generic` instruction), such registers become stack
  slots that SROA promotes to SSA values, instead of being stored to the frame on every
  write. Templates with a VHDL instance keep the frame (`StaticKernelTemplate::vhdl`).
  - 7,356 template registers, 6,813 local. Verilog simulate 4.27 s to 3.97 s; the hot O2
    templates compile in 265 ms instead of 325 ms. `FSIM_STATIC_KERNEL_LOCAL_REGISTERS=0`
    restores the frame stores.
- **Heap huge pages.** A large design's heap is hundreds of megabytes of small
  allocations: Verilog simulate took 214k minor page faults and 0.38 s of system time.
  With transparent huge pages in `madvise` mode, glibc asks for huge pages only when its
  `glibc.malloc.hugetlb` tunable is set, and it reads tunables only at process start. The
  `fsim` executable now re-executes itself once with the tunable set (`execv` of
  `/proc/self/exe`: same process, arguments and descriptors). Library and test callers are
  unaffected, and `FSIM_HEAP_HUGE_PAGES=0` keeps the default heap.
  - Faults fell to about 13k, system time to 0.08 s, and user time fell too (fewer TLB
    misses). Verilog simulate 3.85 s to 3.2 s; mixed simulate 4.0 s to 3.6 s; both
    elaborations by about 0.5 s.
- **Host start for a closed kernel.** Inert kernel members (no sensitivity, never
  initialized or final on the host) are skipped by the static fanout, start queueing,
  final-process scan, native dependency masks, SystemVerilog update-pool sizing and the
  switch scan of owned-driver composites. Kernel-owned signals get no host composite (the
  host never resolves them; a missing composite only selects the general driver path).
  `fusion_dormant_process` now marks the kernel host 2 so these skips can tell it apart.
  The region snapshot's member stubs share one operation body, and its builder no longer
  formats per-process purity diagnostics unless they are being profiled.
  - Start: about 265 ms to 45 ms.
- **Planner.** Edge-sensitive signals are computed once per ownership pass instead of
  scanning all candidates for each alias-family proxy: alias and fixpoint 55 ms to 9 ms.
- **Load.**
  - The restored design resolves its signal, string and container names directly in the
    artifact's canonical path table (`CanonicalHierarchyPaths`) instead of building its
    own table and remapping onto the canonical one. Under deferred validation (simulate)
    only those names are resolved, since elaboration froze exactly this design's paths
    into that table; other loaders still check every path. Freeze: about 150 ms to
    20 ms.
  - Restored interned paths are interned once per path ID.
- **Kernel setup.** Writer classification uses a dense VHDL flag per process and skips
  single-writer slots (43 ms to 2 ms). Partition construction uses one member-indexed
  scratch vector instead of per-group hash maps. Per-member `getenv` calls are hoisted.
- **Hot templates use fast instruction selection.** The optimizing backend's register
  allocation and machine passes carry most of its benefit. Fast selection halves the
  hot templates' compile time (about 265 ms to 115 ms) for about 100 ms more run time
  on this design. `FSIM_STATIC_KERNEL_HOT_FAST_ISEL=0` selects the full selector.
- **Notifications.** `native_notify` sits beside `slot_changed`, whose notify-target loop
  is inline. The ranged-reader, output, waiter and edge work is in
  `slot_changed_general`.
- **Measurements.** Wall times on this VM drift by 5–10%, so changes were compared
  against a frozen reference build, run interleaved (`.local-artifacts/v4ref-10070935`).
  - Verilog simulate: 4.27 s to about 3.07 s (`rep.py`).
  - Verilog elaborate: 3.43 s to 3.03 s.
  - Mixed: elaborate 2.93 s, simulate 3.62 s.

### 2026-10-07: startup trims (load validation, run-once members, shared analyses)

Each change below leaves both transcripts identical, and the elaborated snapshots
byte-identical where elaboration is touched.
- **Simulate skips the loader's trial population.** `from_state` populated a throwaway
  interpreter with every process program only to validate it. The simulate command then
  populates the real interpreter, which validates the same programs through
  `add_process_program_impl`, so `handle_simulate` now loads under
  `elaboration::detail::DeferredProgramValidation`. Other loaders, including the codec
  tests, still validate at load, and payload checksums are still verified.
  - Verilog simulate fell by about 0.3 s: the 151 ms population plus destroying the
    trial interpreter.
- **Run-once members are not compiled.** About 35k Verilog members are constant drivers
  that run once at start on the reference evaluator. Templates fell from 230 to 209.
  `FSIM_STATIC_KERNEL_COMPILE_ONCE=1` compiles them again.
- **Region graph: static read ranges once per operation body.** Processes that share a
  body have equal read widths, so the analysis runs 1,478 times instead of 85,547.
  - Load build: ranges 48 ms to about 1 ms. Elaboration: 88 ms to about 2 ms.
- **`freeze_hierarchy_paths`** reads debug-point scopes through `debug_point()` and
  `debug_scope()` instead of copying all 175k operations. Runtime decode fell from 603 ms
  to 560 ms.
- **`plan_static_kernel`** checks stored operations instead of expanded copies, mapping
  signal operands through `OperationList::signal()`. Plan: 144 ms to 110 ms, with the same
  members, owned signals and containers.
- **Now** (`rep.py`, CPU 9):
  - Verilog: elaborate 3.43 s, simulate 4.27 s.
  - Mixed: elaborate 2.99 s, simulate 3.94 s.

### 2026-10-07: kernel-owned time

- **What changed.** A closed kernel can run its own next time steps. Closed means every
  process is a member, there are no outputs and no host-written inputs. It does so when
  its next event is its own timer and the host scheduler has nothing pending up to that
  time (`Scheduler::next_pending_time`).
  - Both throughput cases fell from 134k kernel activations to 33 (134,048 warped steps).
- **Exactness.**
  - `kernel_now()` supplies the warped time for `%t`, the output and report hooks, and
    `WaitFor`. Output in a warped step reports delta 0, where the scheduler would have
    run it.
  - `$finish` in a warped step schedules a host task at that time. The scheduler reaches
    the same tick and delta before stopping, so the stop line is unchanged.
  - Kernel members never read `$time` directly; `ReadSimulationTime` is not admitted.
  - Both transcripts are byte-identical, the full test suite shows the 37 control
    failures and no others, and the static-kernel tests pass.
- **Gating.** `Simulation::run` allows the warp only when nothing outside the kernel
  needs each step. It is refused under any of:
  - a run limit;
  - active PSL directives (`VhdlPslExecution::active`);
  - signal or scalar observers or change hooks;
  - safe-point observers;
  - VPI handles or runtime updates;
  - SystemC.

  The kernel also checks the interpreter's change hooks, and gives the host one
  activation every 4,096 steps (interrupt latency). `FSIM_STATIC_KERNEL_TIME_WARP=0`
  disables it.
- **Simulate** (`rep.py`, five runs, CPU 9): Verilog 4.80 s to **4.68 s**, mixed 4.56 s to
  **4.18 s**. The warp alone measured 4.80 to 4.60 s and 4.56 to 4.18 s.

### 2026-10-07: paired measurement after the mixed kernel and specialization

Paired run, 7 pairs, CPU 9, against HEAD e8ecb67e, with the candidate frozen as
`v4cand-mixspec2-10070723`. Evidence:
`.local-artifacts/simulation-performance/v4-mixspec-pair-10070723`. Status
`qualified_absolute_targets`: preflight, parity on every pair and the anti-slowdown guard
all pass.

| Case | Control | Candidate | Compile | Elaborate | Simulate |
|---|---:|---:|---:|---:|---:|
| `original_throughput` | 31.68 s | **8.80 s** | 0.59 | 3.45 | 4.76 |
| `mixed_throughput` | 25.59 s | **8.40 s** | 1.14 | 3.05 | 4.21 |

- Verilog/mixed is 1.048, inside the contract's 1.05. Mixed improved more than Verilog in
  this round, so Verilog work is next to keep the margin.
- Against the previous paired run, Verilog went from 9.72 s to 8.80 s and mixed from
  13.47 s to 8.40 s.
- **Phase 1:** total ≤10 s is met. Simulation ≤3 s is not (4.76 s).
- **Full test suite:** the 37 control failures and no others, after updating
  `runtime_direct_artifact_rows_test`'s list of unsupported schemas to 73 and 75.

### 2026-10-07: mixed-language kernel by default, VHDL body specialization

**One kernel for both languages** (owner direction: VHDL and Verilog in one kernel; design
in §4c).
- A design with VHDL and SystemVerilog candidates now plans one mixed kernel by default
  (`FSIM_STATIC_KERNEL_MIXED=0` keeps the majority language only). If the mixed plan is
  refused, the planner retries without it.
- **Fix: first-round initialization.** VHDL `once` members (constant port actuals such as
  `b => to_unsigned(i+2, 4)`) ran before the first round and their deferred writes were
  lost. They now join the first VHDL round, which also fixes the `static_kernel_vhdl` test
  in mixed mode.
- **`vhdl_unowned` only for VHDL accesses.** A host-routed signal whose kernel readers
  and writers are all SystemVerilog members is exchanged through the host, as in a
  SystemVerilog kernel. The `rs-vhdl` `rs_thru_tb` (raw `$urandom` testbench: one
  testbench process stays on the host and shares `cyc` with a kernel thread) had
  disabled the whole kernel.
- `mixed_throughput`: all 5,036 members compiled (the SystemVerilog testbench as
  behavioral threads), no host outputs, transcript byte-identical to the reference
  (17,032 lines, 17,018 HDL reports). Simulate 8.93 s to 6.99 s (`rep.py`, CPU 9).

**VHDL body specialization** (`src/runtime/simir_static_kernel_specialize.cpp`).
- **Problem.** On mixed, one template took 16.5% of all samples: the VHDL `gf_mult`
  (540 instances). Its function computes a GF(2^8) product with nested `for` loops, index
  arithmetic and range checks, about 2,500 KIR operations per evaluation. The Verilog
  version unrolls the same structure at elaboration with `generate`.
- **What it does.** At kernel construction, for each VHDL member whose activation has a
  loop, a partial evaluator walks the body with the reference evaluator (`step_generic`)
  on the registers whose values are known:
  - calls inline (the fixed-register call stack becomes static);
  - loops with constant control unroll;
  - range checks, index arithmetic and constant subexpressions fold;
  - a strict dynamic select or insert with a known index becomes the static one;
  - branches on signal values stay. Paths merge again where their known values agree.
- **Why it is exact.**
  - The output is ordinary SimIR, appended to the member's operations; activations enter
    it, and the first run still takes the original body through the prologue.
  - The reference evaluator, deoptimization (which resumes at a SimIR operation), 'U'
    tracking and `FSIM_KERNEL_VERIFY` all treat it like any other body.
  - Known values come from the reference evaluator itself. Every effect (signal reads
    and writes, assertions and reports) is emitted unchanged and in order, after its
    operands are materialized.
  - Diagnostics map the new operations to the originals (`Member::origin`).
- **Limits.**
  - A body is kept only if it is at most 2× (+64) its reachable size and it repeats no
    read of a signal wider than 64 bits; such reads must stay single-definition so the
    compiled tier can load just the selected field.
  - Bodies with operations outside the understood set, recursion, or non-isolated
    frames are left alone.
- **Cost.** Results are cached per shared canonical operation list. Lists whose only
  instance overrides are signals, report texts or debug points share one result.
  - 4,651 members are specialized, 3,348 of them from the cache, in 91 ms.
  - Codegen is unchanged (0.71 s; KIR 37k to 57k instructions).
- **Result on `mixed_throughput`:**
  - The interpreter phase fell from 5.10 s to 3.04 s (`FSIM_PROFILE_PHASES`).
  - Simulate wall time fell from 6.99 s to **5.17 s** (`rep.py`, five runs, CPU 9).
  - Transcript and HDL reports are byte-identical, and a 5,000 ns `FSIM_KERNEL_VERIFY`
    run is clean.
  - `FSIM_STATIC_KERNEL_SPECIALIZE=0` disables it, and `_DEBUG=1` reports each member.
- **Redundant reads.** A VHDL signal does not change during an activation unless the
  member writes it. The specializer therefore drops a repeated plain read of a signal into
  a register that already holds it. This keeps unrolled loops over array signals
  single-definition, so their fields still load in place.
  - A cached recipe is reused only if the mapping from operation to signal is a bijection
    between the two instances.
  - A size cap of 3× instead of 2× specializes 18 more clocked processes but saves only
    about 0.08 s of run, against more codegen. The cap stays at 2×
    (`FSIM_STATIC_KERNEL_SPECIALIZE_FACTOR` is a diagnostic).

**Fewer helper calls from generated code.** On mixed, generated code called the reference
helpers 1.85M (`evaluate`) and 1.88M (`effect`) times, mostly through `PackedLogic4`
conversions (about 12% of run instructions).
- **Copy propagation in the specializer.** A register copy of an unknown register of the
  same kind becomes an alias: reads use the source, and the copy is emitted only before
  the source changes, or at the exit when the copy is live.
  - Liveness comes from `prune_operations` on the original body, so only live
    registers are materialized at the exit.
  - Where paths may meet, aliases are made real, and signal-holding facts match as a
    subset. Without this, paths that differed only in a deferred copy never merged: the
    GF multiplier grew 8 copies of its exit and its O2 compile cost about 0.3 s.
- **Static part selects.** A `DynamicPartSelect` with a known base is rewritten to an
  `Extract`. This applies when the selection is in range of a source register holding a
  signal's value (so the width is known), the case the reference evaluator itself takes
  through `extract_value`. Functions such as `get_slice(v, idx, w)` called on wide signals
  now read fields straight from the slot.
- **Indexed VHDL signal stores** (`store_vhdl` sub 1) append to the deferred-write queue
  in generated code. An unknown or out-of-range index still takes the reference path,
  which reports the error. `imm_a` carries the target width.
- **`load_field9` decodes X, Z and 'U' inline** (`kernel_word::logic9_uword`; 'U' only
  into a tracked register). The coerced variant is total. W, L, H and '-' still take
  the reference path.
- **Result.** Helper calls fell to 334k `evaluate` and 595k `effect`. KIR fell from
  57k to 50k instructions.

**Three codegen tiers.** After these changes the one hot template, the specialized GF
multiplier, cost more to compile at O2 than it saved: 540 members that each run rarely.
Templates now have three tiers:
- **cold:** FastISel at O0;
- **warm:** `sroa,early-cse,simplifycfg` with SelectionDAG at O0, for heavy member
  templates;
- **hot:** O2, for heavy partition templates only. Partitions rerun whole on every input
  change.

| Hot backend for every heavy template | Mixed simulate | Verilog simulate |
|---|---:|---:|
| O2 | 4.96 s | 5.04 s |
| O0 SelectionDAG | 4.67 s | 5.31 s |
| Split by tier (adopted) | 4.72 s | 5.02 s |

**Current** (fresh workspaces, `kernel_parity.py`, both transcripts identical):
- mixed simulate 4.58 s;
- Verilog simulate 4.80 s.

**Runtime artifact string table** (runtime state schema 73 to 74).
- **Composition.** On Verilog, the 69 MB `runtime.bin` is mostly per-instance operation
  overrides: 40 MB across 85,547 process rows.
  - 26.6 MB of that is 175,918 `DebugPoint` overrides, each carrying its source path as a
    full string. Shared templates span different generated statements, so their debug
    points differ per instance.
- **Change.** Runtime state now writes each distinct `InternedString` once; later
  occurrences are an index. The decoder rebuilds the table, so repeated strings are no
  longer parsed or interned again.
- **Effect.**
  - `runtime.bin`: Verilog 69.4 MB to 48.3 MB; mixed 16.0 MB.
  - Simulate: −0.33G instructions, but cycles are within noise. Decode cost is dominated
    by object construction, not bytes.
- **Tests updated.** Three tests pin the runtime schema at 74:
  `application_test_artifact_phases`, `schema_identity_test` and
  `runtime_direct_artifact_rows_test`. The wire-format test helper
  (`runtime_direct_artifact_rows_test_support.hpp`) enables the table like the real
  codec.
- **Measured and not kept:**
  - Skipping the load-time validator populate saves about 0.96G instructions but no
    measurable wall time, and it weakens artifact validation.
  - glibc malloc tunables (`top_pad`, `trim`/`mmap` thresholds, `tcache`) give at most
    about 0.1 s on simulate and nothing on elaboration.

**Run-loop trims on mixed** (same transcript after each):
- **Unwritten inputs** (`StaticKernelRuntimeSpec::unwritten_inputs`). The mixed fixture's
  408 kernel inputs are constant port actuals that no process writes. They made every
  VHDL round yield to the host.
  - The per-round host boundary now counts only inputs some process writes, plus outputs.
  - Without one, the kernel yields every 256 rounds, so the host's delta limit still
    stops a design that never settles.
  - Unwritten inputs are scanned once per activation instead of after every round.
  - Activations: 356k to 134k. Simulate: 5.17 s to 4.89 s.
- **First run.** A VHDL member's first run executes the prologue on the reference
  evaluator up to the original body start, syncs registers, and continues in compiled
  code. Before, it ran the whole unspecialized body generically. Simulate 4.89 s to
  4.82 s.
- **Commits.** Single-word slot stores use a masked store instead of `copy_bits`, and the
  round's before-images are copied with `memcpy`.
- `vhdl_unowned` and the planner fallback are described above. `rs_thru_tb` of `rs-vhdl`
  (raw `$urandom` testbench) now runs as a mixed kernel: 8.3 s against 21.8 s on the
  reference engine.

**Validation of the frozen candidate** (`.local-artifacts/v4cand-mixspec-10070609`):
- **Vivado preflight:** all 10 cases pass stimulus parity
  (`.local-artifacts/simulation-performance/mixspec-preflight-10070609`).
- **Kernel tests:** the three `static-kernel*` tests pass. A 5,000 ns `FSIM_KERNEL_VERIFY`
  run on mixed is clean.
- **Verilog:** `original_throughput` transcript identical. Elaborate 3.67 s, simulate
  4.94 s (`rep.py`, CPU 9).

### 2026-10-07: paired measurement after the behavioral tier

Paired run, 7 pairs, CPU 9, against HEAD e8ecb67e, with the candidate frozen as
`v4cand-beh-*`. Evidence: `.local-artifacts/simulation-performance/v4-behavioral-pair-10070444`.

| Case | Control | Candidate | Compile | Elaborate | Simulate |
|---|---:|---:|---:|---:|---:|
| `original_throughput` | 34.66 s | **9.72 s** | 0.65 | 3.81 | 5.26 |
| `mixed_throughput` | 27.22 s | **13.47 s** | 1.24 | 3.26 | 8.93 |

- The Vivado preflight passed. The absolute verdict and the anti-slowdown guard pass.
- The machine was slower in this run: the control measured 27.22 s for mixed, against
  25.25 s at Phase 2.
- **Phase 1 status:**
  - total ≤10 s: met for Verilog (9.72 s);
  - simulation ≤3 s: not met (5.26 s).
  - Startup is now the larger part of simulation: about 3.3 s, against a 2.2 s run.

### 2026-10-07: behavioral tier on by default, shared templates, region-graph stubs

- **Behavioral tier on by default.** With `FSIM_STATIC_KERNEL=1`, behavioral members are
  admitted unless `FSIM_STATIC_KERNEL_BEHAVIORAL=0`.
- **Vivado preflight** (`perf_campaign.py --preflight-only --prepare-full`, kernel and
  behavioral tier on): all 10 cases pass stimulus parity. That is both throughput and
  codec cases (Verilog and mixed) plus the six codex cases.
  Evidence: `.local-artifacts/simulation-performance/behavioral-preflight-10070415c`.
- **Region-graph stubs.** The interpreter's runtime region snapshot gives dormant kernel
  members a one-operation stub (`WaitForever`, matching id and domain) instead of
  materializing their programs. Pre-run time fell from 0.46 s to 0.27 s. Graph consumers
  only lose fast paths for host signals that kernel members write.
- **Instance constants as bindings.** Units with the same shape (the template key
  without `KOp::constant` immediates; SystemVerilog only) share one template. The
  constants that differ between them are loaded from per-unit bindings (`sub` 1, aval
  and bval each as two 32-bit bindings).
  - Verilog: 401 to 307 templates, 91.6k to 51.7k instructions, codegen 1.11 s to
    0.69 s.
  - The 32 syndrome-cell templates still differ, by `load_field` bit offsets.
- **Field offsets as bindings.** Within a shape group, a `load_field` whose bit offset
  differs between units takes the offset from a per-unit binding (`sub` 1, `y`). The
  native code computes word and shift and selects the high word only when the field
  crosses a word inside the plane.
  - Verilog: 307 to 230 templates, 51.7k to 23.0k instructions, codegen 0.60 s.
  - The run phase fell from 3.65 s to 2.21 s; the shared code is far smaller.
- **Spec move.** `create_interpreter` moves the plan's specification into the kernel
  instead of copying it (85k members).
- **Phase breakdown of Verilog simulate (about 5.5 s):**

  | Step | Time |
  |---|---:|
  | Artifact load (runtime-state decode 0.89 s) | 1.18 s |
  | Kernel plan | 0.22 s |
  | Kernel codegen | 0.58 s |
  | Interpreter population and kernel construction | ~0.96 s |
  | Interpreter start | 0.34 s |
  | Run | 2.21 s |

  Simulation ≤3 s now depends on startup (plan item 2, the flat kernel image).
- **Simulate wall time** (`rep.py`, CPU 9, three runs each, two rounds):

  | Case | Before | Now |
  |---|---:|---:|
  | Verilog | 7.0 s (behavioral, before these changes) | 5.64 s and 5.81 s |
  | Mixed | ≈9.0 s | 8.51 s and 8.55 s |

  - Estimated Verilog total: 0.59 + 3.45 + 5.7 ≈ 9.75 s, which would meet the Phase 1
    total (≤10 s). Simulation (≤3 s) is not met.
  - In mixed, the SystemVerilog testbench stays on the host because the kernel runs in
    VHDL mode.

### 2026-10-07: behavioral tier stage 2 (compiled threads)

**What was built.**
- Behavioral members compile their whole operation stream to KIR:
  - waits, fork, `ForkEnd`, halt and `$finish` become `KOp::suspend`;
  - output, strings and plusargs run through the generic bridge (`behavioral_step`);
  - calls use the synthetic register stack;
  - isolated nonrecursive frames compile away.
- Native code enters through a switch over `CompiledBody::resume_entries`: operation 0,
  the operation after each suspension, and fork branches. A suspension returns 3 with the
  operation index in `StaticKernelNativeFrame::reserved`.
- The synthetic call stack is saved per thread while it is suspended, because fork
  siblings share the register file.
- A deoptimization moves the whole member to the reference evaluator (registers and
  every thread's stack).
- Suspension operations are barriers for in-place reads and wide-move fusion.

**Result on Verilog.**
- The six testbench `initial` blocks (2,098 operations each) compile; all 85,547
  members compile.
- All 12 result lines match.
- Testbench templates are shared across the six instances, so the 0.63 s host JIT
  barrier is gone; kernel codegen grows by about 0.14 s.
- Simulate wall time (`rep.py`, three runs, two rounds):

  | Configuration | Median |
  |---|---:|
  | Kernel | 9.04 s, 9.33 s |
  | Kernel + behavioral | 8.08 s, 8.06 s |

**Whole design in the kernel.**
- The region graph marks every write of a process that forks as `dynamic_fork_writers`,
  which made testbench-driven signals unownable. They stayed host signals, so the DUT
  read them through `load_host` (9.1M helper calls) and the testbench wrote them
  through `store_host` (2.3M).
- When every writer of such a signal is a behavioral member, its fork children are
  kernel threads, so the planner now owns the signal.
- The Verilog fixture then has 0 boundary inputs and 0 outputs. Helper calls fell to
  `evaluate` 0.44M and `effect` 0.86M; result lines match.
- A kernel with no boundary inputs parks its host stub on `WaitForever` (it runs at
  start and then by its own timers), because `WaitSensitivity` requires a sensitivity
  list.

**Kernel fix found by the wider Vivado preflight.**
- Symptom: `codex_reference_mode0_frames1` failed with "static kernel combinational
  logic did not settle", on the committed Phase 2 kernel too.
- Cause: an `always_comb` writes, several times per run, a module-level `integer` and
  accumulators that it also reads. Every intermediate write notified readers, so the
  running member, or its own partition, re-scheduled itself after each pass.
- In SystemVerilog a process is not waiting while it runs, so its own writes never
  wake it. The kernel now matches that:
  - a partition target whose earliest reader is the running member needs no requeue,
    because later readers run in the same pass;
  - a standalone combinational member ignores schedules while it runs.
- VHDL members notify only at round commit and are unaffected.

### 2026-10-07: behavioral tier stage 1 (interpreted threads)

**What was built.**
- Behavioral members are admitted behind `FSIM_STATIC_KERNEL_BEHAVIORAL=1`. The planner
  runs a second pass with `static_kernel_behavioral_operation_supported`, and host
  sensitivity is added for waited host signals.
- They run as kernel threads (`simir_static_kernel_behavioral.cpp`):
  - waits: delays through a kernel timer queue that arms one scheduler task for the
    earliest wake; `#0` through an Inactive list; `WaitOn` and `WaitSensitivity`
    through per-slot and per-input waiters with edge filtering;
  - fork/join (all, any, none) as threads that share the member's registers;
  - display, format, string and time display through the reference formatter and the
    host output hook;
  - string constants and copies, plusargs, automatic frames (packed, string and
    container registers), and `$finish` with the reference status capture.
- `activate()` drains the whole Active region (combinational settling, triggered
  members, ready threads) before `#0` resumptions and before the NBA commit.
- Kernel outputs are now published per slot: a value that changed before the
  activation's NBA commit goes to the Active region, otherwise to the NBA region.
  Before this change, a clock generated inside the kernel reached host testbench
  processes in the NBA region, and they sampled post-edge values one cycle late.

**Checks.**
- `tests/app/static_kernel_behavioral_test.cpp`: both engines, four behavioral members,
  identical transcript.
- Verilog round-2 fixture with the behavioral tier: all six testbench `initial` blocks,
  their fork children, monitors, clock, timeout and checker run in the kernel (85,547
  members, 0 host outputs). All 12 result lines match.

**Cost while interpreted.**
- The testbench's table and stimulus generation now takes 14.7 s before time 0, and the
  run takes 7.8 s against 5.0 s.
- The host JIT barrier is gone (1.5 ms against 0.68 s).
- Stage 2, compiling behavioral templates, is required before this pays off.

### 2026-10-07: option 1 (known-value fast path) tested and rejected

The plan prefers testing a thesis cheaply, so this measured the ceiling before building
anything.
- **Ceiling experiment.** A temporary, unsound flag treated every X/Z plane loaded from a
  slot or register as zero, and the IR was built with `InstSimplifyFolder`. Together these
  fold away all 4-state logic, which is the best a guarded known-value fast path could
  reach.
- **Result on Verilog.**

  | Measure | Normal | Assume known |
  |---|---:|---:|
  | Generated-code instructions | 2.13G | 1.61G (−25%) |
  | Total instructions | 9.08G | 8.24G (−9%) |
  | Codegen time | 0.96 s | 0.67 s |
  | Run phase | 4.88 s | 4.84 s |

  (Instruction figures are `perf record -c 1000000` event totals, so compare them only as
  ratios.)
- **Why.** Generated code takes 26% of cycles and 23% of instructions (IPC about 1.5).
  The instructions removed were executing in the shadow of the dependent loads: a binding
  load, then the arena slot, then the register file. The kernel run is bound by load
  latency, not by 4-state arithmetic. Whole-run counters: IPC 1.7, 1.3G L1 data misses,
  128M branch misses.
- **`InstSimplifyFolder` on its own** (sound) was neutral in wall time and added about 1.2G
  instructions, so it was not kept.
- **Conclusion.** A known-value fast path cannot deliver the ≤3 s simulation gate; at best
  it saves about 0.3 s of codegen. Reaching ≤3 s would need less work (activity, data
  layout, fewer dependent loads), not cheaper arithmetic. As decided, work continues with
  items 2–4 of §4a.
- **Diagnostics kept:**
  - `FSIM_STATIC_KERNEL_DUMP_IR=<dir>` writes each group module's IR after the pass
    pipeline.
  - `FSIM_PROFILE_PHASES` now also reports `static_kernel_plan` and
    `create_simulation_interpreter`.

### 2026-10-06 (night): Phase 2 qualified (paired protocol)

The command is the Phase 3 one, with the frozen candidate `v4cand-phase2-10061746`.
Evidence: `.local-artifacts/simulation-performance/v4-phase2-qualification-10061753`.

| Case | Control (HEAD) median | Candidate median | Ratio |
|---|---:|---:|---:|
| `original_throughput` | 30.88 s | **12.82 s** (compile 0.59, elaborate 3.45, simulate 8.77) | 0.414 |
| `mixed_throughput` | 25.25 s | **12.76 s** (compile 1.14, elaborate 3.10, simulate 8.52) | 0.503 |

- Verilog/mixed is 1.005 (limit 1.05).
- The runner's combined absolute verdict passes, and so does its anti-slowdown guard
  (limit 13.39 s).
- Both preflights matched Vivado.
- **Phase 2 exit: met** (mixed parity, `rs-vhdl` parity, Verilog within 5% of mixed).

### 2026-10-06 (night): `rs-vhdl` parity, mixed delta boundaries, element reads

**`rs-vhdl` parity (Phase 2 criterion).**
- Method: `r37-analysis/tools/rs_vhdl_parity.py`. Each SystemVerilog testbench in
  `~/vprojects/rs-vhdl/tb` drives the VHDL RTL, compiled in `sim/run_vhdl_sim.tcl` order as
  VHDL-2008. Each testbench is simulated with and without the kernel (same seed, compiled
  engine, fresh native cache).
- Summary: `.local-artifacts/simulation-performance/rs-vhdl-parity/summary.txt`.

| Testbench | Functional transcript | PASS/FAIL | Reference sim | Kernel sim |
|---|---|---:|---:|---:|
| `rs_codec_tb` | identical | 75/0 | 39.3 s | 15.2 s |
| `rs_corrbits_tb` | identical | 9/0 | 5.8 s | 2.8 s |
| `rs_param_tb` | identical | 336/0 | 250.8 s | 83.3 s |
| `rs_parlen_tb` | identical | 8/0 | 6.0 s | 2.8 s |
| `rs_thru_tb` | identical | — | 27.2 s | 8.3 s |
| `rs_decoder_tb`, `rs_encoder_tb`, `rs_symsize_tb` | do not elaborate, on HEAD (e8ecb67e) too | | | |

- **Elaboration gaps.** These are front-end gaps, outside the engine:
  - SystemVerilog `fork` around task calls with array arguments;
  - VHDL-2008 `maximum` in a generate-scoped constant;
  - a slice assignment inside a for-generate.
- **Time-0 metavalue warning counts.** Every other line matches, but one location's
  `to_integer` metavalue warnings come out once more per decoder instance in the kernel
  (`in_ready`, `rs_decoder_top.vhd:263/265`, all at time 0). Example: rs_param_tb, 40
  instances, reference 136, kernel 176.
  - Cause: the testbench's `initial` block (`s_tlast = 0` …) and VHDL initialization
    both run in delta 0.
  - The reference runs the decoder's explicit processes, then the testbench, then the
    concurrent statements, so `in_last` first evaluates with the testbench value. The
    kernel runs all VHDL initialization together and sees X first, which costs one more
    `in_ready` evaluation while `wr_bank` is 'U'.
  - Neither IEEE 1076 nor IEEE 1800 orders VHDL initialization against SystemVerilog
    `initial` blocks, so this is an undefined race under D4. It is documented in §5.

**Mixed boundaries at their reference delta (plan §3.2).**
- `activate()` used to run every VHDL round of one activation inside a single host delta.
  Host processes therefore saw only the last value of each kernel output and could drive
  kernel inputs only after the kernel had settled.
- Now each kernel round that leaves more work publishes and yields to the host's next
  delta, so one kernel round is exactly one host delta.
- Witness: `tests/app/static_kernel_vhdl_test.cpp` gained a one-delta glitch (`pulse`)
  that the testbench counts with `always @(pulse)` and feeds back into a VHDL
  `rising_edge` counter. With the yield removed, the test fails (`pulses=2` instead of 4).
- Cost on `mixed_throughput`: about 3% more simulation instructions (151.5G to 156.3G) and
  about 0.3 s of simulation time (8.7 to 9.1 s). Kernel activations rise to 311k, but only
  21k publish anything.
  - A conditional yield would recover most of this: yield only when an output changed or
    the host has work left in the time slot. That needs a scheduler query for "other
    pending work in this time slot", which is listed in §6.
  - Packing the input scan into flat arrays did not change the instruction count, so it
    was reverted.
- Mixed result lines and HDL reports (17,018) are unchanged.

**Element reads of kernel-owned memories from host code.**
- Testbench JIT reads of a memory go through `container_read_packed_impl`. In the
  borrowable case it borrowed the whole object, and `read_container_object_value`
  rebuilt every element from its element-signal aliases on each read. Kernel memories are
  element slots, so they have such aliases. Each single-element read therefore cost a
  pass over the memory: 2.7M reads on Verilog.
- The borrowable case now reads the selected element with
  `read_container_object_element` and falls back to the borrow only if that declines.
- `read_container_object_element` gained the exposed-reference rule of
  `read_container_object_value`, so both agree.
- Verilog simulation: 85.9G to 83.7G instructions (−2.6%), transcript byte-identical.
- `fused_object_borrow_reads` still counts every borrowable read at the point where it is
  classified, as `fsim.application.wide-file-binary-read-jit` expects.

**Checks on the final binary** (the Phase 2 candidate):
- Full test suite: the same 37 failures as the HEAD control build (e8ecb67e), and nothing
  new. `fsim.deterministic-packaging` failed once under `-j10` load and passes on rerun.
- `rs-vhdl`, all five elaborating testbenches: functional transcripts identical, with the
  same time-0 warning-count race as above.
  Summary: `.local-artifacts/simulation-performance/rs-vhdl-parity/summary-final.txt`.
- Mixed: result lines match, HDL reports 17,018 with identical per-location counts.
- Frozen candidate: `.local-artifacts/v4cand-phase2-10061746`, made by
  `r37-analysis/tools/freeze_candidate.sh`.

**Where Verilog simulation time goes** (time-based samples, about 9.9 s):

| Window | Activity |
|---|---|
| 0–2.0 s | load the artifact: runtime-state decode, `from_state` region graph, `create_interpreter`, `StaticKernel` construction, `plan_static_kernel` |
| 2.0–4.0 s | LLVM code generation for 384 kernel templates |
| 4.0–5.0 s | testbench start: the memory reads fixed above, `RegionGraphProgramBuilder` |
| 5.0–9.9 s | the run; about 55% of samples are in generated kernel code |

- `--duration N` runs take 23.7 s even at 1 ps, against 10 s for the full run to
  `$finish`. The time-limit exit path does something expensive. The benchmarks end in
  `$finish`, so this is noted in §5 rather than chased.

### 2026-10-06: Phase 3 qualified (paired protocol)

Command:

```sh
FSIM_STATIC_KERNEL=1 setarch x86_64 -R python3 scripts/perf_pair_campaign.py \
  --control <HEAD e8ecb67e release build>/fsim \
  --candidate <frozen copy of the working-tree build>/fsim \
  --pairs 7 --seed 0x6d2b79f5 --cpu 9
```

Run conditions:
- Fresh native caches per leg, one core.
- The control and candidate preflight transcripts both matched Vivado.
- Evidence is in `.local-artifacts/simulation-performance/v4-phase3-qualification-10061648`.
- `setarch -R` (ASLR off) is needed because the runner's identity check compares raw
  `ldd` output, whose load addresses ASLR randomizes. With ASLR on, the preflight
  identities never match.

| Case | Control (HEAD) median | Candidate median | Ratio |
|---|---:|---:|---:|
| `original_throughput` | 32.32 s | **13.47 s** (compile 0.64, elaborate 3.55, simulate 9.27) | 0.415 |
| `mixed_throughput` | 26.25 s | **12.80 s** (compile 1.18, elaborate 3.05, simulate 8.52) | 0.488 |

- **Phase 3 exit (both cases ≤15 s median): met.**
- The runner's combined absolute verdict also requires Verilog ≤1.05× mixed, and an
  anti-slowdown guard of 13.44 s. Verilog/mixed was 1.052 and Verilog 13.47 s, so both
  missed by about 0.03 s. That is a Phase 2 criterion and remains open.

### 2026-10-06 (evening): wide moves, helper traffic, partition components

- **Wide moves.** A `ReadSignal` of a wide slot whose register only feeds an optional
  `DynamicPartSelect` and one write to a wide slot now runs as one word-level
  `KOp::wide_move`, fused at compile time in straight-line code that does not write the
  source. Nonblocking moves queue one word write per 64 bits. Generic-bridge calls on
  Verilog went from 2.65M to 0.17M, and profiled kernel activation from 4.9 s to 4.2 s.
- **Mixed helper traffic.**
  - Narrow dynamic part-selects from wide Logic9 or Logic4 slots read inline when the
    selection maps result bit i to source bit first + i.
  - The slow path for wide sources reads the field in one piece instead of bit by bit.
  - 32-bit VHDL `/`, `rem` and `mod` are inline.
  - Binary operators the generator does not inline (`**`, divide) call a pure word
    helper instead of the general evaluate path.

  Mixed evaluate calls went from 9.3M to 3.6M, and profiled activation from 7.4 s to
  6.4 s.
- **Partitions split into connected components.** A module instance's combinational
  members form one partition per weakly connected component, so a change runs only the
  cone it reaches. Verilog kernel operations went from 3.08G to 2.74G and the run phase
  dropped by about 0.4 s. `FSIM_STATIC_KERNEL_WHOLE_PARTITIONS` restores one partition
  per instance.
- **Wide host mirrors and in-place reads of written slots.**
  - Host signals wider than 64 bits that members read get multiword mirror slots, so
    narrow selections read them in place (ROM contents in mixed).
  - A slot the member itself writes may still be read in place when no write to it, no
    backward jump and no call lies between the read and its last selection. This is the
    read-before-write of a RAM process.
  - Mixed generic calls went from 1.87M to 0.53M, and profiled activation from 6.2 s to
    5.2 s.
  - HDL reports (17,018 at 11 locations) and result lines still match the reference
    engine exactly, and a 5000 ns `FSIM_KERNEL_VERIFY` replay found no mismatch.
- **Constant memo.** 87% of SystemVerilog constant evaluations repeat a (specialization,
  expression) pair because instances share specializations. Results are memoized on the
  specialization (`SpecializedHirUnit::client_cache`, detached by `replace`). Elaboration
  went from 36.9G to 33.6G instructions; the snapshot is byte-identical.
- **More elaboration cuts** (snapshot byte-identical each time):
  - word-level `known` and unsigned conversion of constants: 33.6G to 31.3G instructions;
  - overlay equivalence classes computed once per specialization replace overlay
    comparisons in the template caches: 31.3G to 30.5G;
  - the path codec sorts only the unsorted remainder of each table and merges: 30.5G
    to 29.6G.

  That is 47% below HEAD's 55.8G.
- **Elaboration.** Process canonicalization made about 25 share attempts per process.
  Remembering the representative each template last shared with cut elaboration from
  41.2G to 36.9G instructions (HEAD: 55.8G); the snapshot is byte-identical.
- **Build.** `simir_static_kernel_compiled.cpp` (4.6k lines) is split into compile,
  analysis, native-unit and execution units with a shared internal header.
- **Tried and reverted (measured on Verilog).**

  | Change | Codegen | Run | Verdict |
  |---|---|---|---|
  | Codegen level 1 for every template | +2.45 s | −1.5 s | net loss |
  | Level 1 for statically hot templates (instances × size, various thresholds) | — | — | net loss at every threshold |
  | Tiered recompilation of the templates with the most measured work | — | — | gain too small; the benefit is spread over all templates |
  | Registers of a run kept in SSA (liveness-based) instead of the register file | — | none | no gain at O0 |
  | Per-member dirty bits inside partitions (plan §3.3) | — | — | slower, see below |

  Dirty bits skipped 38% of member runs on the interpreter tier. The run still got
  slower, for two reasons:
  - member boundaries become basic blocks, which costs about 0.8 s at O0;
  - the ranged-reader shortcut "partition already queued" no longer applies, so
    `slot_changed` grew to 13.6% of the run.
- **Correctness bookkeeping.**
  - `fsim.windows-llvm-contract` fails on the committed tree: the CMake check expects
    680 while the test sources say 688.
  - `fsim.application.systemverilog-scheduling-witnesses.llvm-O0/O2` fails the same way
    with the committed HEAD build (`region_backend_runs=0`).

  Neither failure comes from this work.

### 2026-10-06 (later): path visits, shared region graph, inline memories

- **Path visits test the operation kind first.** Hierarchy-path collection, the runtime path
  codec and `freeze_hierarchy_paths` expanded every operation of every process (instance
  fields applied, operation copied) just to find the few coverage and debug operations
  that carry paths. They now test the stored kind first. Verilog elaborate went from 4.65 s
  to 4.33 s and simulate from 11.10 s to 10.49 s (medians of 3; snapshot byte-identical).
- **One region graph per loaded design.** The loader's driver inventory and
  `plan_static_kernel` built the same region graph. `ElaboratedDesignProcessAccess::
  region_graph` caches it on the immutable row table, keyed by a hash of the signal,
  memory and alias layout.
- **Inline memory access (SystemVerilog kernel).** Kernel memories are element slots or
  one packed slot. `StaticKernelContainerInfo` gives generated code their shape:
  - reads are inline loads;
  - nonblocking element writes are appended to the ordered queue as ordinary word writes
    to the element's slot, which notify readers exactly as the reference element write
    does;
  - blocking, part-select and two-state-with-X writes and VHDL memories still use the
    helpers.

  This removed 3.3M evaluate and 1.4M effect helper calls on Verilog. Kernel activation
  went from 5.8 s to 4.9 s (profiled).
- **Inline narrow stores into wide slots** (with a field-offset notify helper) removed
  another 1.1M effect calls.
- **Measured.**
  - Notifications are now spread over about 13k slots, with no dominant pattern.
  - The largest remaining kernel item on Verilog is wide (more than 64-bit) values
    through the generic bridge: 2.65M calls.
  - Host-JIT compile of the testbench (about 0.9 s CPU) is now partly on the critical
    path: the run waits up to 0.6 s at the background-compile barrier.

### 2026-10-06: Phase 3 front-end and setup cuts

All elaboration changes keep the snapshot byte-identical (`r37-analysis/tools/elab_hash.sh`
compares SHA-256 of every payload file against the baseline).

- **Generate occurrences are cached per instance template.** `collect_occurrences`
  specialized every genvar value of every instance again. Occurrences now hold shared
  specializations, and `HierarchyBuilder::collect_generate_occurrences` reuses them for
  instances whose overlay is template-equivalent (`same_systemverilog_template_overlay`)
  and whose specialization has no replacement records. Verilog elaboration went from
  5.7 s to 4.7 s.
- **Hierarchy path table.** The table kept a `std::deque<std::string>` plus an
  `unordered_map`. It now uses a chunked character arena and an open-addressing index, and
  extending a table shares the source arena instead of re-interning. Interning, lookup and
  teardown were about 14% of elaboration. Verilog elaborate went from 5.09 s to 4.65 s
  (median of 3), simulate from 11.33 s to 11.10 s.
- **No teardown at exit.** The `fsim` executable sets
  `support::enable_exit_without_teardown()`. The interpreter state and the elaborated
  project are then kept until exit instead of freed; HDL files are flushed first and
  destructors with side effects still run. Library and test callers are unaffected.
- **Kernel notification.**
  - Ranged readers are grouped by the target they would schedule, and a group whose
    target is already queued is skipped. This removed about 31M redundant schedule calls.
  - Slots without readers, edges or publication are silent, so stores to them do not
    call the runtime. Native notify calls went from 32.1M to 17.5M.
  - A dense member-to-process table keeps writer bookkeeping off the 608-byte member
    records, and single-writer slots skip it entirely.
- **Codegen pipeline.** Cold templates run only SROA before the fast instruction selector;
  hot templates keep `sroa,early-cse,simplifycfg`. Static-kernel codegen on Verilog went
  from 1.19 s to 0.87 s. The run phase did not change measurably on either design.
- **Measured but not changed.**
  - The testbench's host processes need the native tier: running them in the interpreter
    makes the Verilog run 29 s. Their LLVM compile is about 0.9 s on a fresh cache.
  - The planner rejects 18 DUT processes per design (3 per instance) only because they use
    `Call`/`Return` and callable frames, which SystemVerilog members do not support yet.
  - `simulate --duration 1ns` takes about 23 s with or without the kernel, which is
    longer than the full run. Not investigated.

### 2026-10-06: SystemVerilog NBA queue, end-to-end harness

- **NBA queue.** SystemVerilog nonblocking writes use the same ordered queue as VHDL
  assignments. Word slot writes are appended inline by generated code; memory and generic
  writes go in by index, so commit order is exact. This removed about 12M effect helper
  calls; the Verilog run phase went from about 8 s to 7.3 s.
- **Hot-template threshold.** A sweep on Verilog (`FSIM_STATIC_KERNEL_HOT_THRESHOLD`):

  | Threshold | Hot templates | Codegen | Run |
  |---:|---:|---:|---:|
  | 32K | 1 | 1.3 s | 7.3–8.2 s |
  | 8K | 21 | 3.3 s | 6.7 s |
  | 2K | 73 | 8.6 s | 6.0 s |

  The optimizing backend costs more than it saves on fresh caches, so the threshold stays
  at 32K.
- **Harness.** `r37-analysis/tools/e2e.py CASE DIR [--env K=V]` times compile, elaborate
  and simulate in a fresh workspace on CPU 9 and checks sorted Vivado parity.
- **Verilog elaboration profile (8.2 s).** In-place lowering of processes about 18%;
  `collect_occurrences` 10% (it copies a `SpecializedHirUnit` per genvar value per
  instance); constant evaluation about 6%; `HierarchyBuilder::finish` about 15%;
  runtime-state serialization about 13%; publish about 9%.

### 2026-10-06: kernel cost reductions (Phase 2)

- **Host mirrors.** Narrow host signals that members read are mirrored into arena slots and
  refreshed by the input scan, so compiled reads are plain loads. A host write by a member
  requests a re-run only for true sensitivity inputs.
- **Revision-based input scan.** Inputs are compared only when the host's
  `signal_value_revisions` entry changed. `FSIM_KERNEL_CHECK_INPUTS=1` checks that no
  change happens without a revision bump; it found none on the tests or the mixed window.
- **U-aware conditional select and in-place memory reads.** Memories read in place when
  only deferred assignments write them (VHDL).
- **Hot templates.** Templates whose instances × instructions is at least 32K use a second
  LLJIT with the optimizing backend; the light IR pipeline stays.
  - For mixed this is one template, `gf_mult`, which was about 26% of run time.
  - The optimizing backend gives the gain; the IR optimizer alone does not.
  - Kernel time in the 19 µs mixed window went from 2.7 s to 1.9 s; codegen stayed at
    about 0.7 s.
- **Diagnostics.**
  - `FSIM_STATIC_KERNEL_PERF_MAP=1` writes a perf map for the templates and lists template
    → example member.
  - `FSIM_KERNEL_COMPILE_ONLY` / `_SKIP` restrict compilation by member name.
  - `FSIM_KERNEL_NO_MIRRORS` disables host mirrors.

### 2026-10-06: VHDL in the kernel (Phase 2)

1. **Planner.**
   - VHDL processes become members; the general single-wait shape has its first run from
     op 0 and resumes after the wait.
   - New op support:
     - zero-delay inertial `WriteProjected*` and generic-domain `WriteUpdate*`;
     - shared-variable blocking writes;
     - calls with fixed or dynamic stacks;
     - isolated automatic frames;
     - integer ops and checks;
     - assertions.
   - Ownership: Logic9 signals and resolved `std_logic` with exactly one driver per element.
     Writer ranges come from region-graph accesses.
   - A kernel runs in one language mode. In VHDL mode it is admitted only when every VHDL
     process is a member and no member reads an unowned signal that another member writes.
2. **Exact delta mode.**
   - Every assignment is deferred to the end of the round, so one round equals one VHDL
     delta.
   - Signals that changed relative to the start of the round notify once.
   - Outputs are published in the generic domain.
3. **Witness test.** `tests/app/static_kernel_vhdl_test.cpp` covers:
   - package functions with loops;
   - expression port actuals;
   - a delayed clock that samples through an adapter and through a plain signal
     (shoot-through);
   - a derived clock;
   - a shared-variable RAM;
   - weak `H`/`L` values;
   - disjoint resolved drivers;
   - X injection.

   It runs on both engines. Making VHDL writes immediate (a test mutation) makes it fail.
4. **Compiled tier for VHDL (KIR + LLVM).**
   - New instructions:
     - `load_slot9`, `load_field9`, `store_vhdl`;
     - integer ops and checks;
     - `call`/`ret` with return dispatch;
     - `assert_check`, `deopt`.
   - **Deoptimization.** A value the compiled code cannot represent hands the rest of that
     run to the reference evaluator. Registers are synchronized in both directions; only
     registers live at the entry must round-trip.
   - **'U' tracking.** Shadow masks propagate through moves, inserts, VHDL `and`/`or`/`xor`/
     `not`, loads and stores. Comparisons, arithmetic and branches treat 'U' as X, as the
     reference does.
   - **Width analysis.** SimIR reachability from the compiled entry and liveness remove
     dead constant loads (function-result placeholders, prologue initializers). This
     removed register-width polymorphism.
   - **Inline paths:** deferred stores, dynamic bit and part inserts, and 32-bit integer
     add, subtract and multiply.
5. **Bugs found by verification and fixed.**
   - A branch on a polymorphic register ran through the generic bridge, which drops the
     branch target.
   - A dynamic-call width rule gave register 0 a width of 32.
   - Native stores lost the 'U' mask.
   - A copy into a Logic4 register must coerce 'U' to X.
6. **Measurements (mixed, full run).**
   - Simulate phase, against the reference engine's 21.5 s:

     | Step | Simulate |
     |---|---:|
     | Generic tier only | > 170 s for 1.9k cycles |
     | Compiled | 33.7 s |
     | + 'U' tracking | 28.4 s |
     | + inline stores, no polymorphism, Logic9 field reads | 17.0 s |

   - Kernel: 17.3M member runs in 12.7 s, about 730 ns per run.

### Before 2026-10-06 (Phase 1 summary)

- Verilog static kernel with compiled and native tiers, partitions and canonical templates.
- The run phase went from 16.7 s to 8.1 s. Setup is about 2.0 s, of which codegen is about
  1.0 s.
- Portable source-path identity cache: compile time went from 7.0 s to 0.9 s.

## 4a. Phase 1 assessment (2026-10-06, after Phase 2)

Phase 1 is the plan's go/no-go gate: Verilog simulation ≤3 s and total ≤10 s, with the
rule "on a miss, stop and re-plan before investing in breadth". Current Verilog numbers
are from the Phase 2 paired run (compile 0.59, elaborate 3.45, simulate 8.77, total
12.82 s). The simulate phase measured with `FSIM_PROFILE_PHASES` on CPU 9 (9.24 s wall)
breaks down as follows.

| Step | Time | Notes |
|---|---:|---|
| Design artifact load | 1.04 s | runtime-state decode 0.79 s |
| Kernel plan | 0.14 s | |
| Kernel template codegen (LLVM O0, FastISel) | 0.88 s | 384 templates, 78k KIR instructions, 0.92M IR instructions |
| Interpreter population and kernel construction | ~0.77 s | all 85k processes still enter the host interpreter |
| Interpreter start and startup-tier JIT | ~0.58 s | includes a region graph over every process |
| Background JIT barrier | 0.63 s | the same 2,098-operation testbench process compiled 6 times (once per `rs_thru` instance) |
| Run | 5.03 s | generated kernel code 48%, kernel runtime 19%, host scheduler, runtime and testbench code 31% |

**What the run costs, and what has been tried.** The kernel executes 2.74G KIR operations
at about 1 ns each.
- Combinational partitions (about 800 operations) re-run whole when any input changes.
- Per-member dirty bits skipped 38% of member runs but made the run slower at O0.
- The O1/O2 backend saves run time but costs more in compile time than it saves.
- Keeping registers in SSA gave nothing.
- IR pipelines beyond `sroa` gave nothing or lost time (`early-cse`, `simplifycfg`; `instcombine` costs +1.3 s).
- The IR is about 25% register-file traffic, plus binding loads for every signal access
  (templates are shared across instances).

**Conclusion.** Generated code and kernel runtime alone are about 3.3 s, already above the
3 s simulation budget. Removing every startup and host cost would still miss the gate.
Reaching ≤3 s needs a change of approach, not more tuning. Candidates:

1. **A known-value (2-state) fast path with a 4-state guard.** Generate each template
   assuming known inputs, and fall back to the current 4-state code when a guard sees X/Z.
   This roughly halves the operations of 4-state logic. Estimated −0.7 to −1.2 s of run.
2. **A flat kernel image produced at elaboration.** Members, slots and KIR would be
   loaded directly, and kernel members would never enter the host interpreter. This
   removes most of artifact decode, interpreter population, kernel construction and
   start. Estimated −1.5 to −2 s.
3. **A v4 behavioral tier** for testbench processes (KIR resumable functions, compiled per
   template). This removes the 0.63 s barrier and most host run costs. Estimated −1.5 to
   −2 s.
4. **Code generation for the kernel loop itself** (plan §3.3: no host dispatch per
   partition). Estimated −0.5 s of kernel runtime.

**Owner decision (2026-10-07).** Item 1 first, because it is the cheapest test of
whether ≤3 s is reachable at all; then items 2–4. Item 1 was then measured and rejected
(see the log). For the testbench side, the owner chose to build the v4 behavioral tier
(item 3) rather than make targeted fixes to the old host JIT, which D1 freezes.

With 2 to 4 together, Verilog simulation is estimated at about 4–5 s and total at about
8–9 s. That meets the Phase 1 total (≤10 s) but not simulation ≤3 s. Item 1 would be
needed as well to approach 3 s. D6 (Verilog ≤5.6 s total) also needs elaboration (3.45 s
now) cut by more than half.

## 4b. Behavioral tier design (plan §3.5, owner decision 2026-10-07)

Goal: testbench processes run inside the kernel as compiled resumable code, so the
throughput designs need no host processes. This removes the host JIT barrier, the
host scheduler and commit paths, and array access through callbacks.

**Admission.** A SystemVerilog process that is not combinational, sequential or once
becomes a `behavioral` member when every operation is supported. The supported set is
the existing kernel set plus:
- `WaitFor`, `WaitOn`, `WaitSensitivity`, `WaitForever`;
- `Fork`/`ForkEnd`, `Call`/`Return`, `CallableFramePush`/`Pop`;
- `Display`, `FormatDisplay`, `StringDisplay`, `TimeDisplay`;
- string constants and copies, `PlusArgSelect`, `Halt`, `Stop`.

The new kind stays opt-in behind `FSIM_STATIC_KERNEL_BEHAVIORAL=1` until it reaches
parity.

**Threads.** A behavioral member owns registers, string registers and container
registers. It runs as one or more threads, each with its own pc, call stack and
callable-frame stack. Fork children are threads of the same member that share its
registers, matching the reference `inherit_fork_program` and shared-frame semantics.

**Suspension.**

| Operation | Effect |
|---|---|
| `WaitFor` | kernel timer queue (time, sequence, thread) |
| `WaitOn` | dynamic waiters on kernel slots or host inputs, with edge filters and an optional timeout |
| `WaitSensitivity` | the member's static sensitivity |
| `WaitForever` | parks the thread |
| `Halt` / `ForkEnd` | ends the thread and reports to its fork join |
| `Fork` | spawns child threads; the parent continues per its join kind |
| `Stop` | requests the host stop exactly as the reference does |

**Scheduling.** Ready threads run in the Active step together with triggered sequential
members. Blocking writes are visible at once and settle combinational partitions after
the thread suspends. Nonblocking writes use the NBA queue. `$display` goes through the
host output hook, using the same formatter as the reference (`make_formatted_output`).
After each activation the kernel arms one host timer for its earliest pending wake time.

**Execution.** Stage 1 interprets threads with `step_generic` for correctness. Stage 2
compiles behavioral templates to KIR/LLVM: a `suspend` instruction, an entry switch over
resume points (like the return-target dispatch), and `KOp::generic` for the
runtime-library operations. The six identical testbench instances then share one
template, compiled once.

**Verification.** A new test, `tests/app/static_kernel_behavioral_test.cpp`, compares
kernel and reference transcripts on both engines. The design uses delay clocks,
`repeat` and `@(edge)`, `wait(cond)`, fork/join, automatic tasks and functions, arrays,
formatted `$display` and `$finish`. After that, the round-2 fixtures must stay exact
with the behavioral tier enabled.

## 4c. Mixed-language kernel design (owner direction 2026-10-07: VHDL and Verilog in one kernel)

Today a kernel runs in one language mode. On mixed, the SystemVerilog testbench stays on
the host, which costs the host JIT barrier (0.87 s), host process execution and
boundary traffic.

**Reference interleaving** (the scheduler's slot loop):
- Pending SystemVerilog regions always run before the generic (VHDL) phases continue.
- A SystemVerilog-origin wakeup stays in the current delta.
- A SystemVerilog process woken by a VHDL update is requeued in the next delta's generic
  active phase, so it runs after that delta's VHDL processes and before its update.
- A VHDL process woken by any change runs in the next delta.

**Kernel delta k:**
1. Drain pending SystemVerilog work.
2. Run the VHDL members triggered for round k (writes deferred). The SystemVerilog
   threads and members woken by round k−1's commit become ready.
3. Drain SystemVerilog again. VHDL members woken by these writes join round k+1.
4. Commit the VHDL round. VHDL readers join round k+1; SystemVerilog readers and waiters
   are held for step 2 of delta k+1.

**Mechanics:**
- Every member carries its language.
- Slots of Logic9 signals have four planes; SystemVerilog code reads them through the
  coercing `load_slot9`.
- VHDL round writes and SystemVerilog NBAs use separate queues.
- Publication uses the writer's domain.
- The mode was opt-in (`FSIM_STATIC_KERNEL_MIXED=1`) until the mixed fixtures reached
  parity, both against Vivado and in HDL report counts. It became the default on
  2026-10-07 (`FSIM_STATIC_KERNEL_MIXED=0` disables it).

## 5. Open issues and decisions

1. **Same-time-step print order.** Testbench instances 4 and 5 finish in the same time step,
   so their `THRU` lines can come out in either order. The reference fsim engine (without
   the kernel) already prints them in the opposite order from Vivado, on both designs. IEEE
   1800 leaves process order within a region undefined, which makes this a race under D4.
   Parity is compared as a set.
2. **Report order within a delta.** In 50 of about 9.6k reports, metavalue warnings come out
   in a different order inside a single delta. VHDL leaves process order within a delta
   undefined. Counts per location match exactly.
3. **Time-0 order of VHDL initialization against SystemVerilog `initial` blocks.**
   `rs-vhdl` testbenches assign their stimulus registers in an `initial` block at time 0.
   - The reference engine happens to run some VHDL initialization before them and some
     after.
   - The kernel runs all VHDL initialization in one round.
   - The functional transcript is identical. Only time-0 metavalue warning counts at one
     location differ (one per decoder instance).
   - Neither LRM orders the two, so this is a race under D4.
4. **`rs-vhdl` testbenches that do not elaborate** (front end, on HEAD too):
   `rs_decoder_tb` (`fork` around task calls with array arguments), `rs_encoder_tb` (VHDL
   `maximum` in a generate-scoped constant), `rs_symsize_tb` (slice assignment in a
   for-generate).
5. **Time-limited runs are slow.** `simulate --duration` takes about 24 s on Verilog even
   for 1 ps (the full run to `$finish` takes 10 s). The cause is in the time-limit exit
   path. It does not affect the benchmarks.

## 6. Next steps (in order)

**Current exit criteria (2026-10-08, plan §9 D6).**
- The geometric mean of the per-case e2e speedups must be at least 3×.
- In every case, the simulate phase must be at least 3× faster than `xsim -R`.

Simulate phase with `--aot` (2026-10-08, after `201fb59f`):

| Case | Simulate | Target | Load | Kernel setup | Run (incl. time 0) |
|---|---:|---:|---:|---:|---:|
| mixed_throughput | 2.15 s | 2.10 s | 0.11 | 0.28 | 1.83 |
| mixed_codec | 3.2 s | 2.25 s | 0.42 | 0.58 | 2.12 |
| original_codec | 3.6 s | 2.58 s | 1.0 | 0.6 | 1.9 |
| original_throughput | 2.37 s | 2.62 s | — | — | — |

Plan of record:
1. **Persist the kernel plan.** AOT stores the `StaticKernelRuntimeSpec`, so simulate
   skips planning and, when it is present, the region-graph rebuild at load. Gain: about
   0.3 s on original_codec and 0.13 s on mixed_codec.
2. **Template-level member compile.** KIR is compiled once per shared body and
   substituted per instance, as specialization recipes already are. Gain: 0.1–0.2 s per
   case.
3. **Host population** of kernel members, which never run on the host. Gain: up to
   0.15 s on original_codec.
4. **Lazy design-IR decode** and the load validations. Gain: about 0.15 s on
   original_codec.
5. **Process-table decode and path restore** at template level. Gain: about 0.2 s on
   original_codec.
6. **mixed_codec's run loop** (2.1 s): commit and scheduling, and generic wide
   operations.
   - An optimizing backend for the many-instance templates would cut it by about 0.5 s,
     but costs about 11 s of AOT codegen. It is off by default
     (`FSIM_STATIC_KERNEL_OPT_MAX_SIZE`).

The D6 throughput criterion is met on both throughput cases (§2). Next:
1. Assemble the wider corpus (plan Phase 0) and measure D6's first clause on it.
2. D6's second clause is deferred to Phase 6 (§4, Verilator reference).
3. Qualify the Windows mimalloc path (redirect DLL) on a Windows host.
4. Widen the mixed margin (3.1–3.3× xsim):
   - VHDL instance elaboration;
   - the workspace selection's second object load;
   - the kernel's per-write commit cost.

The older notes below describe the state before the D6 work.

Measured state (2026-10-07, `rep.py`, CPU 9, Verilog, before the D6 work):

| Item | Time |
|---|---:|
| Artifact load (decode 0.35 s: process table 70 ms, path restore 75 ms, region graph 120 ms) | 0.53 s |
| `plan_static_kernel` | 0.06 s |
| Interpreter population (85k host processes) | 0.09 s |
| Kernel member setup (op expansion 74 ms) | 0.12 s |
| KIR compile | 0.10 s |
| Partitions | 0.05 s |
| Codegen (cold 205 ms, hot 115 ms) and canonicalization | 0.40 s |
| Interpreter start | 0.05 s |
| Kernel run | 1.35 s |

1. **Elaboration** (2.85 s each case) is now the largest phase.
   - It is roughly a third of each total, and the plan budgets ≤1.0 s.
   - Known items: generate-loop lowering of 35k concurrent statements (no template reuse
     across genvar overlays), runtime-state encoding, the region graph and driver
     inventory, and hierarchy paths.
2. **Mixed simulation**: codegen of 663 VHDL-heavy templates (about 0.55 s, all cold) and
   the VHDL delta run. Local registers do not apply to VHDL templates yet: deoptimization
   resumes from the register file. Flushing locals before each deopt exit would let them.
3. **Per-instance work** at load and setup: process-table decode, path restore,
   population, member op expansion, KIR compile per member. Template-level processing
   (one pass per body, instances as binding rows; plan §3.7) removes most of it.
4. **Runtime-state format**: each instance's debug scopes and signal operands are
   materialized as full operation overrides (about 390k). A compact encoding of the
   in-memory overrides would cut decode and encode time.
5. **Kernel run**: notification and scheduling are about 35% of the run, generated code
   about 60%.

## Wave AC: assertion evaluators compile natively

- **`Member::assertion` no longer excludes a member from compilation** (IEEE 1800-2023 4.4.2, 16.14). An assertion evaluator or region member compiles like any behavioral member.
  - `SvaOperation` (the monitor's state machine, 16.14) and a sampled `ReadSignal` ($past, $rose, $fell, $stable, $changed and the clocked or gated history reads, 16.5.1, 16.9.3) are `KOp::generic` effect calls of their kind; `operation_registers_of` names the registers the monitor reads (guards, start, disabled, bounds) and writes (its 32 bit result). A sampled read's result is one bit for the edge and stability forms and the signal's width otherwise (`sampled_read_width`), and a sampled read never fuses into an in-place field read.
  - `WaitRegion` is a suspension (`behavioral_suspension`).
  - A region member's nonblocking updates compile like any member's: its signals are host signals, so the stores are `store_host` effects through `write_host`, which stages them from the region (10.4.2).
  - The attempt-start report (`Display::inert`) is a `KOp::generic` with `aux` 2: the bytecode tier and generated code test `Impl::assertion_starts_bound` (the frame's `assertion_starts`, set at each activation) and skip the call while it is clear, so binding works at any point in the run and an unbound run pays one test.


## Wave AD: #186 stage 1 - shared attempt storage and sampled rings (design note for stage 2)

Stage 1 was built and gated with stage 2 on `ae4` (2026-11-08; the six-suite table is in the gate entry in §4). Nothing in stage 1 changes the kernel image or a `KernelAccessPlan` identity.

### What stage 1 changed

- **`sva::AttemptStorage`** (`include/fsim/runtime/sva_storage.hpp`, `src/runtime/sva_storage.cpp`) holds the attempt state of one directive as one block of `std::int64_t` words. `sva::Monitor` has no other state than the compiled plan (derived) and this block, plus its plan text and bounds (to rebuild the plan on restore). The interpreter and the compiled kernel both reach it through `Impl::run_sva`; stage 2 reaches it by offset.
- **Position independence.** Every region is named by an offset in the header, never by a pointer, so the block is saved as it is (`Monitor::run_state_io`: plan text, bounds, words), and growing it moves nothing but the base pointer. `AttemptStorage::relayout` is the only function that allocates; `AttemptStorage::adopt` validates a saved block (magic, total size, every region inside the block, ring capacities powers of two, every record inside the used heap).
- **Sampled rings** replace `Impl::sampled_histories` (`SampledRing` in `src/runtime/simir_internal.hpp`, `simir_sampled_values.cpp`): one ring per distinct `SampledHistoryKey` inside `Impl::sampled_ring_words`, allocated once by `build_sampled_history_clock_index` (the deepest history of each key, every scheduling domain), with the key to start map `sampled_ring_offsets`. `run_sampled_read` keeps its sampling rules unchanged (the `signal_events` test, the scheduling stamp, the Preponed `sampled_values`); only the history container changed. A read the scan did not reach (a late process) allocates a ring at the end of the block; kernel members never do, because the scan covers every program.
- **Step events** (IEEE 1800-2023 39.4.2, 39.5.2): the monitor produces `StepRecord`s only for an attempt whose row has `attempt_stepping`; `Interpreter::set_sva_step` / `set_sva_step_hook`, `Simulation::set_assertion_step` / `set_assertion_step_hook` and the VPI host carry them to `cbAssertionStepSuccess` / `cbAssertionStepFailure` (`fsim.foreign.vpi-assertions-steps`).
- **Save and restart**: `sva_monitors` and `sampled_ring_*` are saved (`host.run`, `host.signals`); `FSIM-SAVE-0012` is retired.

### Block layout (word index; `W` is `std::int64_t`; all offsets are word offsets from the block base)

Header (`layout::Header`, 40 words, the rest zero):

| Word | Name | Meaning |
|---:|---|---|
| 0 | `h_magic` | `0x5356'4131'0001` ("SVA1", layout 1); any layout change changes it |
| 1 | `h_tick` | tick count of the leading clock, -1 before the first |
| 2 | `h_last_start` | start time of the attempt of the outcome taken last |
| 3 | `h_flags` | bit 0 cover sequence (`every_match`), bit 1 multiclocked |
| 4 | `h_steps_active` | attempts with stepping plus pending step requests; step records are produced only while it is nonzero |
| 5 | `h_next_serial` | serial of the next attempt |
| 6 | `h_time` | time step of the last tick |
| 7, 8 | `h_clocks_count`, `h_clocks_off` | clocks of a multiclocked plan (0 otherwise); region of `3 * count` words: tick count of each clock, then the time step of each clock's last tick, then 1 for each clock that ticked in the evaluation in progress |
| 9, 10, 11 | `h_attempts_off`, `_count`, `_cap` | attempt table, stride 5 |
| 12 .. 15 | `h_outcomes_off`, `_head`, `_count`, `_cap` | outcome ring, stride 4 |
| 16 .. 19 | `h_started_off`, `_head`, `_count`, `_cap` | start-time ring, stride 1 |
| 20 .. 23 | `h_events_off`, `_head`, `_count`, `_cap` | step-event ring, stride 8 |
| 24, 25, 26 | `h_requests_off`, `_count`, `_cap` | pending step requests, stride 2 |
| 27, 28 | `h_heap_off`, `h_heap_used` | current record heap |
| 29, 30 | `h_heap_alt_off`, `h_heap_alt_used` | alternate record heap |
| 31 | `h_heap_cap` | words in each heap |
| 32 | `h_total_words` | words in the block |
| 33, 34 | `h_last_fail_line`, `h_last_fail_column` | fail position of the outcome taken last (stage 2, layout 2) |
| 35 | `h_pop_serial` | serial of the last outcome pop (stage 2, layout 2) |

Rows (all `W`): an attempt is `{started, blob, length, serial, flags}` (`blob` is a word offset inside the current heap, bit 0 of `flags` is stepping); an outcome is `{outcome, started, fail_line, fail_column}` (stride 4) with `outcome` the `sva::Outcome` value (1 success, 2 failure, 3 vacuous, 4 disabled); a start time is `{started}`; a step event is `{failure, attempt_start, time, state_from, state_to, guard, sequence, tick, guard_line, guard_column}` (stride 10, layout 2); a request is `{start, mode}`. Region order after the header: clocks, attempts, outcomes, started, events, requests, heap, alternate heap. Ring capacities are powers of two (or 0), so a push is `slot = (head + count) & (cap - 1)`, a pop `head = (head + 1) & (cap - 1)`.

### The attempt record (one per running attempt, in the heap)

The encoder is `Instance::encode`, `Matcher::encode` and `encode_thread` in `src/runtime/sva_engine.cpp`; the decoder reads the same order. A record is a preorder tree of instances:

- `instance = {node, start, flags, chosen, consequents, n_operands, n_started, n_until, [matcher], operands.., started.., until..}`; `flags` bits 0-1 verdict (0 pending, 1 holds, 2 fails), 2 vacuous, 3 matched_once, 4 antecedent_done, 5 satisfied, 6 until_stopped, 7 has matcher, 8 has chosen; an operand is `{position, instance}`, an until entry is `{left instance, right instance}`.
- `matcher = {next_join, next_group, n_threads, thread.., n_joins, {id, kind, thread, n_ends0, ends0.., n_ends1, ends1..}..}`.
- `thread = {pc, clock, flags(1 switching, 2 switch_inclusive), switch_time, due_lo, due_hi, n_counters, counters.., n_throughout, {guard, from}.., n_groups, groups.., n_joinrefs, {join, side}..}`.

Counts are always followed by exactly that many elements, so a decoder (and generated code) skips a subtree by counting.

### How a per-plan specialised tick advances the attempts (stage 2)

The plan is known when the member is compiled (`SvaOperation::plan` is a literal), so stage 2 emits one function per plan, `sva_tick_<k>(block, guards, start, disabled, time)`, with the plan's properties and sequences unrolled:

1. Header: `tick = ++block[1]` (single clock). A multiclocked plan first loads each clock's tick guard from `guards`, compares `time` with its time word, and increments its tick word, as `Monitor::tick` does; no clock ticked and not disabled returns.
2. A new attempt (`start && leading`) pushes `time` onto the start ring.
3. `disabled`: push `{4, started}` onto the outcome ring for every row, plus one for the new attempt; set `attempts_count = 0`; `heap_used = 0`.
4. Otherwise one pass over the table: the code reads row `i`, interprets its record in place, and writes the survivor's new record at `heap_alt_off + alt_used` (`alt_used` is `block[30]`), then the row at `kept++`; `kept` never passes `i`, so the table compacts in place. After the pass: `attempts_count = kept`; swap words 27/29; `heap_used = alt_used`; `alt_used = 0`.
5. Per sequence thread (the specialisation): the sequence program is fixed, so each `check` is a straight-line block: test `[due_lo, due_hi]` against the tick, copy a waiting thread when the window stays open, test guard bit `a` of the `guards` register word, then advance `pc`/`due`. Thread merging is a linear scan of the new thread list comparing the key words (`pc .. joins`, as `Thread::key`); joins and `first_match` groups are record words addressed by the same scheme.
6. A decided attempt pushes `{1|2|3, started}` onto the outcome ring and writes no record.
7. Step events: when `block[4] != 0` and the row has `attempt_stepping`, each `check` pushes `{failure, attempt_start, time, from, to, guard, sequence, tick}` onto the event ring. The `from` and `to` ids are `CompiledPlan::state_id` (0 origin, 1 accepting, `2 + base + pc` otherwise, delay and counter ops skipped), which stage 2 computes at compile time. With stepping off the test is the single load of `block[4]`.

### Which operations are inline, and the one helper

Every read, write, compare and pointer step above is inline code on `block[...]`. Only growth calls a helper: `fsim_sva_grow(block_slot, region)`, which runs `AttemptStorage::relayout` for region 0 attempts, 1 outcomes, 2 started, 3 events, 4 requests, 5 heap (called when a push finds `count == cap`, or the heap append finds `alt_used + n > cap`), then stores the new base pointer in the member's `block_slot`. A pass must reload its table, ring and heap bases from `block_slot` after any call.

### KOp forms (stage 2) and how they map

- `KOp::sva_tick` (`x` the member's assertion slot, `aux` the plan index, `y` the register base): the specialised tick above. It replaces the `KOp::generic` that runs `SvaOperation{tick}`; the result register is `outcomes_count`. The attempt-start report stays `KOp::generic` `aux` 2 (only a bound run pays), and the step hook is a host callback reached only when `block[22] != 0` after the tick (one load).
- `KOp::sva_outcome` (same slot): inline ring pop: `if (block[14] == 0) result = 0; else {row = block[12] + 2 * block[13]; result = block[row]; block[2] = block[row + 1]; head/count updated}`. `Impl::sva_outcome_starts` (a host map written per outcome) is replaced by reading `h_last_start` through `Interpreter::sva_outcome_start`, with a serial stamp to order the monitors of one process.
- `KOp::sampled_load` (`x` the ring's start in `sampled_ring_words`, `aux` the `SignalReadKind`, `d` destination): `cap = ring[0]`, `first = ring[1]`, `count = ring[2]`, `value(i)` is the words at `ring + 12 + ((first + i) % cap) * ring[3]`. `$sampled` is `value(count-1)`; `$past(n)` is `value(count - 1 - n)` (minus the current-slot sample, see 16.9.3); `$rose` and `$fell` compare bit 0 of `value(count-1)` and `value(count-2)`; `$stable` and `$changed` compare the two values word by word. An empty ring reads the default (`sampled_defaults`, a literal of the shape).
- The append of a sample is a store to `ring[...]` plus the slot words 6 to 10. For the SystemVerilog domain it is already done at clock publication by `capture_sampled_history_clock`; the first task of stage 2 is to prove the read-time append of `run_sampled_read` redundant for a SystemVerilog member (unverified here: it needs the same-slot test to hold whenever the read-time `sample` is true), and if it is not, compile the same test over the kernel's own event stamps. Until then a kernel member's sampled read stays a host call.

### Kernel image and schema bumps for stage 2

The kernel image magic changes with `KOp::sva_tick`, `KOp::sva_outcome`, `KOp::sampled_load`; `KernelAccessPlan` gains a flag (assertion blocks live in the plan) and the frame gains the `block_slot` array. The layout constants above are a persisted format: changing one means changing `layout::magic` and the run-state `host_version`.


## Wave AE: #186 stage 2 - the SVA operations of the compiled kernel

Written by worker ae6; built and gated on `ae4` (2026-11-08; the six-suite table is in the gate entry in §4).

- **Three kernel operations** (`KOp::sva_tick`, `KOp::sva_outcome`, `KOp::sva_sampled_load`; `src/runtime/simir_static_kernel_ir.hpp`) replace the `KOp::generic` calls of `SvaOperation` and of the sampled `ReadSignal`s in an assertion member. The profile of `tests/fixtures/vhdl/inline_ops/assertion_members.sv` must show no `reason=generic:SvaOperation`, no `reason=generic:ReadSignal` and no `tier:not_compiled:assertion` (`fsim.application.inline-ops-assertion-members` forbids them); only the directive's outcome reports (`Display`, a library operation) keep a helper.
  - `sva_outcome` is the inline ring pop on the monitor's block, on the bytecode tier (`execute_sva_outcome`) and in generated code (`static_kernel_codegen.cpp`): `count == 0` gives 0, else the row at `h_outcomes_off + 4 * head`, whose start and fail position go to `h_last_start`, `h_last_fail_line` and `h_last_fail_column`, with `h_pop_serial := ++Impl::sva_pop_serial`. `Impl::sva_outcome_starts` and `sva_outcome_fails` are gone: `Interpreter::sva_outcome_start`/`sva_outcome_fail` read the block of the process's monitor with the greatest pop serial. The interpreter's `Monitor::next_outcome(serial)` does the same pop.
  - `sva_sampled_load` loads a Logic4 signal of at most 64 bits: `$sampled` (aux bit 0) from `Impl::sampled_value_words`, a flat copy of `sampled_values` written at each time slot's start (`store_sampled_value_words`) and rebuilt after a restore; the clocked forms (`$rose`, `$fell`, `$stable`, `$changed`, `$past`, clocked `$sampled`) from the ring at the planned start (`Impl::sampled_ring_plan`, a function of the design, so the start is known before the rings exist), as `run_sampled_read` computes them. The read-time append of `run_sampled_read` is not replayed: the clock's publication (`capture_sampled_history_clock`) appends the sample first, and `$past` tests the ring's slot words (`slot_valid`, `slot_time == now`, SystemVerilog domain) for the current sample. Wide signals, Logic9 (VHDL) signals and the global-clocking future forms keep the host read (`KOp::generic`), as wide host reads do today.
  - `sva_tick` calls the kernel's own tick entry (`fsim_sk_sva_tick`, `StaticKernel::execute_sva_tick`): it reads the guards, start and disabled registers from the register file (chunked guards included), binds the monitor to its block table entry at the first tick, runs `Impl::sva_tick_core` (the `$assertoff` filter, `sva::Monitor::tick`, the attempt-start and step hooks) and writes the pending outcome count. **Not done:** the per-plan specialisation of the automaton (the unrolled `sva_tick_<k>` of the stage-1 note); the automaton still runs in `sva::Monitor::tick` on the host, reached by this one call per clock tick. See the wave report.
- **Block table.** `StaticKernelSvaTable` (`simir_static_kernel_native.hpp`, frame field `sva` at offset 120) holds the block bases (`blocks`, entry `member_base[member] + aux`, one per (member, directive site), laid out by `plan_sva_table` before the members compile), `pop_serial`, the ring and sampled word bases and the time step. A monitor publishes its base through `sva::BlockSlot` (a weak reference to the table) at every growth (`AttemptStorage::relayout`), so generated code never holds a stale base; a restored monitor is bound again at its next pop or tick (`fsim_sk_sva_bind`, `reset_sva_blocks` after the monitors load).
- **Layout 2** of the attempt block (`sva::layout::magic` 0x5356'4131'0002): header words 33-35 (above), event stride 10 (the guard's source position, for `matched_exprs`). **Plan text `sva3`** adds one source span per guard (`semantic::sva::GuardSpan`).
- **Strict stepping** (owner, 39.5.2): `Monitor::request_step` refuses a start time at or before the last tick's time step and a running attempt; `Interpreter::set_sva_step` and `Simulation::set_assertion_step` report it, `vpi_control` fails with a `vpi_chk_error` message.
- **Kernel image and schemas** (the lead serializes): the kernel image magic changes with the three `KOp`s and the frame field; the run-state schema changes with `sva_pop_serial` replacing `sva_outcome_starts`, the block layout and the step record.


## Wave AF: #186 follow-ups - the attempt automaton as generated code, and kernel reads for wide, Logic9 and global-clocking sampled values

Written by worker af6; built and gated on `agc2` (2026-11-09; the six-suite table is in the gate entry in §4).

- **A. Per-plan attempt automaton** (`SvaAutomatonEmitter`, now `src/compiler/static_kernel_sva_automaton.cpp`). `KOp::sva_tick` with `z != 0` (the plan's index plus one in `CompiledBody::sva_plans`; `imm_a` the guards and start registers, `imm_b` the disabled register and guard count, all relative to `y`) calls one generated function per directive; one internal function per sequence runs `Matcher::step`, and the tick function runs `Monitor::tick` and `Instance::step` of the supported shapes. Everything works on the attempt block through the directive's entry in the kernel's table (reloaded at every use; growth moves the block). The record words written are those of `Instance::encode` and `Matcher::encode`, so the host decodes them for `finish`, `kill_attempt`, save and restart, and a restored block continues in generated code.
  - **Covered** (`sva_native_plan`, `simir_static_kernel_compiled.cpp`): a single clocked plan with literal bounds whose root is a sequence (`assert`, `cover`, `cover sequence` with `every_match`), `not` of a sequence, or an overlapped or non-overlapped implication or followed-by (`|->`, `|=>`, `#-#`, `#=#`) of a sequence and a sequence or vacuous consequent, over sequences of check, delay, fork, jump and repetition counter (`counter_set`, `counter_branch`, `counter_increment`) and match, with any number of counters and steps. Outcomes, vacuity, `disable iff`, the attempt-start reports (the started ring is filled only while `frame.assertion_starts` is set; `fsim_sk_sva_post` runs the hooks), step events and the strict step rule (39.5.2: requests are expired and erased in generated code), `$assertoff` (`fsim_sk_sva_filter`), and the guards of a wide register (more than 64) are as the host's.
  - **Host tick, with a profile reason** (`fsim-kernel: generic <n> sva_tick_host:<reason>` under `FSIM_PROFILE_KERNEL`, and `reason=effect:sva_tick`): `plan` (a malformed plan; multiclocked plans are generated code too). These run `sva::Monitor::tick` on the same block.
  - **Layout 4** (round 3): `throughout` and `first_match` are generated code. A record's throughout entries are `{guard, from, line, column}` (the host kept `{guard, from}` and lost the condition's position after a decode); the generated matcher keeps threads in a working form (maximum entries and groups of the program, unused ones zero) and encodes the kept threads at the end of the step, after the threads of a matched `first_match` group are dropped.
- **Property trees of fixed operands** (family 1): not (of any property), and, or, implies, iff, if/else, nexttime, accept_on, reject_on and vacuous over sequences are generated code, node by node (`emit_node`/`skip_node`): an instance's record is its header, its matcher (a started sequence) and its operands (position, instance) in creation order; a decided instance is its header alone, so a parent keeps its decided operands until it resolves. Cases `t1`-`t12` of `assertion_automaton`.
- **Started-list kinds** (family 2): `always`/`s_always`, `eventually`/`s_eventually` (windows with literal, slot or `$` bounds) and `until`/`s_until`/`until_with` are generated code in `emit_node`: the started instances (`n_started`) and until pairs (`n_until`, flag 64) are counted loops over child records, with the host's early exits (an operand that resolves the property stops the stepping of the rest, `until`'s judged-pair return skips the front pruning, which shifts the output record). Cases `u1`-`u12` of `assertion_automaton`.
- **Any consequent** (family 3): `|->`, `|=>`, `#-#` and `#=#` with a consequent of any supported property, at the root or nested in a tree, are generated code in `emit_node` (antecedent matcher, counted started consequents, `antecedent_done`/`satisfied` flags and the consequent count in the header). Cases `v1`-`v9` of `assertion_automaton`.
- **Multiclocked plans** (round 9): a sequence plan with several clocks is generated code. The tick function runs `Monitor::tick`'s prologue: each clock's tick guard (a clock ticks at most once in a time step) updates its tick count, last-tick time and `ticked` word (the third word of each clock, so the clock region is `3 * count` words), a tick with no clock ticking and no `disable iff` ends the evaluation, and the property counts ticks of the leading clock and starts attempts only on them. The matcher classifies each seeded thread as `Matcher::step` does (a thread on a clock that did not tick, or one still switching, is kept at once and does not run), and a running thread reads its own clock's tick count as `now` (a slot reloaded at every program counter). The `clock` op sets the thread's clock and either continues in the time step (`##0` with the target clock already ticked) or keeps the thread switching with the evaluation's time. Case `assertion_multiclock` (an independent model of 16.13.1, six plans over four clocks). Only a malformed plan keeps the host tick.
- **Joins** (round 8): `and`, `intersect` and `within` sequences are generated code. A thread carries its join references `{join, side}` (working form sized by the deepest join nesting of the sequence, found by a data-flow over its program; the same for throughout entries and first_match groups; no count caps remain); the matcher record's join table (id, kind, continuation thread, the two sides' end ticks in ascending order) is decoded into the scratch log at the start of a step (tags 4 join, 5 end tick) and pruned by `collect_joins` (live sides, productive joins, threads of pruned joins) before the kept threads and surviving joins are encoded.
- **Layout 5** (round 7): the block carries the plan's per-instance bounds (`h_bounds_off`: a region of count then values, filled by `Monitor::build`); generated code reads a slot bound from it, so instances with different delay or repetition parameters share one plan text and stay in generated code. Test `fsim.application.inline-ops-assertion-bounds`.
- **Layout 3** of the block (`sva::layout::magic` 0x5356'4131'0003): the scratch region (header words 36-38) that a sequence step works in (a log of thread entries and visited keys; empty between ticks, kept across growth by `h_scratch_used`). `fsim_sk_sva_grow` is the one helper of the automaton (`reason=capacity:sva_tick`): it grows attempts (0), outcomes (1), started (2), events (3), requests (4), heap (5) or scratch (6) as the host's own pushes do (`AttemptStorage::reserve_region`). A matcher step has no thread limit (owner, 11-08): the host's 65536-thread error is removed and thread storage grows with the block. The monitor is created at the first tick by `fsim_sk_sva_ensure`.
  - **Check mode**: `FSIM_KERNEL_SVA_CHECK=1` ticks a reference `sva::Monitor` on a copy of the block after every generated tick and compares counters, attempt rows and records, and the outcome, start, step-event and request queues; a difference ends the run with the first differing word. `FSIM_KERNEL_VERIFY` replays VHDL members only and disables native units, so it cannot cover this code; the tests below set the check variable through `FSIM_KERNEL_ENV`. `FSIM_KERNEL_SVA_NATIVE=0` keeps every tick on the host.
- **Local variables** (gate BA, ba5g; IEEE 1800-2023 16.10): plans with local variables are generated code too (`sva_native_plan` accepts them; `SvaNativePlan` carries the locals' offset, size and width, the expression-target table, the join local sets and the memo stride; `SvaNativeProperty` the guard expression and the initializers; the plan codec is read back by the same build only). A thread's locals ride in its matcher record after the counters; `check_expression`, `assign` and `call` steps evaluate through the expression memo inline (a hit is a lookup by expression and locals; a miss appends a request and the tick restores its snapshot of the header, clocks, attempt rows and request rows at the free end of the heap, then returns minus the pending count, exactly as `Monitor::tick` does); join ends are `{tick, locals}` and a join continues once per distinct merged valuation, in sorted order; an instance record is its header plus the locals (flag 2048 once its initializers ran), and an implication starts one consequent per distinct match valuation. The request, local, answer and call operations of a tick (`KOp::sva_tick` sub 1-4, `z` the plan) are inline code on the memo and calls regions; the calls cursor is the block's `h_calls_taken` (header word 48, layout 7, 49 header words), so the host monitor keeps no call cursor of its own. `FSIM_KERNEL_SVA_CHECK=1` compares the memo and calls regions too, and checks each sub operation's result against the host. Tests: `inline-ops-assertion-locals` (now with `accept_on`, `reject_on` and a `$sampled` disable condition around a property with locals, `FSIM_FORBID_EFFECT=sva_tick`), `inline-ops-assertion-control-scope`, `save-restart.sva-locals`.
- **One automaton per plan** (gate BA round 3, ba5g): the attempt automaton is one function per distinct plan for the whole design (`sva_automaton_symbol`: a hash of the plan without its source positions, and of the check and verify modes), not one per tick site and template. Every site calls it with its own arguments: the instruction's position, its block entry, the register indices of the guards, start, disabled and result, and a private table of the site's source positions (`SvaAutomatonEmitter::position_words`: each guard's line and column, then each step's, then each property's), which the matchers and the memo read from `env[8..10]`. `LlvmStaticKernelCodegen::ensure_sva` compiles the missing automata once, in parallel, with the hot tier's backend, before any template links, adds them to the hot JIT and defines their addresses in the other JITs; an ahead-of-time elaboration stores each one in the cache under its symbol (`sva-automaton`), and a warm simulation loads it (`fsim-profile: static-kernel-sva-automata plans= loaded= compiled= ms=` under `FSIM_PROFILE_PHASES`). Forty directives with locals that differ only in their constants and positions share one automaton (before: eighty copies, two tick sites per body, in forty templates). v4 simulate, native against the host tick (`FSIM_KERNEL_SVA_NATIVE=0`), minimum of three, under the build lock (load 3.1 to 1.5): 40 directives with locals, 200k time units 4.09 s / 1.97 s before, 1.34 s / 1.97 s after; the same for 2M time units 34.08 s / 18.80 s before, 12.09 s / 18.80 s after; 40 directives with `$past` instead of locals 1.56 s / 1.37 s before, 1.10 s / 1.35 s after; 4 directives with locals, 2M time units 2.39 s / 2.53 s before, 1.80 s / 2.49 s after. Kernel code generation of the 40-locals case: 631 ms before, 81 ms plus 53 ms for the one automaton after. Also fixed: `emit_sva_request` left an empty unterminated block (`sva_req_work`) for request operations other than take_call, which `FSIM_STATIC_KERNEL_VERIFY=1` reported as an invalid module.
- **B. Kernel reads.**
  - Sampled values of wide signals: `$sampled` (Preponed words) and `$past`/clocked `$sampled` (history ring entry) into a chunked register are `KOp::wide_load` sub 4 and 5; `$rose`, `$fell`, `$stable`, `$changed` of a wide or Logic9 signal are `KOp::sva_sampled_load` with aux bit 1 (imm_a chunks and, from bit 32, 1 for a Logic9 ring; imm_b the default's constants in `CompiledBody::wide_constants`, laid out as a ring entry). A Logic9 ring read into a Logic4 register is coerced (21.2.1.3); into a wide register with masks it keeps all nine codes. A SystemVerilog reader sees a std_logic value through the Logic4 mapping (21.2.1.3: H is 1, L is 0, U/W/- are x) in the interpreter, the host `$sampled` read and the kernel alike (owner, Q3); the history keeps the nine codes for `$stable`/`$changed`. The host section version is 3 (attempt block layout 4).
  - `$future_gclk` is the signal's current value: a plain read. `$rising_gclk`, `$falling_gclk`, `$steady_gclk` and `$changing_gclk` still read the host (they compare the current value with the sampled one and need a slot read in `KOp::sva_sampled_load`).
- **Tests**: `fsim.application.inline-ops-assertion-automaton`, `-sampled-wide`, `-sampled-logic9`, `-sampled-gclk`, and `fsim.compliance.sv2017_packed.{interpreter,v4}` (top sv_property_kinds_checked: the host-tick kinds).


## Gate BD2 K6: one verify layer (wave 3 closes K6)

Written by worker k6w3 (2026-11-25). `FSIM_VERIFY_LOOKUP_INDEXES=1` is the one verify switch (`include/fsim/semantic/lookup_verify.hpp`: `lookup_verify_enabled`, `lookup_mismatch`, `checked_find`, `verify_index`, `verify_first_match_index`).

- **Aliases removed.** The `semantic::detail::verify_dense_record_tables`, `verify_lookup_shadow` and `lookup_shadow_mismatch` names of `model.hpp` are deleted; about 676 call sites in 61 files now call `lookup_verify_enabled` and `lookup_mismatch`.
- **Section guards.** `CompiledDesign::corrupt_lookup_section_for_testing(section)` drops every bucket of one built lookup section and looks it up again. `fsim_semantic_tests --verify-lookup-section-guard <section>` runs it on a SystemVerilog and a VHDL guard design; `fsim.semantic.verify-lookup-section-guard-<section>` (28 tests, with `fsim.semantic.verify-lookup-guard` and `-index-guard`) require the `FSIM_VERIFY_LOOKUP_INDEXES: ` abort in verify mode. Six sections are empty in both guard designs and have no test: `systemverilog_generates`, `vhdl_type_members`, `vhdl_package_members`, `systemverilog_statement_maps`, `vhdl_copy_regions`, `vhdl_edition_types`.
- **Memo check folded.** `FSIM_HIR_BODY_MEMO_VERIFY` (callable body replay against a fresh lowering) now follows the one flag. Not folded, not index checks: `FSIM_SV_CONST_PROGRAM_VERIFY` (compiled constant program against the interpreter), `FSIM_KERNEL_VERIFY`, `FSIM_KERNEL_VERIFY_BODIES`, `FSIM_KERNEL_VERIFY_INJECT`, `FSIM_STATIC_KERNEL_VERIFY` (generated kernel against the host), `FSIM_VERIFY_ARTIFACT` (artifact checksum).
- **Validation.** `FSIM_VERIFY_LOOKUP_INDEXES=1 ctest -j12`: 3054/3054 pass.

## Gate BD2: Release gate (2026-11-29)

The gate ran on a fresh CI-Release tree (`build/bd2-gate-release`: clang-22, -O3 -DNDEBUG, -Werror), with the binary frozen as `gate-m45h-frozen`. The control is fc78f879 (Release, frozen `control-fc78f879-frozen`). The tree is unchanged from checkpoint `refs/fsim-checkpoints/k4-m45c-1129` apart from F-K-V183 and the campaign guard below.

**Regressions the gate found and fixed:**
- **F-K-F143P (V8, compile).** Loading the workspace catalog recomputed the relative key of every stored source path. SV compile was +22.5% instructions; the keys are now cached per load.
- **F-K-V174P (mixed elaborate 3.65 s -> 8.41 s).** The elaboration memo refused every program with a report or assertion, so 367 interpreter runs replaced 27. The memo now keeps a run's reports and issues them again on a hit.
- **F-K-V174P2.** A shaped conversion asked whether every unshaped operand was a STRING before testing its target. It now tests the target first, saving 2.1 G instructions.
- **F-K-V183 (a correctness issue found during the gate).** The reports of constant-initializer and index-bound functions were dropped, and a scalar constant's call ran again for reads. See docs/lrm-compliance-notes.md.

**Paired campaign `gate-m45h-pair`** (7 pairs, CPU 9, `setarch -R`):

| Case | Control median | Candidate median | Paired ratio (95% CI) | Inference |
|---|---:|---:|---:|---|
| original_throughput | 5.184 s | 5.230 s | 1.009 (0.999-1.020) | inconclusive |
| mixed_throughput | 6.668 s | 6.770 s | 1.024 (1.008-1.031) | supported regression |

- The mixed residual is all in elaborate (3.55 s -> 3.70 s), from the m4x shaped numeric_std support. Callgrind shows no hotspot. The owner accepted it (Q-m45-34).
- The status is `qualified_absolute_targets`: absolute targets, anti-slowdown guard and case regression guard all pass.
- **Case regression guard (Q-m45-35).** The campaign used to qualify whatever the candidate/control ratio was, so the 1.69x run above was "qualified". `assess_campaign` now fails a case whose paired 95% CI lies wholly above 1.05 (`case_regression_failed`). Smaller supported regressions are left to the owner. Re-assessed, `gate-m45c-pair` fails and `gate-m45g-pair` qualifies.

**V8** (compile instructions, 40 vests + 40 sv-tests ch11 sources, fresh workspaces): VHDL 1.0147, SV 1.0153, no exit-status differences.

**Validation** (Release tree, `FSIM_VERIFY_LOOKUP_INDEXES=1`): ctest 3766/3766, UVM 123/123. werror-debug (Debug -Werror) builds with 0 warnings. The Windows syntax sweep (LLVM-MinGW headers, libc++, -fsyntax-only) checks 1657 TUs with 0 failures. The corpora match the recorded baselines except for known, explained changes:

| Suite | Passed / in scope (baseline) | Passed / in scope (gate) | Excluded |
|---|---:|---:|---:|
| vests | 3641 / 3642 | 3642 / 3642 | 6 |
| nvc | 1250 / 1252 | 1250 / 1252 | 230 |
| vhdl-compliance | 63 / 64 | 62 / 63 | 9 |
| ivtest | 2621 / 2621 | 2620 / 2620 | 291 |
| sv-tests | 1460 / 1460 | 1460 / 1460 | 37 |
| verilator | not run (not a BD2 gate corpus) | | |

- vests tc669 and nvc issue810 are fixed.
- nvc issue1366 fails elaboration; the owner excluded it.
- vhdl-compliance tb_018 is out of scope (`'BASE` as a type mark, 16.2.2).
- ivtest task_init_assign is out of scope (6.21 static initializer).
- nvc gensub7 and vhdl-compliance tb_099 fail as in the baselines.
- The spelling ratchets report 0 sites.


## Gate BE rounds 1-3: elaboration occurrences instead of path strings (2026-12-01)

Gate BE (Block H) replaces the elaborator's hierarchical path strings with a table of occurrences, one per elaborated scope, and moves every consumer that found a parent, a storage object or a callee by its name text onto that table. Rounds 1-3 are in this commit; round 4 (H6 removal check, the `::` spelling rework, F-BE-06 and the BD2 carry-over items F-K-V160, F-K-V31 and F-K-V28) and the Release gate follow.

**Round 1 (H1, H2).** `OccurrenceTable` gives every instance, generate block, package and root one `OccurrenceId`, keyed by parent, kind, HIR identity and indices. Storage the elaborator made per declaration is keyed by occurrence and declaration (`DeclarationStorageKey`) instead of by its path. Found and fixed: F-BE-01 (an SV generate under an unnamed `else` did not see the enclosing block's declarations), F-BE-02 (a VHDL shared variable of protected type in a loop generate was one object for every iteration, 14.5.3), F-BE-03 (container records found by reverse linear scans).

**Round 2 (H3, H3b).** Analysis records a hierarchical name as components (a name and the index expressions of each); elaboration walks the occurrence table component by component and never parses the text. Defparam chains and the VPI parameter assignments read occurrences. Found and fixed: F-BE-04, F-BE-05, F-BE-08 (an upward name by the interface's own name inside a task called through a port, 23.8: was ELAB-HIR-001, now resolves as xsim does), plus the next-gate-found rows NGF-SV-CLS, NGF-SV-SAMPLED and NGF-VHDL-SHAPE.

**Round 3 (H4, H5, F70/90, F119, 46-BE).**
- H4: virtual-interface candidates, interface ports and their array elements (25.5), modport prototypes and exported callables resolve by occurrence.
- H5: elaboration records the owning occurrence of every signal, string, container, process and SystemC object where it is created. DesignIR 24 publishes the hierarchy scope table (`HierarchyScope`) and the scope of each instance, object and process; the design IR, VCD/FST names, the VPI builder (objects and processes), VHPI, `$scope` and the debug C API read parents and leaf names from it. Runtime 145 deletes the path strings of the VPI parameter-assignment record.
- F70/90: mailboxes and semaphores reached by hierarchical references (`u.mb.put(x)`, 23.6) lower.
- F119: a parameter of a loop-generate iteration (`u.g[1].R`) reads by occurrence.
- 46-BE: the callable frame key is a typed key whose receiver is an occurrence, not text.
- Found and fixed: F-BE-07 and F-BE-10 (VHDL PSL weak `next` and weak SEREs cut off by the end of the run were failures, 4.4.5, 6.2.3), F-BE-09 (15.4.9: put and try_put take a value assignment compatible with the mailbox type, get and peek an equivalent one, as the owner decided), F-BE-11 to F-BE-14 (mailbox element forms and real/integral conversion on put), `core_mixed` (a bare `generate` region was given a scope with its parent's path), and two verify-only gaps of the new scope check (a kept VHDL elaboration scratch signal and the object pool of a VHDL-2019 protected allocator are bookkeeping storage with no hierarchical name).

**Changed results:**
- Debug C API: every generate block is a scope, and its signals and processes sit under it. Before, a generate block appeared only when an instance sat inside it. The owner accepted this (fsim's own API, no LRM).
- `vif.sub.f()` dispatches on the nested instance `sub` names (25.9). xsim 2025.2.1 runs every such call on one instance (recorded as X-BE-02).
- VHDL PSL `fsim.application.vhdl_psl`: attempts whose weak obligation outlives the run are vacuous, not failures; the pinned report count moves from 30 to 21 (F-BE-07, F-BE-10; LRM-conforming).
- A parameterized mailbox rejects a put of a value that is not assignment compatible and a get or peek of a non-equivalent type (FSIM-ELAB-SVSYNC-005).

**Validation** (d8-dbglibs, `FSIM_VERIFY_LOOKUP_INDEXES=1`, v4): full ctest 3833/3833, UVM 123/123; werror-debug (Debug -Werror) builds clean. The corpora match the BD2 final baselines:

| Suite | Passed / in scope (BD2 final) | Passed / in scope (BE R3) | Excluded |
|---|---:|---:|---:|
| vests | 3642 / 3642 | 3642 / 3642 | 6 |
| nvc | 1250 / 1252 | 1250 / 1252 | 230 |
| vhdl-compliance | 62 / 63 | 62 / 63 | 9 |
| ivtest | 2620 / 2620 | 2620 / 2620 | 291 |
| sv-tests | 1460 / 1460 | 1460 / 1460 | 37 |
| verilator | not run (not a gate BE corpus) | | |

- nvc gensub7 and vhdl-compliance tb_099 fail as in the baselines (row NGF-VHDL-GENERIC).
- The spelling ratchets report 0 sites.

## Gate BE rounds 4-5: name text out of elaboration decisions, scoped names as components, virtual interface split (2026-12-03)

**Round 4 (H6, V28, V160, V31).**
- H6 is the LRM-risk subset (owner 12-02). A coverage build measured the elaboration decisions that read name text: 558 audit rows, 400 of them reached. Each row that could answer wrongly for escaped or extended identifiers, generate indices, case folding, homographs, named associations or STD names was probed on xsim and converted to the keyed route, with a fixture. The text stays only as a verify oracle.
- The guard `fsim.elaboration-text-matching-ratchet` keeps the per-file counts at their ceilings.
- VHDL extended identifiers E1-E11 (15.4.3).
- V28: a block port map binds through the entity port association path, and the block-only binding code is deleted.
- V160 and V31 are the BD2 carry-over items.

**Round 5 (owner 12-02: every open BE row).**
- The `::` scoped-name rework is a full conversion: all 431 worklist rows are converted, and `support::ScopedName` is the one representation (SV HIR schema 56).
- F-BE-06 and class-scoped types: `C#(8)::t` records the written specialization (8.23, 8.25.1).
- Virtual interfaces (25.9):
  - waits, members and calls through a handle are found from the name's record, and the virtual-interface member split covers VI clocking;
  - a null handle is a fatal run-time error;
  - a component reached through a handle in a continuous assignment is FSIM-ELAB-SVIFACE-013.
- H-PO, CH, the NGF rows, V8, ALTLABEL, UPKMEM and F-BE-ASSERTSCOPE-DATA are also in this round.
- An FMF/vendor VITAL corpus (F-BE-R5-VITAL-CORPUS) was added.
- STD.TEXTIO LINE is a true access value: designated object, null, deallocation, access equality, and GETENV's null result.
- DesignIR is 25.

**Found by the R5 verify chain and fixed (F-BE-R5-CONV-SOURCE, -RECORD-SIGN, -GETENV-NULL, -VIEW-LSP).**
- A port map conversion whose function ignores its argument has the converted object as its source (6.5.7.1, 14.7.3.3). This was an R5 regression: VESTs tc406-tc481 and nvc vests11/22/31.
- A record subtype port has no whole-value signedness (5.3.3; nvc issue950).
- GETENV's LINE form is null for an undefined variable (2019 16.5.6), and LINE `=`/`/=` compare access values (9.2.3; vhdl-compliance tb_006e).
- The mode-view input check uses the longest static prefix (8.1, 10.5.2.2). nvc driver22 is now rejected, as nvc does.

The changed results are recorded in docs/lrm-compliance-notes.md (the gate BE round R5 sections).

**Validation** (d8-dbglibs, `FSIM_VERIFY_LOOKUP_INDEXES=1`, v4):
- Full ctest under `FSIM_VERIFY_KEEP_GOING`: 4013/4033. 19 of the 20 failures are the injected-fault verify guards, which fail by design in keep-going mode; the guard run alone passes 19/19. The 20th, `fsim.application.core_mixed`, was misread as guard noise and pushed failing: the test still expected the case-generate alternative's label as the scope name, which the R5 ALTLABEL rule (14.5.3, 16.2.5) changed. It is fixed in the follow-up below.
- UVM 123/123.

| Suite | Passed / in scope (BD2 final) | Passed / in scope (BE R5) | Excluded |
|---|---:|---:|---:|
| vests | 3659 / 3659 | 3659 / 3659 | 6 |
| nvc | 1250 / 1252 | 1252 / 1252 | 230 |
| vhdl-compliance | 62 / 63 | 63 / 63 | 9 |
| ivtest | 2620 / 2620 | 2614 / 2614 | 297 |
| sv-tests | 1460 / 1460 | 1460 / 1460 | 37 |
| verilator | not run (not a gate BE corpus) | | |

- The six new ivtest exclusions are procedural assign/deassign and force/release of bit- and part-selects of variables, which the owner ruled strict (IEEE 1800-2023 10.6.1, 10.6.2).
- The baseline failures nvc gensub7 and issue1366 and vhdl-compliance tb_099 now pass (NGF-VHDL-GENERIC).

## Gate BE follow-up: owner rulings 12-04, gate findings, V8 load time (2026-12-04)

**Owner rulings 12-04.**
- A component reached through a virtual interface in the sensitivity list of an always procedure is an elaboration error (25.9 "cannot be used in ... sensitivity lists").
  - The event control of always, always_ff or always_latch gives FSIM-ELAB-SVIFACE-014.
  - A read in always_comb or always_latch, or in a function they call, gives FSIM-ELAB-SVIFACE-015. Such a read is in the implicit list (9.2.2.2.1); a task's reads are not.
  - A wait inside a procedure's body is procedural and stays legal. A null handle there is fatal at run time.
- An untyped assignment pattern as an equality operand is FSIM-SV-SEM-486 (10.9). The two fsim fixtures that used one now use typed patterns.
- xsim deviates from both rulings (X-BE-R5-VIALWAYS, X-BE-R5-APEQ). Its 43-3254 rejection of `always @(vif.cb)` is a support limit: xsim also rejects the same wait inside the body.

**Gate findings fixed.**
- core_mixed now expects the ALTLABEL scope name.
- V8 VHDL tc1032: array profiles are cached per type, bound scope and mode, replacing 566M instructions of repeated profiling on tc1032; V8 VHDL on the gate2 Release tree is 0.877.

**V8 SV: no platform-only optimizations (owner 12-04).** The owner ruled that Linux-only speedups are not used, so two earlier changes are withdrawn:
- `-Bsymbolic-functions` on the SystemC and SCV runtimes.
- A /proc/self/maps reader for the main thread's stack bound.

Work was removed instead, each item measured by callgrind on a passing ch11 compile against bbg3:
- The UVM library's package names are read only when the check needs them: a source declares a SystemVerilog package or names a scope prefix (−0.99M). A catalog that cannot be read still gives FSIM-UVM-LIBRARY-002 then.
- `workspace_catalogs` no longer loads each library's catalog in `library_locations` only to validate it before reading it again (−0.70M).
- A new library's catalog is created by its first commit, not at `begin_library` and then reopened by the commit. A compile that fails leaves no catalog.
- `CompiledDesign::reset_lookup_indexes` clears only built sections. Before, it value-initialized all 34 section states and tables on every refresh and move. An unbuilt section is empty, because it is built in place and marked built last.

Release ab.py against bbg3: SV 1.0085, VHDL 0.861, no return-code differences.

The remaining SV excess is process startup, not compile work:
- `fsim --version` costs 48.81M instructions against bbg3's 48.31M.
- A ch11 compile's work after startup is 7.39M against 7.42M, including the stack-safety bound query.
- Startup is dynamic-loader symbol binding, mostly in runtimes a compile never uses: libLLVM 25,962 symbol relocations, libscv 13,063, libsystemc 5,635, libz3 2,052.

Owner 12-04: V8 is accepted at SV 1.0085 for gate BE. Loading those runtimes on demand moves to BF (V8-BF-LAZYLOAD).

Two portable attempts at the stack-bound query were measured and reverted:
- A depth gate in `prepare_statement` only moved the first query to class resolution.
- Deferring discovery for the first 64 KiB after a thread's first check did not fire: both threads are about 240-280 KiB deep at their first checks. A larger allowance would assume more stack than macOS secondary threads (512 KiB) guarantee.

Measurement note: callgrind counts each iteration of a `rep stos` memset, while `perf instructions:u` counts it about once. Memset-heavy savings therefore look larger in callgrind than in ab.py.

**Windows CI on R5 (run 47281318691).** Both Windows lanes failed 11 tests and both Linux lanes only core_mixed (fixed in this follow-up). The Windows-only failures were test bugs:
- workspace-store, workspace-systemc and workspace-application compared library paths with the runner's 8.3 temporary directory (`RUNNER~1`), while the store resolves its root (NGF 161). The test helpers now canonicalize their directory.
- fsim.runtime wrote its fixture in text mode (CRLF), while the runtime reads in binary. The fixture is now written in binary.
- sv_files put a native `C:\...` path inside an SV string literal, where backslashes start escapes. It now uses forward slashes.
- fsim.runtime.text_files and four closure matrices failed only because they depend on those tests.

A regression found by the b78 verify run is also fixed: deferring catalog creation had stopped `library map` onto an empty directory from creating that library's catalog. Only `begin_library` now defers creation.
