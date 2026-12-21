<!-- SPDX-License-Identifier: Apache-2.0 -->
# LRM compliance work: design notes

Working notes for closing the language gaps found by the public compliance
corpora (`scripts/lrm_corpus.py`). Progress and results are in
[lrm-compliance-progress.md](lrm-compliance-progress.md).

## Mandatory failure-cause gate (owner instruction, 2026-10-15)

Prove the failure's cause before accepting a fix. A plausible source-level
explanation, matching diagnostic code, or passing synthetic test is not enough.

1. Preserve the original failing case, exact candidate identity, command,
   phase, and raw output. Identify the actual failing producer/consumer path
   and the condition that rejects or misinterprets the case.
2. Record causal evidence from the original case: actual HIR or runtime state,
   a trace or bounded observer, or a controlled experiment tied to the exact
   source path. Distinguish observed facts from hypotheses. A compile or
   elaborate phase alone does not identify which component emitted a diagnostic.
3. Accept a functional patch for integration only after that evidence explains
   why the proposed change corrects the observed failure. Keep unproven
   candidates isolated. Diagnostic instrumentation may be integrated separately
   to establish the cause; it is not a functional fix or qualification result.
4. Make one bounded causal correction, then test the original failing case
   first. A synthetic regression test must represent the actual failing shape
   and supplements, rather than replaces, this check. If the original still
   fails, return to diagnosis instead of stacking speculative fixes.
5. After the original case passes, check relevant positive and negative controls
   and both engines where applicable, then run the broader retention gates.
   Record the cause evidence, patch identity, original-case result, and remaining
   limits together before claiming closure.

## Cleanup on closure (owner instruction, 2026-10-15)

As each batch closes, clean up its obsolete build trees and batch scratch work.
Before removal, retain the final source identity, required frozen candidate,
validation results, causal evidence, and handoff needed to reproduce or audit
closure. Check that no active process or later batch depends on the paths being
removed. Record what was removed and what evidence was retained. Preserve
corpora, required archives, original measurement data, and unrelated work.
Cleanup is part of closing a batch; do not accumulate obsolete build trees.

## VHDL subprograms (map as of 2026-10-08)

- Frontend: `FunctionArgument` (design_core.hpp) has no object class;
  `InterfaceObjectClass {Constant, Variable, File}` has no Signal;
  `ProcedureArgument`, `FunctionDeclaration`, `ProcedureDeclaration`.
  Parameter parsing in `vhdl_parser_functions.cpp`
  (`parse_vhdl_function_parameters`, `parse_vhdl_procedure_parameters`); body
  statement whitelists raise UNSUPPORTED-037 (functions) and -044
  (procedures).
- `parse_vhdl_type` sets `packed_range` only for literal bounds, so
  031/040 reject `slv(7 downto 0)` but not `slv(W-1 downto 0)`; `time`,
  `real` also carry a packed range and are rejected as parameters.
- HIR: `VhdlHirBuilder::add_function/add_procedure`
  (application_vhdl_hir_callables.cpp); formals are `DeclarationForm::port`;
  `vh::ObjectClass` already has `signal`. Statements map in
  application_vhdl_executable_hir.cpp (Assert -> assertion, Report -> report).
- Legality: `validate_vhdl_callable_legality` (vhdl_callable_legality.cpp)
  only for entity/architecture callables; VHLEGAL-006 rejects any procedure
  call from a pure function (stricter than the LRM).
- Lowering (lowerer_hir_callable.cpp): calls are NOT inlined; each callable
  body is emitted once per process per frame key (`HirCallableFrame`), called
  with `CallableFramePush`/`Call`/`Return`/`CallableFramePop`; the runtime has a
  per-process call stack that survives waits. Parameters are packed registers;
  width from `hir_callable_formal_binding`; domains limited by
  `callable_scalar_domain` (Bit2, Logic4, Logic9, Boolean, Integer 32/64).
  Unconstrained array formal ranges come from the actual and are part of the
  function frame key; procedure frames are keyed only by the callable (latent
  bug: one actual width per procedure per process).
- Strings: dynamic `StringRegisterId` registers for VHDL string variables;
  `string` formals work for string-returning functions only; packed-result
  functions and procedures reject string formals.
- report/assert lower in callable bodies unchanged once the parser admits
  them; elaboration-time evaluators (`HirIntegralEvaluator`,
  compiled_design_specialization.cpp) fail on report/assert/procedure call —
  must keep failing (not no-op) for VHDL so runtime reports are not dropped
  by constant folding.
- Signal assignment in procedures: only the parser blocks it; drivers are
  collected from callable bodies. Signal formals need a new binding kind
  (frame keyed by actual SignalId). Hazard: `wait on <local>` lowers to
  WaitForever silently.
- Package objects: scalar and logic-vector package constants fold. Composite
  constants with other elements become read-only design signals on first
  use (`HierarchyBuilder::compiled_vhdl_package_constant_signal`, called
  through `Lowerer::set_package_constant_signal`). Architecture constants of
  that kind are materialized in `materialize_compiled_vhdl_declaration`.
  There are still no package-level signals or shared variables. They need
  design-global objects registered into every instance's signal and
  container maps; the on-demand constant hook is the precedent.
- STD.ENV: `vhdl_simulator_api` gates every std.env name to VHDL-2019
  (vhdl_parser_expressions.cpp, vhdl_parser_statements.cpp); elaboration gate
  FSIM-ELAB-VHENV-001 in lowerer_hir_callable.cpp; std/env.vhdl injected only
  for 2019 units (application_standard_library.cpp).
- Top-level generics: roots elaborate with empty actuals
  (`add_compiled_vhdl_root`, `add_root` in hierarchy_packages.cpp; caller
  elaborate.cpp). Hook: supply `SpecializedHirActualIdentity` actuals.
  UNSUPPORTED-018 (vhdl_parser_core.cpp) rejects string generics; string
  actuals exist only via the SV string-identity encoding.

## SystemVerilog

- `$time`/`$stime`/`$realtime` in a unit without a timescale: lowering now
  records unit/precision 0 = project resolution
  (`systemverilog_time_function`).
- Port actuals of different packed width: bound through the `$actual_`
  adapter instead of aliasing (hierarchy_sv_ports.cpp).

## SystemVerilog hierarchical references (plan, 2026-10-08)

- `s.a` is folded by the parser into one identifier text "s.a"
  (verilog_parser_expressions_part2.cpp `parse_postfix`); non-identifier bases
  become `@sv-select:<member>` chains. HIR `referenced_name` finds nothing;
  `dependencies.hierarchy` is set by compiled_design_normalization.cpp.
- Choke point: `Lowerer::hir_direct_signal` (lowerer_hir_capability.cpp) —
  reads, widths/domains (`hir_direct_signal_binding`), writes, and
  sensitivity all go through it. SV process event lists use
  `hir_referenced_declaration` instead and need a direct-signal check.
- Ordering: `instantiate_compiled_systemverilog_unit` lowers a parent's
  processes before instantiating children, so downward references must be
  lowered after the child worklist (precedent:
  `PendingVirtualInterfaceInitializer`); sibling/`$root` forward references
  need a global queue drained in `HierarchyBuilder::finalize()`.
- Resolve only full paths in `design_.signal_by_name_` (the single-root
  shortcut keys are ambiguous): downward from `hierarchy_`, upward through
  ancestor prefixes / module names (`SpecializationInfo`), `$root.`.
- Template caching hazard: processes using hierarchical references must not
  be remembered or replayed (`replay_systemverilog_process_template`,
  `lower_cached_systemverilog_concurrent_statement`).

## VHDL range constraints from attributes and subtype names (batch 4)

- The parser (`VhdlParser::parse_vhdl_discrete_range`) rewrites `x'range`,
  `x'reverse_range` and a discrete subtype name `T` into `'left`/`'right`
  bound expressions with `direction_from_bounds` set
  (`frontend::DiscreteRangeExpression`, `semantic::vhdl::RangeConstraint`).
- Consumers that evaluate the bounds set `descending = left > right`: the
  resolver's `materialize_boundaries`, the specialization evaluator's
  `concrete_range`, the elaboration `compiled_vhdl_signal_type` helper and the
  lowerer's attribute and selection paths. Sites that only compare the
  declared direction with the bounds skip the comparison for flagged ranges.
- Locals in subprograms fold frame-dependent bounds (`vec'left` of an
  unconstrained formal) with `hir_constant_integer` before resolving their
  subtype, so each call frame sizes them from its actual.

## SystemVerilog statement forms (batches 8 and 9)

- A function called as a statement becomes a `container_method` statement
  whose value is the call: `void'(f())` already used this form (value
  `@sv-cast:void`). The executable HIR builder rewrites module-level calls
  of functions (`SystemVerilogExecutableBuilder`). The frontend class
  resolver (`Resolver::resolve_task_call`) rewrites `obj.f(...)` of a
  function method outside class methods. The lowerer's `container_method`
  case discards user, class and static method calls.
- Inside class methods, `this.f()` statements keep the `@sv-task:` form,
  which the runtime class executor (application_class_hir_execution.cpp)
  runs directly.
- Void functions and methods report a one-bit placeholder result
  (`hir_callable_type`, `hir_class_method_profile`).
- Open issue: property writes in classes declared inside a module fail at
  run time, while `$unit` and package classes work. A task-form call into a
  module-local class reports a SimIR driver width mismatch. This suggests
  the call reaches the method body through module task lowering instead of
  the class executor.

## Verilator expectations outside the LRM (batch 17 triage)

These Verilator test_regress cases stop at `$stop` under fsim. Their
expectations rely on Verilator's 2-state values or on its scheduler. xsim
gives fsim's result in each case checked.

- t_select_plus STOP22: a partly out-of-range `-:` write writes its in-range
  bits (11.5.1). The test expects the write to be dropped. xsim agrees with
  fsim.
- t_sys_system STOP2: `$system` returns the C `system()` status (Annex D,
  2560 for `exit 10`), as xsim does; Verilator returns the exit code.
- t_unconnected STOP1: `` `unconnected_drive`` is applied at the instance
  site. xsim also stops here.
- t_math_eq STOP3, t_opt_inline_varxref_inlineddots STOP1,
  t_scheduling_5 STOP1: these depend on process order within a time step
  (4.7) or on a process retriggering on its own writes. Verilator settles
  combinational logic first.
- t_split_var_4 STOP2, t_opt_split_no STOP5: an x from an uninitialized
  register reaches the checksum or the `if` (xsim agrees: sum is x).
- t_fourstate_no_fourstate: runs with `--no-fourstate`.

## Corpus disagreements resolved by xsim (batch 18)

- An unranged port or classic task argument direction declaration followed
  by a ranged data declaration (`output a; reg [1:0] a;`) takes the data
  declaration's range. xsim and Verilator (t_opt_merge_cond_bug_3409)
  accept it; ivtest's module_nonansi_vec_fail2, task_nonansi_vec_fail3 and
  pr1704013 expect a compile error. fsim follows xsim.
- A different-type enumeration or packed-structure equality is an integral
  comparison (xsim warns); ivtest enum_order relies on it.

## Corpus disagreements resolved by the LRM and xsim (batch 19)

- Verilator `t_clocked_release_combo` expects an `always_comb` variable to
  return to its driven value at `release`. IEEE 1800-2017 10.6.2 keeps a
  released variable's forced value until its next assignment, and the
  `always_comb` block does not run again because its input does not change.
  xsim keeps the forced value too, so the test now stops.
- A variable driven by a continuous assignment re-evaluates at `release`,
  as 10.6.2 requires; xsim keeps the forced value there as well.
- ivtest `nb_ec_real` expects a `repeat(0)` nonblocking update to be
  visible after `#0`. The update matures in the NBA region, after the
  inactive region that `#0` resumes in; xsim agrees with fsim. The test
  also uses the iverilog-only `$simtime`, which fsim does not accept
  (IEEE 1800-2023 defines no such function).
- ivtest `real_wire_force_rel` checks a `wire real` immediately after a
  blocking write to its driver, before the continuous assignment can
  update it; xsim rejects `wire real` altogether.

## Corpus disagreements resolved by the LRM and xsim (batch 20)

- ivtest `pv_wr_vec*_nb_ec` read a vector right after `-> e` and expect
  the `x[...] <= @e v` update to be visible. The update matures in the NBA
  region of that time step (10.4.2), after the reading statement.
- ivtest marks bit- and part-select targets of a procedural `assign`
  (`assign bus[0] = ...`) as legal, while 10.6.1 restricts the target to a
  whole variable. Since gate BE (owner 12-02) fsim follows 10.6.1 and
  10.6.2: a procedural assign or deassign, and a force or release, of a
  bit- or part-select of a variable (or of a net of a user-defined nettype,
  10.6.2) is an elaboration error (FSIM-ELAB-SVPROCASSIGN-001,
  FSIM-ELAB-SVFORCE-003), as in xsim; the ivtest cases that rely on it are
  excluded. An element of an unpacked array and a packed structure member
  are no bit- or part-selects (7.4, 7.2) and stay accepted.
- Packed structures of different types are assignment compatible as
  integral values (6.22.3), so fsim no longer rejects passing one where
  another is expected.

## Sequences, rewrites and corpus disagreements (batch 21)

- Concurrent properties outside the specialized slices compile to sequence
  automata advanced by the directive's own process once per clock tick.
  Attempts occupy 64 slots (start tick modulo 64), and every automaton state
  is a 64-bit vector of the slots positioned there, with a count per slot
  for attempts that started together. An antecedent match starts consequent
  attempts in the same tick; `|=>` with a sequence consequent is the same
  automaton with a leading `##1`. Outcomes are counted during the step and
  the action blocks run after it, because reads after the first action are
  no longer sampled. An attempt still running 64 ticks after it started is
  abandoned when its slot is reused. Automata are limited to 192 states.
- The first design gave every attempt a forked thread with block-local
  state. Fork children share their process's frame, so overlapping
  attempts overwrote each other's state: `a ##1 b[*2]` never matched when
  attempts overlapped, and a `b[->1]` consequent failed spuriously. Static
  block variables in an `always` process persist between activations, but
  in a concurrent-assertion process only process variables do, so the
  automaton state is declared there under a per-directive name prefix.
- New attempts start through a one-branch `fork ... join`, so `$assertoff`
  (which filters assertion forks) stops new attempts while running ones
  continue (20.12). `$assertkill` does not yet end running attempts of this
  evaluation.
- A predicate that is one named sequence instance stays with the
  specialized slices, which report attempts still running at the end of
  simulation; the general evaluation does not.
- A second `WaitRegion` to the region a process is already in now continues
  in place; it used to fail the process silently, which dropped any later
  action of the same tick.
- The specialized `cover property` slice reported one match per tick when
  several attempts matched then (`b[*1:3] ##1 c`): its actions in that tick
  ran into the `WaitRegion` failure above. 16.14.3 counts each attempt, as
  it now does.
- A vacuous success runs the pass action, as 16.14.1's default and
  Verilator do; xsim does not run it. `disable iff` reads the sampled
  value of its condition, while 16.12 and xsim use its current value.
- `randcase` and `randsequence` are rewritten into ordinary statements
  before elaboration: weights are summed and compared with `$urandom`,
  productions expand inline in named blocks, production arguments become
  block variables, and `break`/`return` in a code block disable the
  randsequence or production block. `rand join` runs its productions in
  order, which is one interleaving 18.17.5 allows. Recursive productions
  and productions with return values are rejected (`SV-UNSUPPORTED-046`).
- An assignment within an expression (11.3.6) runs as a statement just
  before the statement containing it; its value is the target's new value.
  Inside a loop condition it would run only once, so it is rejected there
  (`SV-UNSUPPORTED-047`).
- sv-tests `18.17.2--if-else-production-statements_{0,2}_fail` declare an
  undeclared `switch` inside a compilation-unit function that nothing
  calls. fsim checks a callable body only when it is elaborated, so these
  now compile; they used to fail only because `randsequence` did not parse.
- ivtest `sv_wildcard_import4` declares a module `event e` after using
  the wildcard-imported package event `e`; 26.3 makes that illegal, but fsim
  does not yet track earlier wildcard references. It used to fail only
  because package events did not parse.

## Rewrites, class execution and corpus disagreements (batch 22)

- `foreach` is rewritten into nested `for` loops before elaboration. Each
  loop runs from `$left` towards `$right` of its dimension using
  `$increment`, so descending and ascending ranges both iterate in
  declaration order. An associative array iterates with `first`/`next`.
- A type named through an interface (`typedef ifc.data_t t;`,
  `localparam type t = ifc.sub.t`) is copied into the referencing unit.
  The interface parameters it depends on become hidden parameters
  `__fsim_ifp_<instance>__<name>`. A local instance supplies its overrides.
  An interface port's parameters are bound at elaboration from the
  connected instance. A typedef of an interface declared inside a generate
  block is not found.
- Class methods run in the host class interpreter. It now handles loops,
  `case`, `break`/`continue`, task calls, `$display`/`$write`, string
  properties, the implicit function result variable, and `new`. `$stop`,
  `$finish` and `$fatal` inside a class method end the method with an
  error instead of pausing the simulation.
- Property initializers that are not literals run in the constructor, after
  the base class's constructor (8.7). A static class-handle property
  initialized by `new` is constructed before any process runs.
- An enumeration literal of a typedef declared in another compilation
  scope is not always linked to its declaration in the compiled HIR. The
  class interpreter takes the value of the unique literal with that name.
- `local` and `protected` member visibility (8.18) is checked
  (`SV-CLASS-028`). The sv-tests encapsulation negatives depend on it, now
  that class bodies execute.
- `unique`, `unique0` and `priority if` take the same branch as a plain
  `if`. Their violation reports (12.4.2) are not issued.
- Immediate `assume` behaves as `assert`. Immediate `cover` runs its pass
  statement when the expression holds; it records no coverage. A deferred
  assertion written as a module item runs in an implicit `always_comb`
  (16.4.3).
- A `global clocking` block is recorded as a clocking block named
  `$global_clock` (or its own name). The `_gclk` sampled functions are not
  yet tied to it; the sv-tests that use them never clock their assertions.
- `==` and `!=` (and wildcard `==?`/`!=?`) are decided by a known differing
  bit even when other bits are X or Z (11.4.5); before, any unknown bit
  gave X. xsim agrees. This applies to the interpreter, the static kernel
  and the LLVM engines.
- A net driven by a delayed continuous assignment starts as X instead of Z
  (iverilog, xsim). The X is the net's initial value, so no value change
  happens at time zero.
- `%d` of a partly unknown value prints `x`/`z` when all bits are X/Z, and
  otherwise `X` if any bit is X, else `Z` (21.2.1.4).
- Runner: ivtest `CO` (compile-only) cases now elaborate and pass without a
  PASSED line, as iverilog's harness treats them. A module with an escaped
  name (`\$I178`) is a valid top and root alias.
- ivtest `pv_wr_vec*_nb_ec` check a nonblocking event-controlled write in
  the same time step as the `-> e` that releases it, expecting the update
  to be visible before the NBA region. That is iverilog scheduling, not the
  LRM's; they still fail.
- `%t` of a value other than `$time` (a `time` variable, a plain vector)
  ignores `$timeformat` and the default width of 20, and fails for a
  vector without time metadata (ivtest `automatic_events3`).

## Time zero, implicit nets and corpus disagreements (batch 23)

- Undeclared identifiers in expressions still become implicit nets. A check
  that rejected them outside port connections, gate terminals and
  continuous-assignment targets (6.10) was tried and withdrawn: system task
  arguments, `randomize` variable lists, specify blocks, `matches` pattern
  variables, `let` and constraint bodies all name things the unit does not
  declare, and it rejected valid designs. (Batch 41 adds the check, with
  each of these contexts handled.) Names of classes, `$unit`
  declarations, DPI imports, modports, covergroups and imported package
  types no longer become implicit nets.
- A SystemVerilog variable's constant declaration initializer takes effect
  before any process starts (6.8), with no time-zero event. The parser keeps
  the initializer as an initial process; elaboration moves its value into
  the variable's initial value, so the process then writes the value the
  variable already holds. Verilog-2005 units keep the time-zero write.
- A net whose only driver is a strong constant continuous assignment starts
  at the constant (initial procedures read it at time zero), unless it is
  forced, released, or waited on for any change (`always @*`, `@(n)`): ivtest
  `pr2986528` needs the time-zero change to wake an `always @*`, while
  Verilator `t_always_ff_never` needs an edge wait on a constant input not to
  fire. Both orders are races under the LRM (4.7).
- A non-ANSI module's ports bind positionally in header order. Before, body
  declarations reordered them, so `module m(a, b); input b; input a;` bound
  its first actual to `b`.
- A nested chain of `?:` lowered both arms again in its unknown-condition
  path at every level, doubling the work per level. Nested conditionals now
  lower each arm once, skipped when the condition excludes it, and merge
  with a conditional select.
- Omitted call arguments (`f(, 1)`) are dropped when the HIR is built, and
  the positional actuals after them are named by their formals. Both
  constant-function evaluators now bind named actuals by name.
- Static task and function locals are still per-process registers, not one
  shared variable, so a hierarchical reference to a task's local
  (`t.count = 0`) is not supported and two processes calling a static task
  see separate copies.
- `force net = expr` evaluates its expression once; a forced value does not
  follow later changes of the expression (ivtest `pr245`).
- `%v` (strength) is not implemented (17 ivtest cases).
- Packed arrays of packed structures (`s_t [3:0] a;`) are not represented;
  the dimension replaces the structure's width.
- VESTs reads of `iofile.*` depend on files written by other tests in GHDL's
  run order, in an implementation-defined binary format; they fail when each
  test runs alone.
- VHDL: an omitted port mode is `in`; `linkage` stays unsupported, which
  also keeps VESTs `tc120`-`tc125` (reading a `linkage` port) rejected.
  Aggregate assignment targets (`(a, b) := v;`) are split into one
  assignment per name: an aggregate value by element, a string literal by
  character, and an array object `v` by `v(v'left + k * sign)`.

## Analysis-time checks and operator overloads (batch 24)

- Most VHDL typing rules are checked where the elaborator types expressions,
  not in the analyzer. A VESTs analyzer-failure test is analyzed only, so an
  invalid unit that fails at elaboration still counted as accepted. `fsim
  compile` now elaborates each architecture it has just analyzed, as its own
  root, before committing the library, and reports diagnostics whose code is
  on an explicit list of analysis rules and whose location is in the
  analyzed files. Other elaboration diagnostics are ignored at this point:
  many come from missing design context (generic values given only to
  `elaborate`, unbound components) or from bounded-runtime limits that are
  not language errors (`FSIM-ELAB-VHPHYSICAL-006`, `FSIM-ELAB-HIR-001`). A
  code joins the list only after it fires on no compliant case in VESTs,
  nvc or the VHDL Compliance-Tests. An architecture that needs generic
  values is skipped, and so is one that instantiates anything (directly or
  in a generate statement): elaborating it would elaborate its whole subtree
  and made compiling the mixed-language benchmark designs four times slower.
  Packages are not elaborated this way.
- Where one diagnostic code covered both an analysis rule and an
  implementation limit, the limit moved to its own code: a condition or
  report expression whose type the elaborator cannot determine
  (`FSIM-ELAB-093`, `FSIM-ELAB-VHREPORT-003`), and a physical type with real
  bounds (`FSIM-ELAB-VHPHYSICAL-011`).
- `numeric_std` and `numeric_bit` arithmetic is provided natively, without
  visible operator declarations, so the predefined-operator check leaves
  array operands alone; it rejects records, enumerations, access values and
  `null` only when no function named like the operator is visible.
- A local subprogram hid every imported subprogram with the same
  designator. Only homographs hide (12.3): an imported overload stays visible
  unless a local declaration has the same parameter and result base types.
  When a local profile cannot be determined, the old rule still applies.

## Names, conversions and folding (batch 25)

- The unresolved-name check (`FSIM-ELAB-VHNAME-002`) looks only at simple
  names in value positions: operator operands, assignment values,
  conditions and the initial values of signals, variables and constants
  (interface defaults are checked only where used). Other name expressions
  in the HIR are not values: `others`, named-association formals, record
  aggregate element names and type marks. A name declared anywhere in the
  design is exempt, because the resolver does not model every form of
  visibility; so are generate parameters, enumeration literals (visible
  through an alias of their type), physical unit names, the STD.STANDARD
  and STD.ENV literals and the CHARACTER control literals. A design that
  includes the IEEE VITAL packages, whose declarations are compiler-supplied,
  is not checked. What remains detected are statement labels, design-unit
  names, record element names used alone, and names declared nowhere.
- A subprogram declared without a body (`FSIM-ELAB-VHBODY-001`) is the
  declaration compile-time analysis linked to no body of the same
  declarative part (same designator, profile of the same types); methods of
  protected types are exempt, since their bodies are in the protected type
  body.
- A loop parameter is retained as an INTEGER constant without a value,
  whatever the type of its range, so the assignment type check treats such
  constants as untyped.
- Integer and floating type definitions are kept as subtypes of INTEGER and
  REAL, so two floating types declared with `range` are one type to the
  checks; converting between them is not checked.
- `conv(formal) => actual` on an output port is parsed like an individual
  subelement association of a port named `conv`. When `conv` is not a port
  of the declared component and the selector names an output or inout port,
  the association is rewritten through an implicit signal: the formal is
  associated with the signal, and concurrent assignments apply the
  conversions in each direction. Directly instantiated entities are not
  rewritten, because their ports are not known when the architecture is
  parsed.
- A user attribute's value is substituted at its use by the parser. The
  value of an attribute specification is a static expression evaluated where
  the specification is, so the substitution is exact for the corpora's
  forms; a specification in another design file is not seen.
- Constant folding treated every unary and binary VHDL operator as
  predefined. An operator that the design itself overloads (outside the STD
  and IEEE libraries) is now left as a call; `numeric_std` operators are
  still evaluated natively.

## TextIO, operator symbols and element names (batch 26)

- STD.TEXTIO is not analyzed from source before VHDL-2019; LINE, TEXT and
  OUTPUT are recognized by name. A LINE is held as a runtime string, so
  DEALLOCATE empties it, and an out or inout LINE formal is copied in and
  back out around the call. OUTPUT is the runtime's standard-output channel
  (multichannel descriptor 1). INPUT is not supported.
- WRITE of a value other than INTEGER, BOOLEAN, BIT or STRING appends the
  value's runtime image without quotes, as TO_STRING does. A value of a
  user-declared enumeration type is rejected, because STD.TEXTIO declares no
  WRITE for it. TIME values are counts of the resolution limit; a SimIR
  string method converts them to the requested unit at run time using the
  simulation's resolution, so the text does not depend on the project
  resolution. TIME'IMAGE uses fs, the primary unit, as nvc does (xsim prints
  in its own resolution unit).
- A call by operator symbol (`"op"(a, b)`, also selected from a package) is
  parsed as the operator expression. Overload resolution is then that of
  the operator, which is equivalent for the predefined and visible
  overloads. A selected operator from a package that is not otherwise
  visible resolves as if visible.
- A tick after a name, `)` or `]` is an attribute tick, never the start of a
  character literal, so `bit'('0')` lexes as a qualified expression.
- 'EVENT of a signal element is computed as the signal's 'EVENT and a
  comparison of the element with the same bits of 'LAST_VALUE. This is
  exact: in a delta cycle with an event, 'LAST_VALUE is the value before
  that event. 'ACTIVE, 'LAST_VALUE and 'LAST_EVENT of an element need
  per-element driver state and are still rejected.
- A process sensitivity list subscribes to the exact bits of a statically
  selected element or slice. An explicit `wait on` of an element waits on
  the whole signal, then waits again unless a named signal or element had
  an event. A `wait on` of a record field named by its selected name is
  still unsupported.

## Analysis checks and distinct scalar types (batch 27)

- `type T is range ...` is still lowered as a subtype of INTEGER or REAL,
  but its semantic type is recorded as a declaration (not a subtype), and
  the type checks root a subtype chain at such a type. Values of two such
  types, or of one and INTEGER, are distinct; universal literals match any
  of them.
- Most new VHDL checks run in the analysis-time elaboration of each
  compiled architecture and are whitelisted there. They are deliberately
  conservative: a check reports only when the operand types are classified
  with certainty, and calls to STD and IEEE subprograms are not checked
  against their formals, because STD.TEXTIO overloads are not retained.
- A multiple-index name such as `k(5,5)` is held as a single index operand
  in the HIR, so the number of indices is not checked.
- The VHDL-93 port association mode rules are checked in the frontend for
  ports of the enclosing entity named directly as actuals, against component
  declarations of the architecture and entities of the same compilation.
  VHDL-2008 relaxes them (buffer ports), so they are not applied there.
- All logical operators share one precedence in the VHDL parser, so a
  mixture of AND and OR without parentheses is reported rather than parsed
  with an invented precedence.
- Generate blocks: a concurrent statement or process of a generate block
  that names a member of an interface instance of the block is lowered
  after the unit's instances, as module-level statements already were.
- The automatic time resolution only ever refines the 1 ns default because
  of a literal; when a delay selects the resolution, a literal can make it
  finer (to ps or fs) but not coarser.

## Typed-file images and constant bounds (batch 28)

- Typed files are lowered per element as a list of scalar parts in the
  element's packed (most significant first) order. Reads of a fixed shape
  scan the parts from the file and then skip the rest of the line; reads of
  an unconstrained array scan from the line, unrolled up to the target's
  length (at most 4096 elements), and stop at the first part that does not
  convert. Integers of 32 bits or fewer accept a one-digit character literal
  image (`'1'`), as some VESTs iofiles contain one where an INTEGER file is
  read.
- TIME parts read as a magnitude and a unit; the resolution needed to turn
  them into ticks is not known to the lowerer, so it is obtained at run time
  from the fs image of one tick (`format_vhdl_time`).
- A CHARACTER part is read raw after one separator, since it may be a
  space; a standalone CHARACTER is written quoted so that `'` round-trips.
- The bounds of an unconstrained constant come from the evaluated value;
  for a string literal or positional aggregate the left bound is the index
  subtype's left bound (NATURAL for BIT_VECTOR, POSITIVE for STRING), not
  the packed layout's N-1 downto 0.
- `FSIM-ELAB-VHTYPE-001` covered both "not visible here" and "unresolved";
  only the first is reported at compile time (as `-006`), because the
  analysis elaboration does not resolve some IEEE subtypes such as X01.

## Array formals, slice aliases and NBA struct members (batch 29)

- An unconstrained array formal's frame range is captured when the actual
  holds `count * element_width` bits; the consumers of the range
  (`hir_expression_range`, the subtype the lowerer gives the formal, and the
  formal's width) accept any whole number of bits per index. A frame is keyed
  by the captured ranges, so calls with differently sized actuals do not share
  one.
- A slice or element alias stores its target as the HIR declaration's
  `initializer`; `alias_target` names the prefix. Lowering redirects a name
  of such an alias to its target expression, and an indexed name of it to an
  extract at the position in the alias's own range. The alias does not bind
  to the prefix object, so assignments through such an alias are not yet
  lowered.
- Runtime STRING values (variables, string formals, STRING constants) are
  indexed with `getc` and sliced with `substr`; a constant counts only when
  its subtype is STRING, since a BIT_VECTOR constant given by a string
  literal is also reported as string-valued by the expression check.
- A nonblocking member write reads the container object when it is
  published, applies the member write and writes the object back. Reading at
  publish time is what lets two member writes of one element in one time
  step both take effect.

## Character arrays, predefined bounds and analysis checks (batch 30)

- A VHDL string literal whose context expects 8 bits per character is an
  array of CHARACTER (a user `array (...) of character` type rather than
  STRING): each element is held as its character position, the leftmost
  element most significant. Other string literals keep the bit and
  STD_ULOGIC element encodings.
- REAL and TIME type marks are recognized as attribute prefixes without a
  HIR definition. TIME spans the 64-bit tick count, so TIME'HIGH is
  `INT64_MAX` ticks; `'LAST_EVENT` and `'LAST_ACTIVE` of a signal that never
  had an event or transaction return that value rather than the unsigned
  tick maximum. The TIME image converts ticks to femtoseconds in 128 bits,
  since TIME'LOW at a ps resolution overflows 64.
- Lexical conformance (IEEE 1076-1993 2.7) is checked before VHDL-2008
  only: the parser records the case-folded lexical elements of each
  subprogram specification from its designator. A body in the same region
  must repeat them when its formal type marks match a declaration; a
  package body's subprograms are compared when the package is linked.
- Linkage ports are parsed as inout with a `linkage` flag. The flag lets
  the validator reject reads and updates outside port associations and
  signal-attribute reads, and makes the port-mode association check accept
  any actual mode for a linkage formal.
- Constant names are folded to literals during normalization and lose
  their type there, so the slice range check cannot compare a constant
  bound's type with the index type (tc1125, tc1133 remain).
- Range-bound type checks compare enumeration roots only: the bounds of an
  integer or floating type definition may have different types, and such a
  definition is retained as a constrained subtype.
- A wildcard associative-array index (`[*]`) is held in 64 unsigned bits.
  Associative patterns with a `default:` member, and `foreach` over a
  `bit [63:0]` index, are not supported yet.
- A run-time `$clog2` smears the highest set bit of `x - 1` rightward and
  counts ones; `$clog2(0)` is 0.
- `obj.randomize();` and the other built-in randomization methods called as
  statements become expression statements, including inside class methods
  (the class executor evaluates them). The sv-tests that use them still stop
  at UVM `run_test`, which fails to lower `uvm_root::run_test`'s static
  locals (see the gaps queue).

## Resolution functions and default values (batch 31)

- A VHDL resolution function other than the `return a or b` / `and` forms
  makes its signal `ResolutionKind::user_function`. After all processes
  are lowered, `validate_process_drivers` knows each signal's driving
  processes; a resolver program is then lowered per signal, in the scope
  that declared the signal (the binding keeps a copy of that
  specialization). The program calls the function once with a hand-built
  frame whose formal range is the formal index subtype's low bound up to
  low + N - 1, from an input register to an output register, and halts.
- The resolver is not scheduled. `Signal::vhdl_resolver` names its process,
  registers and driver processes. Resolution of such a signal at commit
  returns the last resolved value and marks the signal pending; after the
  update callback's commits, each pending resolver is run (the runtime fills
  the input register with the driving values, the first driver most
  significant, resets the program counter, executes the program, and commits
  the output with `commit`). A driver that has not written yet supplies the
  signal's declared initial value. At start the resolvers run once and the
  results become the initial values, without events.
- A signal without drivers keeps its declared value (no resolver).
  Guarded `bus`/`register` signals, which disconnect drivers and so change N
  at run time, and arrays of resolved elements (per-element resolution) are
  not supported yet.
- Default values: a VHDL record or array signal or variable without an
  initial value gets each scalar subelement's leftmost value (integer range
  left, NATURAL 0, POSITIVE 1, enumeration left, REAL'LEFT), the first record
  element and the left array element most significant. REAL objects start at
  REAL'LEFT. REAL subtypes keep their 64-bit packed range as an
  `array_index` constraint, which does not count as a range constraint here.
- Physical literals of a user physical type evaluate statically wherever
  the type is declared (the evaluator searched only the specialization's
  replaced types). Signal initializers given by a constant of a CHARACTER or
  REAL subtype, or by a constant with a static packed value, are evaluated.
- Member names of signals whose subtype is a resolved record subtype follow
  the subtype to its record definition.

## Entity constants, orderings and literal checks (batch 32)

- Constants of an entity declarative part are kept with the generics as
  local values; the HIR makes them constants, not generics. A signal
  assignment inside a subprogram declared in the entity is not an entity
  statement for the passive check.
- Function formals of class signal are accepted and passed by value (the
  formal keeps the signal object class); attributes such as `'event` of
  such a formal are not supported yet. `FSIM-ELAB-VHCALL-003` rejects a
  positional actual that is not a signal name.
- Ordering operators on one-dimensional arrays of discrete elements of
  equal length are lowered as a lexicographic chain from the left element
  (signed for INTEGER elements). Arrays of different lengths are still
  rejected (`FSIM-ELAB-VHARRAY-007`).
- Index constraints of array type definitions and the ranges of integer
  type definitions accept range attributes (`T range x'range`); a descending
  attribute range of an integer type definition is taken as ascending, since
  the integer range expression has no direction-from-bounds flag.
  `FSIM-ELAB-VHARRAY-012` rejects non-discrete index subtypes.
- A user attribute value may be indexed or sliced (`PT'AT1(2 to 4)`); a
  scalar value may not (typing rejects the index). Slices of slices
  parse, and a slice with constant bounds has that index range for a
  further slice or index.
- A call whose name is an object's record element (`v.re1(1)`) becomes an
  indexed name when the element exists in the object's record type.
- `'ACTIVE` of a statically indexed signal element is that of the whole
  signal, since transactions are tracked per signal.
- Port bindings treat BOOLEAN and BIT element domains alike.
- Decimal literals require decimal digits around an underline, and the
  digits of a based literal must be below the base (`FSIM-VHDL-LEX-005`).

## Aggregates, imports, standard vectors and element constraints (batch 33)

- TIME values are 64 bits wherever an array element is TIME, including a
  user array type named `time_vector`. A local variable whose index range
  has literal bounds keeps its declared layout; only a range given by
  nonstatic expressions takes its width from the initializer.
- A character literal element of an array of CHARACTER is its character
  code, not a logic value, and a logic literal has no width of its own.
- The package import check accepts `use lib.all`, `use lib.unit` (a
  package or another design unit) and, after either of those, `use
  pkg.all` or `use pkg.item`.
- A qualified aggregate whose type is declared in a process or subprogram
  finds that type by its simple name: the unique type of that name, or the
  one declared in the aggregate's scope.
- Ordering operators on discrete arrays accept operands of different
  lengths (a proper prefix is less) and aggregate operands, which take the
  array base type of the other operand.
- INTEGER_VECTOR, BOOLEAN_VECTOR, TIME_VECTOR and REAL_VECTOR support
  aggregates, indexed reads and writes, and element defaults (`'LEFT`) for
  signals and variables.
- An access value is a 32-bit handle in a record. Assigning to an
  access-typed record element writes that element only; before, the
  access-assignment path replaced the whole record.
- Element constraints (VHDL-2008): `T(r)(r2)`, `T(open)(r2)`, `R(e(r))`,
  nested forms, and element constraints carried through a named subtype.
  The HIR subtype keeps a list of constraints, each addressed by a path of
  array steps (`""`) and record element names. They are applied in subtype
  widths, signal layouts, object checks, array element and record member
  selections, aggregates, default values and attribute prefixes. From
  VHDL-2008, an array type definition may have an unbounded element
  subtype.
- Not yet: element constraints that a subprogram formal takes from its
  actual (`r(i)'range`, `'element` inside the subprogram), ports whose
  element constraints come from the actual, and element-constrained
  constants inside protected types.
- VHDL resolution programs always run in the interpreter. The compiled
  engine no longer JIT-compiles them; it rejected the externally filled
  input register.
- nvc issue616 now elaborates. It expects a run-time length error for a
  17-bit `to_signed` value in a 16-bit record element of an unused
  constant, and fsim does not check this.

## Element constraints from actuals, labels and attribute specifications (batch 34)

- An unbounded array formal takes its actual's element constraints as
  well as its index range: the call frame keeps them per formal, and frames
  are specialized by them. `x(i)'range` inside the subprogram is then
  bounded. The type check accepts array attributes of elements of a port or
  subprogram formal, whose bounds come from the actual.
- Element constraints also apply when computing index ranges, constant
  selections, static signal initializers with nested aggregates, and
  element subtypes reached through dynamic indexes and member selections.
- INTEGER_VECTOR, TIME_VECTOR and REAL_VECTOR elements are 32 or 64 bits
  wherever an index range is derived from a width, and their static
  aggregates nest (an array of INTEGER_VECTOR initialized by an
  aggregate). Constant selections of VHDL arrays use the element width,
  not one bit per index. Before, `t(1).x(2) := 8` on an INTEGER_VECTOR
  record element in an array of records did not lower. Variable and
  signal defaults of these vectors inside records are `'LEFT`.
- Attribute specifications (`FSIM-ELAB-VHATTR-016`): an entity of another
  class (subprogram formals accept any object class), an undeclared
  entity, a selected name, an entity named after `others` or `all` for the
  same attribute and class, and an integer value for a floating attribute
  (or the reverse) are rejected. Specifications in entity and
  architecture declarative parts, including processes, are checked.
- A call of an enumeration-indexed table with one character literal per
  dimension (`t('1', '0')`) becomes an indexed name, and character literal
  indices of BIT, CHARACTER and STD_ULOGIC dimensions use their positions.
  Two-dimensional constants with bit or logic elements still do not lower.
- SystemVerilog: a statement label before `begin` or `fork` (`name: begin
  ... end: name`) names the block. A class whose parameter has no default
  gets no default specialization. Such a class is legal while unused, but
  `new` for a variable of a specialized class type (`box #(5) b; b = new;`)
  still constructs the default specialization.

## Tables, case choices, 'SUBTYPE and final procedures (batch 35)

- A multidimensional constant of BIT or STD_ULOGIC elements given by fully
  positional nested aggregates of character literals is folded and indexed
  (`and_table('L', '1')`). Aggregates with `others` or named choices are
  not folded yet.
- A character literal case choice of a BIT selector (`when '0'`) was
  rejected by the domain check (`FSIM-ELAB-VHDLCASE-001`), because the
  literal's own domain differs from BIT's; character literal choices now
  take the selector's type.
- `obj'subtype` as a subtype indication (VHDL-2008) denotes the subtype of
  an earlier visible object, including the entity's ports. An
  unconstrained array object, such as a subprogram formal, gets one
  `obj'range` constraint per dimension, so the call frame's range applies.
  Element constraints that a record formal takes from its actual are not
  carried yet.
- `'LENGTH`, `'LEFT`, `'RIGHT`, `'LOW` and `'HIGH` of a STRING held as a
  runtime string (`variable result : string(1 to size)` in a function) are
  computed from its length and static left bound. A `for` loop over such a
  string's `'RANGE`, and element writes to it, still fail.
- SystemVerilog: `$finish` and `$stop` in a final procedure are legal and
  end the simulation at once (IEEE 1800-2017 9.2.3; before, the parser
  rejected them with `FSIM-SV-SEM-032`). A `$stop` executed by a final
  procedure prints "$stop paused the simulation" like any other `$stop`.
- A function name without actuals is a call wherever a STRING is expected
  (`report color_start;`). STRING record elements in reports (`c1.f`) are
  not supported yet.
- `'LAST_VALUE`, `'DRIVING_VALUE` and `'DELAYED` have their signal's
  subtype, so an aggregate compared with them takes that type.
- BIT_VECTOR and BOOLEAN_VECTOR operands of different lengths are ordered
  lexicographically (`"00" < "000"`); before, they were compared as
  numbers. A string literal operand takes the array type of the other
  operand.
- SystemVerilog: named events declared in generate blocks. An unsupported
  generate-block item made the parser report the same error forever
  without consuming input (ivtest `scoped_events` used 12 GB at compile);
  the generate declaration parser now always advances.

## Analysis checks, STD.ENV imports and TEXTIO TEE and FLUSH (batch 36)

- A procedure call that names no visible subprogram is rejected at
  analysis with `FSIM-ELAB-VHPROC-014`, which names the procedure (IEEE
  1076-2008 10.7). Before, the lowerer gave up silently and the case
  failed later with the generic `FSIM-ELAB-HIR-001`.
- `use std.env.all` (or `use std.env.stop`) makes `stop` and `finish`
  callable by their simple names. Under VHDL-2008 the STD.ENV package has
  no declarations in the design, so a simple name that a use clause
  imports from STD.ENV, and that no declaration overloads, takes its
  selected spelling for the simulator API checks. The STD.ENV directory
  procedures use the same mapping.
- A guarded block's implicit GUARD signal has no sources: a concurrent
  assignment to `guard` in a block without its own GUARD declaration is
  `FSIM-VHDL-SEM-127`. A guard expression made only of integer literals
  and arithmetic is not BOOLEAN (`FSIM-VHDL-SEM-128`).
- The reserved word `all` is not an entity, architecture or package name.
- Unresolved CHARACTER control literal names (`nul`) have type CHARACTER,
  so assigning one to a BIT is a type error. Case and selected-assignment
  choices that name nothing visible are `FSIM-ELAB-VHNAME-002`.
- A selected element name whose object the reference did not select
  (`v.item`) takes its subtype from the prefix object, so assigning an
  integer to a record element of record type is rejected.
- TEXTIO `TEE` (VHDL-2008 16.4) writes the line to the file and to
  OUTPUT and empties it. `FLUSH` (VHDL-2008 5.5.2) flushes an open file
  or OUTPUT; a second file object opened on the same path then reads what
  was written. `READ` and `WRITE`, `TEE` and `FLUSH` count as file
  operations only when their first actual is a file object or line.
  `SREAD`, `JUSTIFY` and reads of STRING values from a line are not
  supported yet.
- A signal initializer that does not fold at elaboration (a function
  call, or a composite constant that the static evaluator cannot read)
  is still rejected with `FSIM-ELAB-HIR-001` ("is not a bounded integral
  value"). VHDL needs these values before the first delta, so a
  SystemVerilog-style initializer process writing at time 0 would add an
  event; about 22 VESTs and nvc cases are blocked.

## Forces, bidirectional connections and strengths (batch 37)

- A procedural `force` keeps its expression applied until the target is
  released or forced again (IEEE 1800-2017 10.6.2). Before, the value was
  forced once, so `force w = v` never followed later changes of `v`.
  Forces now use the procedural-assign machinery: a per-target owner
  signal names the active force, and a driver process re-forces the value
  while it owns the target. A force of one element or slice still shares
  the owner with other forces of the same signal.
- A force overrides a procedural `assign` of the same variable: the
  assignment neither applies nor re-applies while the force is active,
  and takes effect again when the force is released.
- An `inout` port whose actual is a constant bit- or part-select of a net
  (`buffer u(bus[0], ...)`) joins the selected bits through a
  bidirectional switch, as an SV `alias` slice does. Before, the formal
  was a separate net connected by a copy in each direction; that loop
  held an unknown value once both sides had seen one.
- `tran`, `rtran`, `tranif0`, `tranif1`, `rtranif0` and `rtranif1` are
  resolved only by the runtime switch network. Their directional
  assignments used to run too and became drivers, so a terminal's own
  value was fed back to it (a `tran` never returned to `z`). Every switch
  network is solved once at the start of simulation, so supply nets reach
  the network without a driver change. A forced net drives the network
  with its forced value at strong strength. A non-resistive switch passes
  strength unchanged except that supply becomes strong.
- Strength resolution keeps unknown values apart from known ones: an `x`
  driven with unequal 0 and 1 strengths (`assign (supply1, strong0) w =
  x`) is an ambiguous `x`, not the stronger value, and a known value wins
  only when it is stronger than every opposing component. A value that
  passes a switch with an unknown control becomes L or H.
- `%v` (21.2.1.5) prints each bit's strength and value, most significant
  bit first and separated by `_`, using the mnemonics and the two-digit
  ranges of the standard (`St0`, `HiZ`, `67X`, `StL`, `760`). MOS and CMOS
  switches with an unknown control do not produce L or H values yet, and
  a switch delay is not applied.
- Class constructors receive their string arguments (`new("name")`): the
  runtime passed only the packed actuals to the constructor body, so a
  string formal read as empty. `super.new(...)` evaluates string actuals
  as text for a string formal of the base constructor.
- `super.new(...)` in a class compiled separately from its base class
  (the base is in an earlier compilation or a mapped library) is a base
  constructor call; it was resolved as an ordinary method call of `new`
  and failed at run time with "formal has no actual or default".
- A virtual function call through a pure virtual prototype
  (`base_cls h; h.print();` with `pure virtual function void print();`)
  dispatches to the object's override (8.21); before, the call was not
  lowered. A pure virtual task called this way is still not supported.
- A method of an implemented interface class (`courier.deliver()` with
  `interface class Courier`, 8.26) dispatches to the method of the same
  name in the object's class, which the base chain does not reach.
- String-returning class methods (`c.get_name()` used as a string) are
  not supported yet: the class executor and `ClassMethodCall` carry only
  packed results.

## String methods, compound updates, arrays of arrays, record constants and 'VALUE (batch 38)

- A class method that returns a string can be used as a string value
  (`s = c.get();`, `c.get() == "x"`, `$display("%s", c.get())`). The
  result travels to the caller in a trailing hidden string actual
  (`@result-string`), which the runtime copies back like an output string
  argument, so `ClassMethodCall` needed no new result field. A string
  function called from inside another class method still discards its
  result.
- Compound assignments and increments of unpacked array elements selected
  by variable indices, and of multidimensional elements (`a[i] += 1`,
  `m[1][2]++`), run as the ordinary assignment of their normalized value
  when the target has no side effect. A target with a side effect
  (`x[i++] += 2`) still needs a single evaluation and is not supported.
- An element of a multidimensional array whose elements are arrays
  (`m(2, true)`) has the element subtype: each selector consumes one
  dimension. The lowerer and the analysis checks used to strip a single
  dimension. An element of a multidimensional record member read with
  constant indices (`v.f(1, false)`) is a static slice of the member.
- Elements of record constants (`c.f1`, `c.f2(2)`) read the constant's
  initializer, an aggregate given its declared subtype. Before, a record
  constant's elements could not be read at all.
- `T'VALUE` of integer types (whitespace, sign, underscores, based
  literals and exponents) and of enumeration types (case-insensitive
  identifiers, character literals), including BOOLEAN, BIT and
  SEVERITY_LEVEL. `T'VALUE` of CHARACTER, real and physical types is not
  supported yet.
- UVM (partly): `$cast` to a library class no longer keeps the class from
  specializing, so user classes derived from `uvm_component` and its
  subclasses are available; user constructors run after the UVM services
  have initialized the object and component state, and `super.new` stops
  at the UVM library classes; `uvm_report_enabled`,
  `get_report_verbosity_level` and `get_report_action` answer from the
  report policy; `super.*_phase` calls into `uvm_component` are not run.
  The class executor now passes string actuals, evaluates `&&` and `||`,
  unsized based literals and package-qualified enumeration literals. A
  UVM test still stops at `run_test()`, whose library body the class
  executor cannot run (`uvm_init`); the simulation's native test runner is
  not connected to it yet, and the sv-tests UVM cases that pass are
  elaboration checks.
- A shift in a Verilog-2005 or SystemVerilog expression takes the context
  width (IEEE 1364-2005 5.4.1): `{a, b} >> 4` assigned to a wider target
  shifts the widened value. The self-determined width was used for every
  language except SystemVerilog, so Verilog-2005 dropped high bits.
- `$printtimescale` and the stochastic queue tasks (`$q_initialize`,
  `$q_add`, `$q_remove`, `$q_full`, `$q_exam`) are Verilog-2005 tasks as
  well (IEEE 1364-2005 17.3.1, 17.6); they were rejected outside
  SystemVerilog.
- A task or function declared in a package or in `$unit` uses its
  declaring scope's time unit for `$time`, `$stime` and `$realtime`, and
  `$printtimescale` without an argument names that scope (`($unit::)`,
  `(pkg::)`; IEEE 1800-2017 3.14.2, 20.4.1). `$unit` takes the
  compilation-unit `timeunit`, or the `` `timescale `` in effect. A class
  declared in `$unit` still uses the caller's time unit.
- A `return` value converts to the function's declared type like an
  assignment (IEEE 1800-2017 13.4.1): a real returned from an integral
  function rounds to the nearest integer, and an integral value returned
  from a real function becomes real. Both returned the raw bits before.
- Assignment to an element of a VHDL STRING variable (`s(2) := 'x'`),
  which is held as a runtime string, replaces the character at the
  index's offset from the declared left bound. It was rejected.
- A VHDL constant initialized by an `others` aggregate is evaluated with
  its declared subtype as the aggregate's context, and a CHARACTER
  constant fills an array of CHARACTER as its 8-bit code. Arrays of
  CHARACTER other than STRING still cannot be initialized from named
  constants.
- A qualified expression of an array type (`t'(...)`) is no longer
  mistaken for an indexed name when the analysis checks look for an
  array root; only object names are indexed that way, and a slice keeps
  its array type.
- Individual association in procedure calls (IEEE 1076-2008 6.5.7.1):
  `p(1) => a, p(2) => b`, `p.x => a`, `p(1, 2) => a`, `p(1)(2) => a`.
  The parser gathers the associations of one formal into a named
  aggregate actual (`p => (1 => a, 2 => b)`), nested one level per
  selector. An `in` subelement takes the aggregate's value; for `out` and
  `inout` formals the returned value is copied back through the aggregate
  to each named actual. Conversion functions in the formal part
  (`f(b) => x`) and signal-class formals are not supported yet.
- An `out` or `inout` actual that is a record element (`v.f`) now updates
  only that element; the whole record was overwritten with the element
  value before. An element of a multidimensional array with static
  indices (`m(2, 1)`) is accepted as such an actual.
- Expanded names whose prefix is an enclosing process, block, loop or
  subprogram label, or the architecture or entity name (`proc.v`,
  `outer.i`, `arch.s`; IEEE 1076-2008 8.3), select that construct's
  declaration. They were looked up as package members.

## Port conversions, bindings, generics, matching operators and packed elements (batch 39)

- A port actual that is a conversion function call (`f => conv(s)`)
  creates an adapter signal with the formal's materialized type: its
  domain, signedness, integer range, array metadata and default value. An
  array of INTEGER formal failed the boundary checks before (value-domain
  and signedness mismatches), and its elements could not be read through
  the adapter. Arrays of INTEGER are no longer checked as one signed
  integer at a port boundary, also for direct signal actuals.
- A binding indication with a generic or port map (in a configuration or
  a configuration specification) associates the entity's formals itself,
  so the component it binds need not declare the same generics.
- REAL generic actuals that are static (`10.0`, `real(n'high)`) are
  accepted, and a REAL generic is a real operand in arithmetic with other
  real expressions.
- An expanded name prefixed by the entity name must denote a declaration
  of the entity (`ent.sig` for an architecture signal is an error,
  `FSIM-ELAB-VHNAME-014`), as an analysis check.
- Generic subprograms in standard order (`function f generic (n :
  integer) (x : integer) return integer`), with an optional `parameter`
  keyword. The generic clause is moved in front of the subprogram keyword
  before parsing, where the existing generic subprogram support reads it.
- Operator-symbol designators of interface functions (`function "+" (a,
  b : t) return t is <>`) parse; resolving their `is <>` defaults to the
  predefined operators of the actual type is not supported yet.
- The name of a unit of a user physical type used alone (`yd`, `ft`)
  denotes one unit. Predefined TIME units used alone (`us = 1000 ns`) are
  still not supported.
- Matching ordering operators `?<`, `?<=`, `?>`, `?>=` of BIT and
  STD_ULOGIC (IEEE 1076-2008 9.2.3): 'U' when an operand is 'U', 'X' when
  an operand is not 0, 1, L or H, otherwise the order of the 0/1 values.
  The predefined matching operators have the operands' element type (BIT
  or STD_ULOGIC) for overload resolution.
- Overload resolution of procedure calls: a character literal actual
  matches only a character type that contains it (BIT for '0' and '1',
  STD_ULOGIC for its nine values, CHARACTER), never BOOLEAN, an integer
  type or an array; a scalar BIT or STD_ULOGIC actual does not match an
  array formal.
- SystemVerilog: an index of an unpacked array element selects the
  element's packed dimensions (`logic [1:0][3:0] p [0:1]; p[1][0]` is a
  4-bit element, `p[1][1][2]` a bit). The first packed dimension was
  dropped for the unpacked index, so `p[1][0]` read and wrote one bit.
- The VUnit stand-in's protected functions now each consist of a single
  return statement (their state changes moved to protected procedures), so
  testbenches that loop with `while test_suite loop ... run(...)` run.
- Variables of the predefined VHDL-2008 vectors (`INTEGER_VECTOR`,
  `REAL_VECTOR`, `TIME_VECTOR`, `BOOLEAN_VECTOR`) without an initializer
  have storage: they have no HIR type definition, so their index
  constraints now mark them as composite storage, and `REAL_VECTOR` has
  64-bit elements. Wider than 64 bits, they were rejected before.
- A conversion-function adapter starts with the formal type's default
  value (each element's `'LEFT`) until the conversion runs. The LRM
  computes the initial effective value through the conversion function;
  fsim does not yet, so a process that reads the formal at time zero sees
  the default.

## Package instances, blocks and literal overloads (batch 40)

- A design-unit package instantiation (`package p is new work.g generic
  map (...)`, IEEE 1076-2008 4.9) whose generic package is declared in the
  same design file is expanded by the parser into an ordinary package and
  body named `p`: a constant generic becomes a constant declaration with
  its actual (or default), a type generic a subtype of its actual, and a
  subprogram generic a wrapper subprogram that calls its actual. A
  library-qualified subprogram actual (`work.q.f`) adds `use work.q.all`
  to the expanded package, because fsim does not yet resolve
  library-qualified calls without a use clause. Interface package
  generics, `generic map (<>)` and templates in other design files (such as
  `ieee.fixed_generic_pkg`) still use the declaration path, which does not
  support them.
- Package instantiations inside package declarative regions parse into
  local package instances.
- Procedure overload resolution: an abstract literal without a unit is
  not of TIME (`check_equal(17, 17)` no longer also matches the TIME
  overload); folded time literals keep their TIME type.
- `label : name;` inside a block or generate body instantiates a declared
  component without maps (it was taken as a procedure call).
- Configuration specifications in block declarative parts are applied to
  the block's instances, and `use open` leaves a component instance
  unbound (IEEE 1076-2008 7.3.2.2); before, `open` selected the default
  binding.
- Analysis checks: a label, architecture name or entity name used as a
  generic or port map actual is rejected (`FSIM-ELAB-VHNAME-015`), and a
  nested block configuration must name a block or generate statement of
  the enclosing block (`FSIM-FE-VHCONFIG-001`). Architectures that
  instantiate other units are not elaborated at compile time, so their
  name checks (`VHNAME-002`, `-004`, `-015`) now run on their own at
  compile.

## Undeclared identifiers and VHDL analysis checks (batch 41)

- An undeclared simple identifier is an error (`FSIM-SV-SEM-411`) unless
  its context declares an implicit net: a port or terminal connection or
  a continuous-assignment target (IEEE 1364-2005 4.5, IEEE 1800-2017 6.10).
  The contexts that made batch 23 withdraw the check are handled
  separately:
  - system task statement arguments may name scopes (`$dumpvars(1, top)`,
    `$printtimescale(top)`), so they keep the old implicit-net behaviour;
  - `obj.randomize(v)` lists and `with` constraints, out-of-block
    constraints, and out-of-block method bodies (`C::m`) name class
    members, so their references are dropped;
  - specify blocks keep implicit nets, and their terminals are checked by
    the specify elaboration;
  - `matches` pattern variables and `let` formals are names of the item
    and the `let` body;
  - an identifier in an associative-array dimension (`[key_t]`) is an
    index type; specparams are declarations;
  - event controls keep implicit nets, so `@seq` on a named sequence still
    elaborates as before;
  - `bind` actuals resolve in the target scope;
  - a virtual interface initializer is checked when it is bound.
  `new` and `$` (an unbounded range end) are never identifiers. `$` in an
  `inside` range now leaves that end unbounded (11.4.13).
- Before SystemVerilog:
  - a gate or switch primitive's output or bidirectional terminal must be
    a net (`FSIM-SV-SEM-412`, IEEE 1364-2005 7.1);
  - a concatenation cannot hold an unsized constant (`FSIM-SV-SEM-413`,
    5.1.14);
  - a non-ANSI port and its data declaration have identical ranges, so a
    scalar port cannot become a vector (12.3.3).
- Every port named in a non-ANSI port list is declared in the body
  (`FSIM-SV-SEM-414`); `$signed` and `$unsigned` of a real literal are
  rejected (`FSIM-SV-SEM-415`).
- VHDL analysis checks, mostly from the VESTs `analyzer_failure` cases:
  - a case choice that names a variable or signal (`VHDLCASE-011`);
  - a procedure called in an expression (`VHCALL-004`);
  - a loop range with REAL, TIME or physical-unit bounds, or real
    arithmetic (`VHLOOP-001`);
  - a type definition range that reads a port, signal, variable or
    generic (`VHRANGE-004`). `type T is range ...` is kept as a subtype
    declaration of a new semantic type, which tells it from `subtype S is
    integer range ...`;
  - a type mark as a range bound (`VHRANGE-005`);
  - index constraints whose bounds are not of the index type, an
    anonymous enumeration range with literals of two visible types, and
    NATURAL- or POSITIVE-indexed array types with out-of-range bounds. An
    anonymous index range carries a placeholder INTEGER index subtype
    whose span is its left bound, which identifies it;
  - a physical unit whose position lies outside its type's range;
  - `'0' = '0'` (BIT or CHARACTER, `VHOPER-003`);
  - an alias with a subtype indication naming a type (`VHALIAS-004`);
  - a loop parameter used after its loop;
  - a local of another unit's subprogram, which is no longer treated as
    possibly visible;
  - an attribute specification before its entity's declaration;
  - duplicate and out-of-range integer choices of a one-dimensional
    aggregate;
  - a pre-2008 port actual indexed by a signal (`VHPORT-005`);
  - a procedure declared without a body in its region when a nested block
    has a body of the same name;
  - an undeclared name in a waveform delay.

  Name-independent codes (`VHCOMP-016`, `VHCALL-004`, `VHDLCASE-011`,
  `VHPORT-005`) are also reported for architectures that instantiate
  other units.
- An unresolved VHDL INTEGER signal with two drivers is reported
  (`FSIM-ELAB-DRV-001`); the exemption for Verilog `integer` variables no
  longer covers VHDL signals.
- An unconstrained array constant takes its length from its value: its
  width was the element width, so only `c(0)` lowered. Its index range
  starts at the index subtype's left bound.
- Interface members by hierarchical name:
  - a concurrent assertion clocked by an interface member
    (`@(posedge dif.clk)`) takes that member as its clock;
  - assertions may name instance members;
  - a name such as `dif.data` that is not a local binding resolves as a
    hierarchical signal (retried once later instances exist), also as a
    task output actual;
  - a virtual interface held in a class property is read from the
    property.
- A selected name whose prefix is a block, process or generate label of
  the architecture is not an expanded package name; an indexed name with
  a scalar prefix is rejected (`VHARRAYSEL-005`).
- A string literal or positional aggregate actual of an unconstrained
  array formal has the index range of the formal's index subtype.

## Tagged unions, guarded events and VHDL predefined operations (batch 42)

- `@(e iff g) S` waits for `e` until `g` holds, then runs `S` (IEEE
  1800-2017 9.4.2). A control of one event lowers to `do @(e); while
  (!g);`. Each event of a control of several may carry its own guard
  (`@(posedge clk iff en or posedge rst)`); the wake tests the guard of the
  event that fired (9.4.2.3; `fsim.compliance.sv2017_event`, section sv_event_iff_guards_ab4). A process whose
  events are plain scalar signals keeps its static edge sensitivity; its body
  begins by finding which events fired (`SignalEvent`, `SignalLastValue`) and
  testing their guards. Gate note: `@(posedge a or negedge b iff g)` now binds
  `g` to `negedge b` only (9.4.2 grammar); it used to guard the whole control.
- `if (e matches p) s1 else s2` is parsed as `case (e) matches p: s1;
  default: s2; endcase` with generated tokens (12.6.2). Pattern variables
  are procedural names of the item, so they are not undeclared
  identifiers.
- A tagged union `void` member is a one-bit placeholder; `tagged X`
  without a value stores only the tag. Reading a member other than the
  current tag asserts with severity error (11.9).
- `disable soft v` lowers to a call `@disable-soft` that drops the soft
  constraints on `v` from the solver (18.5.14.2).
- Compilation-unit checks: duplicate generate or block names (`SEM-416`),
  attribute values that are not constant (`SEM-417`; FSM pragma names
  are exempt), and `$unit` typedefs naming undefined types (`SEM-418`).
  The typedef check runs only when the unit imports nothing but `std`, so
  names from other packages are not falsely reported.
- VHDL MINIMUM and MAXIMUM (1076-2008 5.3.2.4) are lowered when no
  user-visible function of that name exists: two scalars through a
  compare-and-select, or a reduction over the elements of a
  one-dimensional array. A null array gives the element type's HIGH
  (MINIMUM) or LOW (MAXIMUM). Two array operands (lexicographic order)
  are not yet supported (nvc `predef2`).
- TO_STRING (5.7): REAL with DIGITS or a printf FORMAT, TIME with UNIT
  (the fraction is written to 15 significant digits, like a REAL image),
  user physical types (value in the primary unit), and arrays of
  character-enumeration literals (each element's character).
- A string literal of an array of a character enumeration holds each
  character's position; without a contextual type it uses the one
  encoding all such array types of the unit agree on.
- `?=` gives `'X'` when an element pair holds a metavalue and none
  differs (9.2.3); the interpreter, word kernel and JIT agree.
- A logical operator with one BIT or STD_ULOGIC operand and one array
  operand replicates the scalar across the array (9.2.2).
- An array whose element is a constrained STRING subtype is valid before
  VHDL-2008. Its elements are packed CHARACTER positions; reading one as a
  STRING formats those bytes, and a static concatenation of literals in
  that context is folded to the bytes.
- Timeout order (14.7.5.3): a VHDL process resuming from `wait for` is
  queued from the update phase of its time, after that time's driver
  updates, with the processes they wake. It used to resume first, so it
  read the old values.
- A sec, min or hr design time resolution is accepted by the VPI time
  profile.

## Pull primitives, empty items and escaped identifiers (batch 43)

- `pullup (x)` is a strength only when `x` is a strength keyword
  (`strong1`, `pull0`, `highz1`, ...); otherwise it is an unnamed instance
  with terminal `x`.
- Escaped identifiers: the lexer keeps a Verilog escaped identifier up to
  the next white space. Before parsing, an escaped identifier whose
  remaining characters form a simple identifier that is not a keyword of
  the active keyword set is rewritten to that identifier, so `\abc` and
  `abc` are one name and `\begin` stays an identifier.
- Composed class constraints are validated in a second pass over the
  classes, and a selected constraint owned by a class outside the HIR being
  validated (a catalog projection holds one class) is not checked there.
- File reads from a SystemVerilog process on a handle not opened for
  reading return EOF and set the handle's error; VHDL keeps the error.
- Structure-typed parameters: procedural reads lower the assignment pattern
  that gives the value (the override's actual when there is one, following
  names of other typed parameters) with the parameter's resolved type; a
  member select `P.m` extracts that member's bits. Constant evaluation
  (localparams and widths) still treats keyed patterns as unknown.
- Real specparams carry an `svscalar-v1` identity; integral ones are
  unchanged.

## Run-time delays, whole arrays, disable and keyed parameters (batch 44)

- A continuous assignment or gate whose rise, fall or turn-off delay is not
  constant lowers to `WriteDelayed` with optional `fall` and `turnoff`
  `WaitFor`s; each part is a constant or a run-time value, and the
  interpreter selects among them like a constant `TransitionDelays`.
- A continuous or nonblocking assignment of a whole unpacked array copies
  the container. `WriteContainerObject.nonblocking` publishes the value in
  the NBA region, in the interpreter and the compiled executor alike.
  Reading a whole container records a dependency on its bridge signals, so
  `always_comb` and continuous assignments wake when an element changes.
- A SystemVerilog unpacked subarray read through an unknown or
  out-of-range index branches past the copy and yields the default value
  (7.4.6) instead of failing the range check.
- Disable across processes (9.6.2): the elaborator collects the last name
  component of every disable target. Named blocks, named forks and task
  bodies with such a name are delimited by `block_entry`/`block_exit` debug
  points that carry their hierarchical name (instance path and enclosing
  named scopes). A disable that names no enclosing block emits
  `DisableBlock` with candidate names, most local first; the runtime finds
  the live processes inside the first matching interval, kills their fork
  children started there and resumes them at the block's end. A process
  that already has a pending wake (a delay) resumes at the end when that
  wake runs rather than at once, because process wakes cannot be
  cancelled.
- A target the design declares nowhere (no block, fork or task of that
  name) is still `FSIM-ELAB-SVDISABLE-001`.
- Container declaration initializers: an unpacked concatenation lists the
  elements of each dimension of a fixed array; `new[n]` and `new[n](init)`
  with a constant size give a dynamic array of that size; a string literal
  fills an unpacked array of bytes right-justified, as the packed value it
  denotes (5.9).
- Structure parameters in constant contexts: both constant evaluators lay
  out an assignment pattern keyed by member names (`@key` choices) and
  `default:` for a packed structure type, and `P.m` selects the member's
  bits from the parameter's actual or initializer. Widths such as
  `logic [cfg.a-1:0]` and typedefs in interfaces parameterized by such
  structures now resolve.

## Queues, ports, modport expressions and loop forms (batch 45)

- `$` in a queue index is the queue's last index: while an element index
  that mentions `$` is lowered, `hir_queue_last_index_` holds `size - 1`
  and a `$` name reads it.
- Queue methods follow 7.10.2: `delete(i)` and `insert(i, v)` with an
  unknown, negative or out-of-range index do nothing, `pop_front` and
  `pop_back` of an empty queue return the default value, and a write one
  past the last element appends (other out-of-range writes to a queue or
  dynamic array are ignored). The interpreter and the compiled executor
  agree.
- An output port connected to a concatenation of variables or nets writes
  each operand its bits through `Extract`.
- `%h` and `%o` print a digit with some x bits as `X` and, failing that,
  with some z bits as `Z` (21.2.1.3).
- A sensitivity list entry that is a constant (a literal, parameter or
  enumeration literal) adds no event; another non-signal expression mixed
  with other entries waits on every signal it reads.
- ANSI port defaults are kept as the port's default value
  (`FSIM-SV-UNSUPPORTED-010` is retired), and a generated variable's
  initializer becomes a time-zero initial assignment like a module
  variable's (`FSIM-SV-UNSUPPORTED-011` is retired).
- For loops: further initializers (`int i = 0, j = 10`) are declared in a
  block around the loop, and the step may be any assignment, increment or
  compound assignment of any variable (`{a, b} = ...`, `i <<= 1`).
- `foreach` skips an empty index position of a fixed-size array, and a
  bracket group before the last one selects the collection
  (`foreach (q[i][j])`).
- Modport expressions `.alias(signal)` name an interface signal by a
  port-visible alias, and an actual may select a modport of an interface
  instance (`.port(bus.mp)`); only a plain signal is supported as the
  expression.
- `@(edge vif.member)` waits on that member of the instance the handle
  names when the wait begins; it is resolved in the retry pass, after the
  interface instances exist.
- `$fscanf`/`$sscanf` into a selected target (`v[i]`, `x[7:0]`) scan into
  a copy of its value written back afterwards; before, the whole variable
  was written.
- Elaboration severity tasks (`$info`, `$warning`, `$error`, `$fatal`) are
  module and generate items; an empty generate item `;` is accepted.
- A label may precede an immediate assertion; attribute instances may
  precede a statement; `this.super` is `super`; `(min:typ:max)` takes the
  typical value; a backslash before a newline continues a string literal;
  `{a, b}[i]` selects from a concatenation.
- A clocking drive `cb.v <= ##n e` is rewritten as a forked
  `repeat (n) @(cb)` followed by the drive; `##0` drives as a plain
  clocking drive. The value is evaluated when the drive happens.

## Interface arrays, interface port parameters, seeded random and time-zero order (batch 46)

- An instance array may have several unpacked dimensions
  (`ifc grid[2][3]()`): the parser keeps every range but the last in
  `outer_array_ranges`, the worklist expands each combination of outer and
  inner indices, and interface handles, child paths and port suffixes carry
  every index (`grid[1][2]`).
- A non-ANSI port declared in the body as `Iface.mp port;` is an interface
  port restricted to that modport (25.5); the plain form `Iface port;`
  keeps its existing meaning.
- A modport may name an import or export callable declared later in the
  interface; the parser resolves the pending names at `endinterface`.
- `process::self()`, `status()` and the `process::state` constants
  (`FINISHED`, `RUNNING`, `WAITING`, `SUSPENDED`, `KILLED`) lower in module
  processes. The process class has only the methods 9.7 declares: a
  `completed` member is an error.
- A queue slice `q[a:b]` is copied element by element into the target
  queue; string queues support `push_back`, `push_front`, `pop_front` and
  `pop_back`.
- An array pattern may name element indexes (`'{2: v, default: d}`) and
  may hold string literals that pack right-justified into the elements.
- `force` and `release` accept a hierarchical target.
- A specparam is also a local parameter of the module, so expressions
  outside the specify block may read it (6.20.5).
- The parameters of the interface instance bound to an interface port are
  hierarchy identities of the child's specialization (`port.PARAM`), so
  local parameters, types and generate conditions may depend on them
  (25.10). Generic `interface` ports work the same way.
- A static class function called as a statement outside a class body is
  an expression statement whose result is discarded (13.4.1), like the
  instance method form.
- `$random(seed)` is `rtl_dist_uniform(seed, INT_MIN, INT_MAX)`; the
  Annex N `uniform` helper now takes the mantissa from the seed's high 23
  bits (`seed >> 9`), which changes every `$dist_*` value to match other
  simulators.
- At time zero, a SystemVerilog process with no static sensitivity and no
  event wait (an `initial` block that only waits on time) starts one delta
  after the other processes, so continuous assignments and event-driven
  procedures settle before it reads them. Declaration initializers still
  run first (6.8). The order within the active region is unspecified
  (4.7), so this is a choice, not a correction.
- `` `include `` accepts an absolute path to an existing file (`/dev/null`),
  and the corpus runner adds the ivtest root to the include path.

## Class-scoped types, process handles, floating inputs and out-of-range writes (batch 47)

- A type named through a class scope (`C#(T)::item_t`, or an alias of a
  specialization) is specialized with the selection's actuals wherever a
  declaration uses it: module and process variables, generate bodies,
  statement declarations, method arguments and return types. Type aliases
  are looked up through bases, extended interface classes and implemented
  interface classes, nearest first.
- A method call on an interface class handle finds prototypes in every
  interface class it extends, not only the first (8.26.3). Multiple
  interface-class inheritance is accepted from IEEE 1800-2012.
- A typed constructor call accepts named arguments
  (`C#(8)::new(.start(2))`, 8.8).
- `process::self().srandom(7)` and other process methods apply to a
  computed receiver (`process::self()` or an indexed handle), and
  `p.status` works in name form (9.7). A process method applies only to a
  receiver whose type is the process class. `x.y.constraint_mode(0)` and
  `rand_mode` called as statements are expression statements.
- A net-typed input port that is not connected starts at `z`, or at its
  pull value under `` `unconnected_drive `` (23.3.3).
- Writes to a part select that lies partly or wholly outside the target
  write only the bits inside it; a dynamic slice that misses entirely is a
  no-op (11.5.1). A run-time bit index into an array element
  (`grid[row][column] = 1`) writes that bit only.
- A blocking assignment with an intra-assignment delay may target an array
  element; the right-hand side is captured before the delay.
- `int values[] = new[n];` sizes a local dynamic array at its declaration
  (7.5.1). A constant associative array may have a keyed pattern
  initializer.
- An unpacked structure pattern may key members by type
  (`'{default: 0, int: 7}`, 10.9.2).
- The `$left`, `$right`, `$low`, `$high`, `$increment` and `$size` queries
  accept a dimension number beyond the unpacked rank, which selects a
  packed dimension (20.7). Multidimensional packed `logic`/`bit`/`reg`
  types have the product of their extents as their width.
- An `int` or `integer` parameter may be `$` (unbounded); other types still
  raise `FSIM-ELAB-SVCONST-001`.
- A specparam is a local parameter of the module; an overridable
  parameter whose value names a specparam is `FSIM-SV-SEM-419` (6.20.5). A
  specparam may have a packed range, and `+=>`/`-=>` polarity paths parse.
- A named event passed to a non-event formal is `FSIM-ELAB-SVEVENT-011`.
- Radix formats (`%h`, `%b`, ...) of a string variable print it as `%s`.
- Hierarchical event triggers (`-> top.u.e`) reach the bound event.
- `` `pragma protect `` without a keyword is accepted and ignored.
- A nettype whose nets cannot be resolved raises `FSIM-ELAB-SVNETTYPE-004`
  only when a net of that type is declared, not at the nettype
  declaration.
- The time-zero late start from batch 46 is narrowed: it applies only to a
  process with no static sensitivity and no event wait that reads a signal
  still settling (a resolved net, or one driven by a process with static
  sensitivity or by a port connection).
- A missing coverage database is an empty load.

## Nested containers, package arrays, out-of-range selects and instance-array slices (batch 48)

- An element of a nested container (`q[i][j]` of `int q[$][2]`, `d[k][m]`
  of `int d[int][int]`) is read by reading each enclosing level's element
  container, and written by updating the leaf container and writing each
  level back. A read through an index outside a nested dynamic array or
  queue yields the default element container (7.4.6). An element of a
  nested container is itself a typed container for queries such as
  `$size(rows[0])`.
- A package unpacked-array variable or localparam is one design-global
  container object, materialized on first use, so modules read and write
  it with run-time indices (26.3).
- A constant bit-select outside the declared range reads X (0 for a
  two-state value); a constant part-select partly or wholly outside the
  range reads X for the bits outside it (11.5.1).
- `$bits`, `$size`, `$left`, `$right`, `$low` and `$high` of a fixed-shape
  operand are constants, so they may appear in constant selects
  (`id[$bits(id_t)-1]`). The queries accept a string (indexed from 0, its
  length at run time) and a packed element of a container
  (`$size(darr[0])`). In parameter overrides, `$bits` of a typedef name or
  of a variable is its packed width (`.W($bits(state_t))`); an untyped
  parameter keeps the width of its value.
- A member of a package structure variable (`P::s.x[N]`) is selected like
  a local one; the index is evaluated in the scope of use.
- `super.x` reads the base class's property when the derived class
  declares a property of the same name (8.15).
- Enumeration methods without parentheses accept a package-qualified
  receiver (`P::e.first`), and a method result may be the receiver of
  another (`e.next(1).next(1)`).
- A variable declared in a `for` header has its declared type; it was
  always `int`, so enumeration methods of an enumeration loop variable
  failed (12.7.1).
- An `if` condition that calls a user function is evaluated at run time,
  so the function's output arguments and other writes take effect (13.4).
  An output argument may be a virtual interface member (`f(vif.data)`).
- A `real` task or function output copied to an integral actual converts
  as an assignment does (6.12.2).
- A constant function reads its own name as its result variable inside
  its body, in loops and conditions (13.4.1).
- Each instance of an instance array connects to its own slice of an
  actual as wide as all the instances' ports, the leftmost instance to the
  most significant bits (23.3.3.5).
- A block-local variable whose typedef is a dynamic array, queue or
  associative array is a container.
- An interface class extending interface classes that both declare a type
  parameter of the same name must redeclare it
  (`FSIM-SV-CLASS-INHERIT-013`, 8.26.6.2).

## Binds, instance callables, array rows, randomization limits and preprocessing (batch 49)

- A `bind` directive in a compilation unit (outside any module) applies
  throughout the design; such directives were ignored. A bound instance
  array has one occurrence per element (23.11).
- A function or task of another module instance (`u.f()`,
  `a.u[0].f()`) reads that instance's parameter values, not the defaults
  of its module (23.8).
- A row of a multidimensional unpacked array may be assigned from another
  row (`d[0] = d[1]`), from an assignment pattern (`d[j] = '{...}`) or
  from a conditional between patterns, each alternative taking the row's
  type (7.6, 10.9.1).
- A `$display` in a constant function call is ignored; severity tasks are
  reported (13.4.3). A `case` in a constant function compares unsigned at
  the widest operand's width when any operand is unsigned, each operand
  zero-extended from its own width (12.5).
- Class `randomize()` enumerates at most 2^22 values per random property;
  a wider property that no constraint references is drawn uniformly
  without enumeration (18.5). A constrained wide property still fails to
  randomize (the solver enumerates domains).
- Arguments of value-formatting system tasks (`$display`, `$fwrite`, ...)
  are checked for undeclared identifiers (`FSIM-SV-SEM-411`); tasks that
  take a scope (`$dumpvars`, `$printtimescale`, ...) are not.
- A part-select of a bit-select, or of an undeclared name, is rejected
  rather than read as X; constant out-of-range selects of declared objects
  and unpacked-array elements still read X (11.5.1).
- `$bits` of a member selection, of a structure, or of a typedef taken
  from an interface-instance array element is left to the lowering, which
  knows the instance's specialization; the constant evaluator only sizes
  simple typedefs and objects when its own evaluation fails.
- An `` `include `` produced by a macro expansion is processed where the
  expansion is emitted (22.4).
- `fsim compile --preprocess-only` runs the Verilog preprocessor and stops;
  the corpus runner uses it for sv-tests marked `:type: preprocessing`,
  which the sv-tests harness only preprocesses.
- A virtual task call dispatches on the object's class: each derived class
  that overrides the task is tested with a checked cast, deepest first,
  before the declared class's body runs (8.20).
- Real and integral values convert where an assignment would convert
  them (6.12.2): the alternatives of `?:` when either is real (an unknown
  condition gives their common value, or 0.0 when they differ, 11.4.11);
  the items of assignment patterns for arrays, unpacked and packed
  structures (10.9); input and output port connections (23.3.3.7); task
  and function arguments copied in and out (13.5); compound assignments
  `x op= r` to an integral `x` (11.4.1); and `++`/`--` of a real used as
  an expression value, which steps by 1.0 (11.4.2). `real inside {...}`
  compares as real (11.4.13).
- A power with a negative exponent of an unsigned power path gives 1 for
  a base of 1, x (or 0 for two-state) for 0, and 0 otherwise (11.4.3).
- A compound assignment to an unsigned target zero-extends a signed
  operand; the operands are signed only when both are (11.8.1).
- A `time` operand is a 64-bit unsigned integral: bitwise and remainder
  operators accept it and arithmetic wraps (6.11).
- An untyped parameter takes the width, signedness and real-ness of its
  override value (6.20.2), including through `$left`/`$right`/`$high`/
  `$low`, and an instance's overridden values are visible to functions
  called through it.
- A type parameter or typedef bound to `real` or `shortreal` gives its
  objects real semantics (6.20.3). A typedef of `string` declares a
  string (6.18), also as `pkg::name`; forward typedefs of `string` are
  not yet resolved this way.
- `$monitor` honours `%v` and prints strength names (21.2.1.5).
- A string formal of a class method passed on to another method keeps its
  text; a string concatenation initializes a class property (11.4.12.2).
- A nested class or type alias inherited from a base class resolves in a
  derived class (8.13); a task of a constant-indexed instance-array
  element (`u[1].t()`) is called through that instance (23.8).
- An unpacked array of an interface is reachable through a virtual
  interface or interface port (25.9), and a local dynamic array or queue
  may be initialized by a concatenation (7.5.1, 7.10.4).
- A module-level `mailbox` or `semaphore` initialized by `new` is
  constructed before the module's processes start, like a class handle
  (15.3, 15.4).
- `~ |a`, `~ &a` and `~ ^a` (with a space) are rejected
  (`FSIM-SV-PARSE-392`): a unary operator takes a primary (A.8.3).
- The corpus runner marks cases that need other simulators' extensions
  (Verilator `$c`, Verilator non-standard checks, Icarus-only system
  tasks or gold output containing Icarus warnings) as skipped with the
  reason.

## Class functions and constructors in SimIR, interval randomization (batch 50)

- Class functions and constructors are lowered as SimIR subroutines with
  `this` in a receiver register, as class tasks were. A virtual method
  (declared virtual in its class or a base, 8.20) dispatches on the
  object's class through checked casts, most derived first; `super.` calls
  and non-virtual methods call the named body. Static class functions are
  lowered the same way without a receiver. A process whose class function
  bodies cannot all be lowered (or that reports errors while lowering them)
  is lowered again with those calls left to the runtime interpreter.
- `new` allocates the object with its literal property defaults and runs
  the constructor chain in the process: the explicit `super.new(...)` call
  or an implicit one, then the class's other property initializers, then
  the rest of the body (8.7). Omitted positional constructor arguments take
  their defaults (`new(5, , "x")`). Classes with parameters or UVM bases
  keep the runtime constructor.
- Class properties that are unpacked arrays, queues or associative arrays
  of values are stored per object (`ClassPropertyContainerRead`/`Write`).
  A class function or constructor body caches them in container registers,
  storing them back before calls and at exit, so the ordinary container
  operations work on them.
- A void class function called as a statement runs like a task; a method
  called by its simple name inside another method runs on `this`.
- Class `randomize()` and `std::randomize()` bound 17- to 64-bit random
  variables by the comparisons with constants in their hard constraints
  (combined with `&&`, `||` and `!`) and enumerate up to 4096 values or
  sample 512, plus the values each soft constraint prefers (18.5). Verilator
  cases gated on its solver now run.
- A constant expression whose operator is context-determined is evaluated
  at the context width (`1'b1 << 3` in an 8-bit context is 8, 11.6.1).
- `%m` includes the enclosing named blocks (21.2.1.6).
- Randomization: a random enumerated property takes only its enumeration's
  values, and an enumeration literal in a constraint is a constant of that
  type (18.4, 6.19); a property listed in `randomize(v)` is random for that
  call even when not declared `rand` (18.11); an unqualified `randomize()`
  or `c.constraint_mode(0)` in a method acts on `this` (18.6.1, 18.8); a
  `dist` item without a weight has weight `:= 1` (18.5.4); a constraint
  `foreach (a[i, j])` iterates both dimensions (18.5.8.1).
- Real arithmetic is IEEE 754: division by zero and overflow give
  infinities or NaN; x and z bits convert to zero in a real; a real
  converted to an integer keeps its low 64 bits (6.12, 6.12.2). `%d` of a
  real prints the rounded integer (21.2.1.3).
- File I/O: `$fopen` returns 0 when a file under the project root cannot be
  opened (a name outside the root is still an error); a zero, closed or
  unknown descriptor reads end of file and writes nothing;
  `0x80000001`/`0x80000002` are STDOUT/STDERR and `$fopen` descriptors
  start at 3; a closed multichannel descriptor bit can be opened again
  (21.3.1). An ivtest `diff=` entry compares the file the test writes.
- Writes through an unknown or out-of-range fixed-array index, and string
  reads and writes out of range, do nothing (reads give 0 or the default)
  (7.4.6, 6.16). An unknown delay is zero; a negative integral delay is
  read as an unsigned time (9.4.1).
- Copy-out to a two-state actual turns x and z into 0, and a signed formal
  extends to a wider actual by its sign (13.3, 6.11.2).
- Parsing: `$stop`/`$finish` in functions; any assignment operator as a
  genvar step (27.4); a null generate item `;` in Verilog too; repeated
  `timeunit`/`timeprecision` that match the earlier ones (3.14.2.2), and
  a prior `` `timescale `` taking precedence over a compilation-unit
  `timeunit` for a module (3.14.2.3); `#1 'h5`, `#100'b0` and `#(32'hf0)`
  delays (A.2.2.3); `const`, `var` and `virtual` interface types in block
  declarations (A.2.8); parameter ports of unpacked array type without a
  default (6.20.1).
- Parameters with only a signing (`parameter signed p = 4'd15`) take the
  value's range with that signing (6.20.2); declared ranges written with
  parameters (`[base+15:base]`, base negative) give the right select
  offsets; an unsized fill literal on an input port fills its width
  (5.7.1); a nested class reads its enclosing class's static properties
  (8.23); an increment inside a constant function updates its variable
  (11.4.2).

## Package bodies that disagree with the standard's own text (BD2 E2)

fsim implements the IEEE fixed/float, Synopsys and VITAL subprograms natively
and audits them against the package bodies (the formal definition of the
semantics). Where a body contradicts the prose of its own standard, the owner
ruled per case (11-21), using Vivado xsim as the tie-breaker:

- `float_generic_pkg.Finite(x)` (IEEE 1076-2019 G.5.4.4 says "TRUE if x is not
  positive or negative infinity"): the body (float_generic_pkg-body.vhdl
  :4905-4916) returns TRUE only when x is +inf or -inf. fsim follows the body,
  as xsim does: `finite(3.0) = FALSE`.
- `VitalPathDelay` with no enabled path (IEEE 1076.4-2000): the prose says
  `IgnoreDefaultDelay => TRUE` selects TIME'HIGH (the output is not driven);
  the printed VITAL_Timing body uses `DefaultDelay` when it is TRUE. fsim
  follows the prose, as xsim does.
- Vector `VitalSetupHoldCheck` (IEEE 1076.4-2000): the printed body never
  sets `TimingData.HoldEn`, so its hold check would never fire. fsim runs the
  hold check, as xsim does.
- Concurrent `VitalMUX4`, `VitalMUX8` and `VitalMUX` (IEEE 1076.4-2000
  13.4): in the printed body the `ELSE` of the all-zero-delay test belongs to
  the wrong `IF`, so a mux whose select delays are all zero while its data
  delays are not would never drive `q` (xsim does exactly that: `q` stays
  'U'). The owner ruled for the evident intent: fsim runs the ordinary
  schedule model with the data delays (fixture e2_audit_vital_26). This is
  the one listed case where fsim differs from xsim.

## Generic type actuals, record scalar elements and generic subprogram bodies (BD2 fbc)

- The actual of a formal generic type is a subtype indication like any other
  (IEEE 1076-2008 6.5.7.2): an index constraint after the mark of an array
  subtype that is already index constrained (`word_t(1 downto 0)` with
  `word_t` = `bit_vector(3 downto 0)`), or after a scalar type mark, is
  FSIM-VHDL-TYPE-006 at analysis (5.3.2.2, 6.3) for entity, component,
  block, binding-indication, package and subprogram instantiations alike.
  Entity and component instantiations reported it only at elaboration
  (FSIM-ELAB-VHSUBTYPE-004) before, package and subprogram instantiations
  not at all. Vivado xsim 2025.2.1 rejects all four (VRFC 10-2904).
- A record element of type REAL or of a STANDARD enumeration type
  (SEVERITY_LEVEL, FILE_OPEN_KIND, ...) has that scalar subtype, not an index
  range: `r.x'subtype'high` = REAL'HIGH, `r.s'subtype'high` = FAILURE
  (5.2.2, 5.2.5, 16.2), as xsim prints.
- An uninstantiated subprogram declared and then completed by its body in
  the same declarative part (an architecture, a package body) is one
  uninstantiated subprogram (4.2.1, 4.10); a subprogram instantiation names
  it (4.4) instead of reporting FSIM-VHDL-NAME-002. xsim analyzes it but does
  not elaborate generic subprograms (XSIM 43-4187); the values of the fixture
  are derived from the LRM.
## Generic-mapped packages as elaborated, null ranges and access formals (BD2 E5 W3)

- A generic-mapped package (IEEE 1076-2008 4.9) is checked when the design is
  elaborated (14.2, 14.4.1) under its actuals, by the rules elaboration
  applies to an architecture with its generics: the declaration copy and the
  copy of the uninstantiated package's body of each design-unit package
  instance, and of each package instantiation declared in a package
  declaration or body (one declared in an architecture is checked with the
  architecture). A declaration the actuals make illegal (an index outside
  the index range, `FSIM-ELAB-VHARRAYSEL-003`; a constant value outside its
  subtype, `FSIM-ELAB-VHRANGE-003`; a division by a zero actual,
  `FSIM-ELAB-VHOPER-002`) is an elaboration error; before, it was accepted
  and failed, or not, at run time. Vivado xsim reports the same errors at
  elaboration. The instances checked are those of the design units loaded
  for the elaboration (the dependency closure of the top-level units' source
  files), like the packages fsim elaborates; the uninstantiated package is
  checked in each instance's copy, and its own analysis leaves out what
  needs a generic value.
- A range constraint that defines a null range is compatible with any
  subtype of its type (5.2.1): `subtype a is natural range 0 to -1` and
  `subtype s is byte range 300 to 5` are legal and keep their bounds
  ('LEFT 0, 'RIGHT -1). Before, `FSIM-ELAB-VHSUBTYPE-002` rejected them at
  compile; index constraints already had the exemption.
- A subprogram formal of class constant, written or assumed (mode in with no
  class, 4.2.2.1), shall not be of an access type (6.5.2; 1987 4.3.3, 1993
  4.3.2): `procedure p(y : uap)` and `function g(y : uap)` are now rejected
  at compile with `FSIM-ELAB-VHACCESS-030`, as object declarations were.
  Formals of class variable (written, or assumed for mode inout or out) stay
  legal.

## Static index, slice and division errors are errors of evaluation (BD2 v69b)

- An index value outside the index range (IEEE 1076-2008 8.4), a slice
  bound outside it or a slice direction other than the prefix's (8.5) and a
  division, MOD or REM by zero (9.2.7, 5.2.3.1) are errors of the evaluation
  of the name or operation. 9.4.1 permits a locally static expression to be
  evaluated during analysis but makes no error of the analysis. fsim reports
  them before the run (`FSIM-ELAB-VHARRAYSEL-003`, `-004`,
  `FSIM-ELAB-VHOPER-002`) only for an expression certainly evaluated then
  (owner decision 11-26): (a) what elaboration evaluates, the initial values
  and constraints of the declarations of elaborated declarative parts
  (14.4.1, 14.4.2; a process declarative part included, 14.5.5 a), generic
  and port map actuals (14.3) and generate parameters, ranges and conditions
  (14.5.3), not a subprogram body (14.4.2.2, 14.6) or a protected type body;
  and (b) what a process statement part (a concurrent statement's equivalent
  process included) evaluates before its first wait, if, case or loop
  statement or procedure call, with the condition or selector of that
  statement: every process runs until it suspends when the simulation is
  initialized (14.7.5.2). The right operand of a short-circuit operator
  (9.2.2) and the alternatives of a conditional expression are not counted.
  Anything else is checked when it is evaluated, at run time.
- Changed results: a static out-of-range index or zero divisor in a
  subprogram or protected type body, or in a process statement after or
  under control flow, is no longer rejected at compile or elaboration; the
  design runs and fails when (and if) the operation executes. Fixtures moved
  to runtime_errors: e5_protected_body_index_out_of_range,
  e5_package_body_slice_direction, e5_package_body_divide_by_zero (before:
  analysis errors), e5_package_instance_body_index and
  e5_package_local_instance_body_index (before: elaboration errors).
  New: e5_eval_guarded_index and e5_eval_guarded_division (legal, guarded or
  uncalled), runtime_errors e5_eval_process_dynamic_index,
  e5_eval_guarded_executed_index and e5_eval_package_procedure_index.
- A zero divisor is now any static integral zero, not only the literal 0: a
  generic under its actual or a locally static constant. A constant of an
  architecture or process declarative part initialized with 10 / N, N => 0,
  is an elaboration error (fixtures e5_eval_constant_division,
  e5_eval_unread_constant_division, e5_eval_process_constant_division,
  e5_eval_process_statement_division); before, fsim failed only when a
  process read the constant, after other processes had run, or never when
  no process read it.
- Vivado xsim 2025.2.1 differs where it folds data flow beyond the LRM's
  static expressions (9.4): it reports at elaboration an index or division
  it can prove is executed, under an if statement whose condition it folds
  (`if N >= 1`), after a wait, through a variable's initial value
  (`variable i : integer := 3; x := a(i)`) and inside a called subprogram
  whose actuals it folds (each of the runtime_errors fixtures above). fsim
  reports these at run time, as the LRM describes; xsim and fsim agree on
  the legal designs (guarded, uncalled) and on the elaboration errors.
  xsim also rejects `b := b and a(3) = '1'` with b FALSE at elaboration;
  the predefined AND of BOOLEAN does not evaluate its right operand then
  (9.2.2), and fsim runs it.
- STRING in the static index check of a STRING object (8.4) is identified by
  the STD.STANDARD row analysis stored for the type mark, not by the mark's
  spelling.

## Array value lengths, slices of selected elements and access part writes (BD2 V34, V40, V45)

- A VHDL array value is never resized to its target (IEEE 1076-2008
  10.5.2.1, 10.6.2.1): an assignment whose value has another static length
  is FSIM-ELAB-VHARRAY-006 at elaboration, also when the statement never
  runs; a length known only at run time (an unconstrained formal's in a
  shared parameter frame, 9.4.3) fails when the statement runs. A value
  whose own length is unknown to the lowering is left unlowered (an internal
  FSIM-ELAB-HIR-001), never resized.
- The initial value of a signal, variable or constant of an array subtype
  has the subtype's length (14.4.2.5): a string or bit-string literal, or a
  constant, of another length is FSIM-ELAB-VHINIT-002 at elaboration, for
  signal defaults, package and architecture constants and process objects
  alike. A signal default or package constant `bit_vector(3 downto 0) :=
  "101"` used to fold to the integer -3 and sign-extend to "1101". Vivado
  xsim 2025.2.1 rejects all of them (VRFC 10-666).
- An indexed name whose prefix is a slice of an element of an array of
  arrays (`v3(1)(1 to 1)(1)`, VESTS tc1119) selects within that element: the
  slice's index range is a subrange of the element's (8.4, 8.5). It used to
  select the element `v3(1)` of the object itself (a read returned another
  bit of the element; with the length rule above the assignment became a
  false FSIM-ELAB-VHARRAY-006).
- An element of a STD.STANDARD vector element of a record an access value
  designates (`q.a(i) := '1'` with `a : bit_vector(3 downto 0)`) is one BIT
  (8.3, 16.3); every STANDARD array has its row's element (BIT, BOOLEAN,
  CHARACTER, INTEGER, REAL, TIME).
## 'BASE by analyzed type, design REAL and TIME, allocator type marks (BD2 fbe)

- T'BASE denotes the base type of the type or subtype T analysis resolved
  (IEEE 1076-2019 16.2.2), not a type named after the prefix's spelling:
  `pkg.natural'base'low` of a design subtype NATURAL is the low bound of
  that design type's base, and the STD.STANDARD subtypes give INTEGER's.
  'BASE is allowed only as the prefix of another attribute; as a type mark
  (`signal s : natural'base;`) it is `FSIM-VHDL-SEM-113`. In VHDL-2019 the
  prefix may also be an object (`s'base'high`, 16.2.2). Changed results:
  before, the parser rewrote `T'BASE` to the spelling of a STD.STANDARD
  type, so a design type or a design NATURAL got the wrong base or
  `FSIM-VHDL-TYPE-001`/`NAME-001`, and `natural'base` as a type mark was
  accepted. Fixtures vhdl_base_attribute_analyzed_type,
  vhdl_base_attribute_object_prefix_2019, analysis_errors
  vhdl_base_attribute_type_mark and vhdl_base_attribute_design_type.
- A design type or subtype named REAL or TIME has the representation and
  range of its own declaration: the floating representation follows the
  analyzed STD.STANDARD row of the mark, and the parser no longer gives a
  mark spelled TIME the range of STD.STANDARD TIME (16.3). Changed results:
  a design integer type named REAL is no longer stored as a floating value
  (`real'image` printed 1.235164e-322 for 25), and a design TIME of a
  narrower range no longer fails `FSIM-ELAB-VHSUBTYPE-002`. Fixture
  vhdl_standard_named_user_types (extended).
- An allocator `new T'(...)` takes a type mark (9.3.7, 9.3.5): a type mark
  with an index or range constraint followed by an apostrophe is not a
  qualified expression, and the allocator `new bit_vector(0 to 3)'(...)`
  is a syntax error (`FSIM-VHDL-PARSE-029`; xsim VRFC 10-2969). Before, it
  was accepted. Fixture analysis_errors vhdl_qualified_allocator_constraint.

The parser no longer carries TIME's range (it gives TIME and DELAY_LENGTH a 64-bit representation only); analysis adds the
STANDARD ranges (IEEE 1076-2008 16.3). Fixture vhdl_time_delay_length_ranges_20261126 checks the analyzed ranges: TIME'LOW
negative, DELAY_LENGTH'LOW = 0 fs, DELAY_LENGTH'HIGH = TIME'HIGH, and a design type named TIME keeps its own range (12.3).
It compares TIME'LOW with -1 fs because comparing it with 0 fs is F-K-V74 (the constant fold overflows).

## STD.ENV calls are resolved, standard types are identities (BD2 wave m29 wQ)

- A call of a STD.ENV declaration (IEEE 1076-2019 16.5) is resolved like any
  other call (12.5): its subprograms are declarations of the precompiled
  package. A STD.ENV procedure used as a value, a function or type used as
  a procedure, or a call with no matching parameter profile
  (`std.env.finish(1, 2)`, `std.env.dir_open(dir, "x")`,
  `std.env.tool_name("x")`) is FSIM-VHDL-TYPE-001 at analysis, whether the
  name is selected or made visible by a use clause. The selected forms used
  to be rejected first by a check of their spelling with
  FSIM-FE-VHENV-001/002/003, which are retired.
- The VPI value category of a VHDL object of STD.STANDARD INTEGER and the
  FST time type of a VHDL object of TIME or DELAY_LENGTH (16.3) follow the
  STANDARD declaration the object's type mark denotes, never the mark's
  spelling: a user type that happens to be named `integer` or `time` is an
  ordinary integer type.

## User operators in the lowering, interface predefined operations and dynamic scalar attributes (BD2 wC)

- The lowering folds a VHDL operator only when typing decided it applies a
  predefined operation (IEEE 1076-2019 9.2, 12.5; `applied_operator`): an
  operator for which overload resolution selected an explicitly declared
  function (4.5.2) is called, never folded as the predefined operation of
  the same symbol, and a node typing left undecided is not folded either.
  With `function "*" (l, r : real) return real` (returning L + R) visible by
  a use clause, `to_sfixed(x * y, 7, -3)` of the REAL constants 3.0 and 4.0
  used to give 12.0 (the predefined product) and now gives 7.0, as does the
  operand of a predefined negation (Vivado xsim 2025.2.1 agrees). Width,
  signedness and result
  type rules of the lowering read the operator symbol the parser stored
  (`Expression::operator_symbol`) or typing's operation, never the node's
  text.
- A concatenation (9.2.5) is never folded as an integer.
- A call of a formal generic function whose actual is a predefined operation
  (6.5.6.2, 6.5.7.1: a relational operator, or STD.STANDARD's RISING_EDGE or
  FALLING_EDGE of BIT or BOOLEAN, 16.3) applies the operation the generic map
  analysis stored for the actual, never the actual's spelling. Its BOOLEAN
  result is one bit wide: `boolean'image(eq(3, 3))` of such a formal used to
  be FSIM-ELAB-VHIMAGE-001 at elaboration.
- 'LEFT, 'RIGHT, 'LOW, 'HIGH and 'POS of an integer subtype whose range is
  given by variables (5.2.1, 14.4.2.2, 16.2.2) are INTEGER values as wide as
  the subtype: `integer'image(ds'low)`, `ds'image(ds'low)`,
  `to_string(ds'high)` and `ds'low + 0` used to be FSIM-ELAB-VHIMAGE-001, and
  `integer(ds'high)` FSIM-ELAB-VHCONV-003, at elaboration (F-K-V46).

## Qualified allocators, access subtype checks and applied operators (BD2 wA: V54, V56, V21, V58, E7.1 W3)

- An allocator `new T'(v)` creates an object with the bounds of its
  qualified expression (IEEE 1076-2008 9.3.5, 9.3.7): T's index range when
  T is a constrained array subtype (the operand is converted to it), the
  value's own bounds when T is unconstrained. `new S30'("1010")` with S30 =
  BIT_VECTOR(3 downto 0) into an access type designating BIT_VECTOR used to
  get 0 to 3 from the literal. An object whose static bounds differ from a
  constrained designated subtype (`new BIT_VECTOR'("1010")` or `new
  S14'("1010")` for `access BIT_VECTOR(3 downto 0)`) is
  FSIM-ELAB-VHACCESS-023 at elaboration (5.4.1, 5.3.2.2; owner decision
  11-26), also when the statement never runs; bounds known only when the
  allocator is evaluated are checked then. Vivado xsim 2025.2.1 accepts the
  first two and relabels the object (not in the LRM). A qualified value of
  another length than the object (`new BIT_VECTOR'("10101010")` for that
  access type) used to stop the simulation when the allocator ran; it is
  the same static error at elaboration now (xsim: xelab VRFC 10-666), as
  is a value of another length than a constrained type mark into an access
  type designating an unconstrained array (`new S30'(V5)`, V5 of five
  elements; it used to be accepted).
- The type of an allocator is the access type typing determined from its
  context (9.3.7, 12.5): an allocator returned by a function of one of two
  access types designating BIT_VECTOR used to be FSIM-ELAB-VHACCESS-010.
- An access value passed to a variable parameter of mode in or inout, the
  value an out or inout access formal copies back to its actual, and a
  function's returned access value belong to the subtype of the formal,
  of the actual and of the return subtype (4.2.2.2, 10.13, 5.4.1): an
  index constraint of an access subtype is checked against the designated
  object's bounds when the call runs, as for variable initial values and
  assignments. Vivado xsim 2025.2.1 performs none of these checks.
- Lowering rules that apply only to a predefined operation (the shape of a
  predefined logical or shift operator's result, the constant folding of
  `+` in bounds and stable loop ranges, the predefined equality of access
  and run-time-length arrays, the STD.ENV TIME_RECORD operators) read the
  operation typing applied (12.5; applied_operator): an explicitly declared
  overload and an operator node typing left undecided no longer take them
  by their operator symbol or by a design-wide set of overloaded symbols.
  Rules inside a known native operator (FIXED_GENERIC_PKG,
  FLOAT_GENERIC_PKG, STD.ENV, VITAL) select by the node's operator symbol
  (9.2), never its text.



## Operator identity in the lowering, access slice elements, late static slices (BD2 E7.1 W1, V55, V69b-1, V71)

- Every VHDL operator decision of the expression lowering reads a stored
  identity (gate BD2 E7.1 W1): the operation typing stored on the node (IEEE
  1076-2019 12.5), or, for a native operator of a precompiled standard
  package (NUMERIC_STD, STD_LOGIC_ARITH, ...), the operator symbol the parser
  stored, which selects the operation within that package's family. A user
  "+" or "=" is a call of its declaration; a word operator is never matched by
  its spelling. A node typing left without a result takes the one transitional
  decision of E7.1 (the symbol's predefined operation when analysis stored no
  explicitly declared function of the designator on the operator name, else
  none; the designator is never looked up by its spelling), recorded on the
  vhdl-operator-undecided trace channel.
- An element of a slice of the array an access value designates
  (`p(1 to 2)(2)`, `p.all(1 to 2)(1)`, 8.3, 8.4, 8.5) is a value of the
  element subtype: an INTEGER element prints as a decimal integer through
  'IMAGE and TO_STRING and takes part in integer division (-3 / 2 = -1).
  It used to keep the designated array's packed (two-state)
  representation: 'IMAGE printed its bits and the division was unsigned.
  Its relations with a negative value (`p(1 to 2)(2) < 0`, 9.2.3) are still
  ordered as unsigned, so `-3 < 0` is FALSE: the signedness of the operand
  is decided outside the expression lowering (open, patch wE-1).
- A static slice whose bounds lie outside its prefix's index range, or whose
  direction differs, in a process statement after or under the first wait,
  if, case, loop or call statement is an error when it is evaluated (8.5;
  owner decision 11-26): a run-time failure, as in a subprogram body. It used
  to be the elaboration error FSIM-ELAB-068. One that elaboration or the
  process's initialization evaluates stays FSIM-ELAB-VHARRAYSEL-004 before
  the run. Vivado xsim 2025.2.1 reports both at elaboration (VRFC 10-975,
  10-1378), a data-flow analysis beyond the LRM's evaluation order.
- A call `natural(i)` or `bit(true)` of a function declared with the
  designator of a STD.STANDARD type (12.3, 12.4: the function hides the type)
  is a call of that function; only a name analysis stored as the STANDARD
  type row is a conversion to it.
## Operators folded by the operation typing chose (BD2 E7.1)

- The compile-time folds of normalization and specialization, and the VHPI
  static model, apply to a VHDL operator the operation typing stored for it
  (IEEE 1076-2019 12.5), never the operation its symbol names. An explicitly
  declared `"*" (REAL, REAL)` or `"*" (TIME, REAL)` made visible by a use
  clause hides STANDARD's implicit one (12.4): `INTEGER(x * y)` of two REAL
  constants and `2 ns * 1.5` call it, so a constant and an array bound
  computed with them take its result (they were folded as the predefined
  multiplication before). An operator typing left undecided is not folded.
  Vivado xsim 2025.2.1 prints the same values (fixture
  e7_user_operator_static_fold).
- The predefined logical operators of BOOLEAN and BIT (9.2.2) fold to
  FALSE/'0' or TRUE/'1', positions 0 and 1 (5.2.2.1): `true xnor true` was
  folded to the integer -1 at elaboration (FSIM-ELAB-VHSCALARATTR-002 for
  `BOOLEAN'POS(true xnor true)`), and NAND and NOR were not folded by the
  specialization evaluator. As xsim prints (fixture
  e7_logical_scalar_constant_bounds).
- An operator node of the native IEEE.STD_LOGIC_1164 logical operators on a
  STD_ULOGIC scalar is not folded as a BOOLEAN operation of the values'
  positions (16.7); the concatenation `&` is never folded as an integer
  operation (9.2.5).
- The prefix of an array attribute may be a function call (16.2.3): a
  parameterless call written as a simple name (`f'length`, `f'high`) in a
  constant initializer or an index constraint is the attribute of the
  array value the call returns. Before, it failed with an internal error
  (`gate BD D6': specialization::evaluate_vhdl_attribute has no stored
  result`). Fixture vhdl_function_result_array_attribute.
- The prefix of a scalar type attribute may be an expanded name of a type
  or subtype of STD.STANDARD (8.3, 16.2.2, 16.3): `std.standard.time'low`
  in a variable assignment or a constant initializer is TIME'LOW. Before,
  elaboration failed with an internal error (`gate BD D6':
  specialization::evaluate_vhdl_attribute_prefix_object has no stored
  result for 'std.standard.time'`). Vivado xsim 2025.2.1 agrees (fixture
  vhdl_expanded_standard_type_attribute_20261126).
- The names of the generate specification of a block configuration
  (`for g(k - offset)`, 3.4.2) are resolved by visibility where the
  enclosing block configuration's items are (3.4.2, 12.3, 12.4): the
  declarations visible at the end of the configured block's declarative
  part and those the configuration's use clauses make visible. The
  expression has the type of the generate parameter. Before, analysis left
  them unresolved and elaboration and the VHPI model took the one
  declaration of that name in the elaborated design, so a homograph used
  elsewhere in the design made the index not locally static
  (FSIM-ELAB-VHCONFIG-010). Vivado xsim 2025.2.1 agrees (fixture
  vhdl_configuration_generate_index_visibility).
- A predefined attribute whose value is of an integer or physical type
  (`INTEGER'LOW`, `TIME'LOW`, `INTEGER'PRED(0)`; 16.2.2) is ordered as a
  signed value by the relational operators (9.2.3): `TIME'LOW < 0 fs` and
  `INTEGER'LOW < 0` are TRUE. Before, such a comparison was lowered as an
  unsigned one and gave FALSE. Vivado xsim 2025.2.1 agrees (fixture
  vhdl_integer_physical_attribute_relations_20261126).

## Null-range LOW/HIGH and standard rows in capability (BD2 wave m32 sC)

- T'LOW and T'HIGH of a scalar or array subtype, object or formal whose range
  is null follow the range's direction (16.2.2, 16.2.3): (5 to 2)'LOW is 5 and
  'HIGH is 2, as are (2 downto 5)'LOW and 'HIGH. The static paths used the
  bounds' minimum and maximum and gave 2 and 5 (subtype and object bounds,
  constants, a formal's range, a package constant, a generic actual, a signal
  bound, a REAL subtype, a case choice). The dynamic paths were already
  right. Confirmed on Vivado xsim 2025.2.1 (fixture
  vhdl_null_range_low_high).
- T'VAL, T'SUCC, T'PRED, T'LEFTOF and T'RIGHTOF of a null scalar subtype
  fail their range check (16.2.2: the result must belong to T'LOW to
  T'HIGH, which no value does): a static argument is
  FSIM-ELAB-VHSCALARATTR-002, a dynamic one a run-time failure. They used to
  accept any value between the bounds. Vivado xsim 2025.2.1 performs no
  T'VAL range check at all (it prints 1 to 2'VAL(3) = 3 as well); fsim
  already checked non-null subtypes.
- The predefined index subtypes NATURAL, POSITIVE, INTEGER, CHARACTER,
  BOOLEAN and BIT of an unconstrained array, REAL, CHARACTER, NATURAL and
  POSITIVE at the end of a subtype chain (default values, REAL ranges and
  attributes), the REAL conversion and a normalized TIME literal are
  recognized by the STD.STANDARD row analysis stored for the mark (12.3,
  12.4), never by the mark's spelling: a user type named REAL or NATURAL is
  an ordinary type.

## Evaluated initial value lengths, guarded slices (BD2 wave m32 sH)

- The initial value of a constant, signal or variable of a statically
  constrained one-dimensional array subtype has the subtype's length after
  the implicit subtype conversion (IEEE 1076-2008 14.4.2.5, 6.4.2.2,
  6.4.2.3): the check reads the value constant evaluation gives, whatever
  form the expression has, a function call or a concatenation as well as a
  literal or a constant. Each mismatch is `FSIM-ELAB-VHINIT-002` at
  elaboration. Before,
  `constant pc : bit_vector(3 downto 0) := three;` (a function returning
  "101") and `:= "1" & "01"` were accepted with `pc'length = 4` and a 3-bit
  value, a signal default `"1" & "01"` was extended, and a signal default
  given by a function call was an internal `FSIM-ELAB-HIR-001`. Vivado xsim
  2025.2.1 rejects all of them (VRFC 10-666). Fixtures
  elaboration_errors/vhdl_initial_value_length_{function_constant,
  concatenation_signal}_20261126.
- Analysis reports a static slice error (`FSIM-ELAB-068`) only for a slice
  the validator counts as evaluated before the run (owner decision 11-26,
  option B); a slice under an if statement or after a wait is checked at
  run time. Before, analysis rejected every static slice error outside a
  subprogram body. Fixture e5_eval_guarded_slice (xsim: PASS).
- An architecture's own `type integer is range 0 to 200;` (or `type time is
  range ...`) is a new integer type that hides the STD.STANDARD one (12.3,
  5.2.3.1). Its definition is kept as a subtype of the predefined base,
  whose mark denotes the STANDARD row by identity; the HIR builder no longer
  also binds that mark to the declaration its spelling finds (the type
  itself), so no base chain loops. Before, elaboration did not terminate.
  Fixture vhdl_shadowed_standard_scalar_types (xsim: PASS).

## Run-time string formal ranges, file formals of design files (BD2 wave m32 sF)

- An unconstrained STRING formal whose actual's index range is known only at
  run time (a slice with a variable bound such as `val(k to val'length)`, a
  slice of another formal, a local whose constraint reads a formal, such as
  `string(val'length + 4 downto 5)`) takes the actual's left bound and
  direction (4.2.2.2, 5.3.2.2, 6.5.6.2): 'LEFT, 'RIGHT, 'LOW, 'HIGH,
  'ASCENDING, 'RANGE loops and indexing read that range, also through a chain
  of calls. It used to be 1 ascending (`attrs(val(2 to 3))'LEFT` printed 1,
  now 2), and a descending actual of that kind was refused (FSIM-ELAB-HIR-001).
  The call stores the actual's left bound and direction in two registers of
  the callee's frame, saved and restored with the frame's other registers on
  a recursive call. Vivado xsim 2025.2.1 prints the same values.
- A file declared in a package or an architecture, STD.TEXTIO's OUTPUT, and
  an alias of one are actuals of a formal of class file (4.2.2.1, 6.5.7.1).
  They used to be refused (FSIM-ELAB-VHPROC-018, then FSIM-ELAB-HIR-001).
  The subprogram reads and writes the file the actual denotes, and
  FILE_OPEN/FILE_CLOSE through the formal act on that file (a file interface
  object denotes the actual's file, 6.5.2: it is not a copy). A file alias
  denotes its file in the file operations themselves as well
  (`writeline(alias_of_output, l)`, 6.6.2).

## DPI import types by analysis, built-in methods and UVM roles by identity (BD2 wave m32 e8s)

- A DPI import's formal and result types are the declared data types
  (IEEE 1800-2023 35.5.4, 35.5.6): analysis stores them on the declaration
  (`resolved_profile`, as for an export) and the C mapping, the lowering and
  `--dpi-header` read the stored types; no type name is looked up again. A
  package-scoped name `p::t` (26.3) is that package's typedef even when
  another package declares a typedef `t`, and a class's typedef `C::t`
  (8.23) is a formal type like any other. Before, the last name component
  was looked up by spelling, so `p1::t` and `p2::t` formals were rejected
  with FSIM-ELAB-HIR-001 and left out of the generated header.
- A compilation-unit DPI import sees the packages imported before it in the
  compilation unit (26.3), as a `$unit` class does: `import p::*;` then
  `import "DPI-C" function void f(input t x);` types `x` as `p::t`. A
  class-qualified formal type (`C::t`, `p::C::t`, 8.23) is the typedef of
  the class the qualifier selects in the declaring scope, so a package's
  class `p3::holder` and a `$unit` class `holder` each keep their own `t`.
  The linker keeps the packages these declared types name as uses of the
  declaration's scope, so a `$unit` import's package types reach
  elaboration.
- `--dpi-header` names a class's structure typedef after the class and its
  package (`fsim_dpi_p3_holder_t`, `fsim_dpi_holder_t` for a `$unit` class;
  H.7.8, H.10.1), and the C names are shared by every prototype of the
  header. Before, both classes' `t` were `fsim_dpi_t` and the second
  structure's layout was left out of the header.
- A DPI import formal written without a data type is `logic` when it is the
  first formal or names its direction, and otherwise takes the previous
  formal's type (13.3, which the 35.5.4 prototypes follow); before, it had
  no C type.
- An open packed dimension `bit []` / `logic []` (35.5.6.1) is still read
  from the written brackets: the stored element type does not carry it.
- The class executor picks a built-in array, queue or associative array
  method (7.5, 7.9, 7.10.2, 7.12.3) by the built-in method analysis stored
  on the call, never by the method's name; a user class method named `size`
  is a call of that class's method (8.10).
- The native UVM root's `find_all` and `get_children` (IEEE 1800.2-2020
  13.2.4, 13.1.4) are recognized by the role analysis recorded on the
  library declaration, never by the method's name.
- Vivado xsim 2025.2.1 cannot elaborate two DPI structure typedefs of one
  name (its generated C declares both as `struct t`, XSIM 43-3409); the
  fixture's values were confirmed on xsim with the typedefs renamed.

## Nested pattern defaults, mixed-state packed members, dynamic REAL subtype bounds (BD2 wave m32 sX)

- `default:value` in an assignment pattern of a packed structure applies
  the type and default keys recursively to a member that is a packed
  structure, and to the elements of a member that is a packed array other
  than a simple bit vector (IEEE 1800-2023 10.9.2, 10.9.1); it is assigned
  whole only to a simple bit vector, a member whose type matches the value's
  self-determined type (6.22.1), or a non-aggregate member. `o = '{c: 1,
  default: 2}` with a packed structure member `i` now gives `i.a = 2, i.b =
  2` (it used to write 2 into `i` as one 6-bit value: `i.a = 0`).
- Reading a 2-state member of a packed structure that is 4-state as a whole
  (any 4-state member, 7.2.1) converts the stored bits to 2-state: x and z
  read as 0. `m = 'x; r = m.b;` now gives `0000` (it used to keep `xxxx` in
  the 2-state member and its 2-state targets).
- A REAL subtype declared in a process or subprogram whose bounds are not
  static (`subtype bounded is real range 0.0 to x * y` with a user `*`) has
  its bounds evaluated when the declaration is elaborated (IEEE 1076-2008
  14.4.2.1, 5.2.1), like an INTEGER subtype: its 'LEFT, 'RIGHT, 'LOW and
  'HIGH read those values, and a variable of it without an initial value
  starts at 'LEFT. It used to be the elaboration error FSIM-ELAB-HIR-001
  "cannot evaluate both dynamic scalar bounds". (Assignments to a variable
  of such a subtype are not yet checked against the captured bounds: the
  REAL range check reads only static bounds.)
- A static variable of a packed structure with any 4-state member starts
  all x, including its 2-state members (IEEE 1800-2023 7.2.1, 6.8 Table
  6-7; members of a packed structure take no default member values,
  7.2.2). A structure whose members are all 2-state starts all 0. For
  `struct packed { bit [3:0] b; logic [3:0] l; } m;`, `m` now starts
  `xxxxxxxx` and `m.b` reads `0000`. It used to start `0000xxxx`.
- An index into a slice name is checked against the slice's range (IEEE
  1076-2008 8.4, 8.5), not only against the range of the array the slice is
  taken from. With `v(0 to 1)(2)` or `v(0 to j)(i)` and `i` outside the
  slice, the check now fails at run time with "VHDL integer subtype range
  check failed". It used to read or write the element of `v` at that index.

## Dynamic access slices, null-array indices, dynamic slice attributes, declared integer and physical signedness (BD2 wave m39 tL)

- An index of a slice of the object an access value designates, with
  bounds known only at run time (`p(1 to i)(i)`, `p.all(1 to j)(j)`; IEEE
  1076-2008 8.1, 8.3, 8.4, 8.5), selects within the designated object and
  is checked against the slice's range. It used to be the elaboration error
  FSIM-ELAB-HIR-001 "unsupported index expression". Confirmed on Vivado
  xsim 2025.2.1 (fixture vhdl_access_dynamic_slice_index_20261126).
- An index of a null array (`v : bit_vector(5 to 2)`, `v(i)`) fails its
  index check when the name is evaluated: no value belongs to a null range
  (5.2.1, 5.3.2.2, 8.4). A dynamic index is a run-time failure ("VHDL
  index is outside the index range of its prefix", Q-BF-10 wording); it used to be FSIM-ELAB-HIR-001.
  The dynamic index check of an array dimension now tests LOW to HIGH by
  the range's direction instead of the bounds' minimum and maximum, which
  accepted 3 for the null range 5 to 2. Vivado xsim 2025.2.1 rejects every
  index of a null array at elaboration (VRFC 10-9239) whatever its value; a
  non-static index is a run-time error here (owner rule V69 option B).
- 'LEFT, 'RIGHT, 'LOW, 'HIGH, 'LENGTH and 'ASCENDING of a slice name whose
  bounds are known only at run time (`v(0 to hi)'length`) are computed from
  the slice's bounds and written direction when evaluated (8.5, 16.2.3);
  a null slice has length 0. They used to be FSIM-ELAB-VHARRAYATTR-001 or
  FSIM-ELAB-VHIMAGE-001. Confirmed on Vivado xsim 2025.2.1 (fixture
  vhdl_dynamic_slice_attributes_20261126).
- A predefined attribute, a predefined arithmetic operation and a physical
  literal whose type is a declared integer type (`type small is range -5 to
  5`) or a physical type are signed values (5.2.3, 5.2.4): `small'low < 0`,
  `dist'low < 0 um`, `d < 0 um` with `d = -7 um` and `small'left <
  small'right` are now TRUE. They were FALSE (the values compared as
  unsigned). Confirmed on Vivado xsim 2025.2.1 (fixture
  vhdl_user_integer_physical_signed_20261126).
## Captured subtype bounds on assignment, file formals of functions (BD2 wave m39 tF)

- A variable assignment checks the value against the subtype of the
  variable when that subtype's bounds were evaluated where its declaration
  was elaborated (a subtype declared in a process or subprogram from a
  formal or variable, IEEE 1076-2008 14.4.2.1, 5.2.1, 10.6.2.1): INTEGER and
  REAL alike. With `subtype b is real range 0.0 to hi; variable v : b;`,
  `v := 4.5` for `hi = 3.0` now fails at run time with "value outside of the
  REAL subtype range of v" (INTEGER: "value outside of the INTEGER subtype
  range of v"). It used to assign the value. Vivado xsim 2025.2.1 reports the
  error only when it folds the subtype's bounds at elaboration.
- A formal of class file of a function denotes its actual file object as a
  procedure's does (IEEE 1076-2008 6.5.2, 6.5.7.1): a file object of an
  architecture, block or package, and STD.TEXTIO.OUTPUT or a file opened on
  STD_OUTPUT (16.4), are accepted as actuals of a function call, including
  one returning STRING. They used to be the elaboration error
  FSIM-ELAB-HIR-001 "unsupported name expression".
- A constant of the unconstrained type STRING takes its index range from its
  initial value (IEEE 1076-2008 5.3.2.2, 6.4.2.2): with
  `constant c : string := f;` and `f` returning a value indexed `5 downto 2`,
  `c'left` is 5, `c'right` 2 and `c(5)` the first character. It used to be
  indexed 1 to 4, so `c(5)` was an index error.
- A type conversion to STRING of a STRING value (IEEE 1076-2008 9.3.6) is a
  STRING expression wherever a STRING value is: `string(s)` in a report
  statement, an assignment, a concatenation or an attribute prefix. It used to
  be FSIM-ELAB-HIR-001 or FSIM-VHREPORT-003.
- A file declaration `file f : text open write_mode is "STD_OUTPUT";` writes
  to the standard output (IEEE 1076-2008 16.4: the logical name STD_OUTPUT
  denotes the host's standard output). It used to also create an empty host
  file named STD_OUTPUT in the run folder.
- The left bound of a STRING constant or variable whose index constraint is
  not static is evaluated once, where its declaration is elaborated
  (IEEE 1076-2008 14.4.2.1, 5.3.2.2), and indexing, 'LEFT and element writes
  use that value. They used to be refused (left bound not invariant in the
  activation) or to re-evaluate the bound expression.
## Evaluated initial value lengths, configuration LOW/HIGH (BD2 wave m39 tH)

- The initial value of a constant, signal or shared variable of a statically
  constrained one-dimensional array subtype whose value constant evaluation
  cannot form (a call of a function whose body has loops) is checked against
  the object's length with the length of the value the call returns (the
  bounds of the value the function body returns for the call's actuals, IEEE
  1076-2008 14.4.2.5, 4.2.1, 10.6.2.1): `constant c : bit_vector(3 downto 0)
  := ones(3);` in an architecture, a package or a package instance, and the
  same default of a signal, are now FSIM-ELAB-VHINIT-002. The constant used to
  be accepted and read back as `111` with 'LENGTH 4, the signal rejected with
  FSIM-ELAB-HIR-001 "not a bounded integral value" (F-K-V45c). xsim rejects
  both.
- In a block configuration's generate specification, T'LOW and T'HIGH follow
  the direction of T's range, not the order of its bounds (16.2.2): `for
  g(nr'low)` with `subtype nr is integer range 2 to 1` selects g(2); it used
  to select g(1) (and report the duplicate g(1) as FSIM-ELAB-VHCONFIG-015).
  The attribute is the predefined one typing stored, and the adding and sign
  operators are the predefined operations typing applied, never their
  spellings (F-K-V82). xsim agrees.
## User operators in static bounds, integer conversions in constant functions (BD2 wave m39 tA)

- A static bound computed by a user-declared operator or function whose body
  converts between integer types (`subtype b1 is count range 0 to c * 2`,
  with `"*" (count, count)` returning `count(integer(l) * integer(r) + 1)`)
  is the value of that call (IEEE 1076-2019 12.5, 9.2.1): the elaboration
  evaluator runs the body, including type conversions between integer types
  (9.3.6) and qualified expressions of an integer type (9.3.5), so `b1'high`
  reads 47 and an object sized by it has that bound. It used to be the
  elaboration error FSIM-ELAB-HIR-001 ("requires an unavailable parser-free
  signal adapter") or FSIM-ELAB-VHCONV-003 when the bound was used.
## STD.STANDARD types of the VHPI model by declaration identity (BD2 wave m39 tV)

- The VHPI library model builds the types of STD.STANDARD and the universal
  types (IEEE 1076-2019 16.3, 5.2.3.1, 5.2.5.1) from their declaration
  identity, never from a type mark's spelling: an object's type is the
  STANDARD row name analysis stored on its written type mark (12.3, 12.4).
  A signal or constant declared with the subtype DELAY_LENGTH now has
  DELAY_LENGTH as its vhpiType (16.3: `subtype DELAY_LENGTH is TIME range
  0 fs to TIME'HIGH`; 6.3: the type mark denotes that subtype), with TIME as
  its base type. It used to report TIME, the spelling the front end writes
  for the mark.
- The range constraint of an array subtype whose index subtype is a declared
  subtype (`type str is array (idx range <>) of character`) has that index
  subtype as its type (5.3.2.2); it used to have none.
- A conversion in the formal part of an association (`F(port) => actual`,
  6.5.7.1) is a type conversion (class typeConv) when the name F analysis
  stored denotes a type or subtype, and a conversion function (convFunc,
  19.12.2.2) otherwise; it used to be decided by looking F's spelling up.
- The bounds of a floating point range written with constant names are read
  through the declaration analysis stored for each name, a deferred
  constant through its full declaration (4.8); they used to be found by
  searching every declaration of the design with that name.
- In a design with a VHDL-2019 unit, the INTEGER, NATURAL and POSITIVE
  subtypes of older-edition units widen to the 64-bit INTEGER by the
  STANDARD row stored on their type mark, not by the mark's spelling (no
  value changes).
## Base-method task calls, scoped specialization type actuals, packed members over type parameters (BD2 wave m39 tS)

- A call statement `super.m(...);` calls the base class's method without
  virtual dispatch (IEEE 1800-2023 8.15, 8.20), like the value form
  `super.m(...)` already did. It used to dispatch through the object's
  override, recursing until FSIM-RUN-0001.
- A scoped class specialization `pkg::C#(...)` is accepted as a type
  parameter actual (IEEE 1800-2023 A.2.4 param_expression ::= data_type,
  A.2.2.1 class_type). It used to be parsed as an expression and rejected
  with FSIM-CLI-0003.
- A packed member `U [n:m]` of a structure whose element type is a type
  parameter selects whole `U` elements (IEEE 1800-2023 7.4.1): `s.p[1]`
  is the second `U`. It used to select a single bit.

## Elements of slices, slice bounds, STRING results with run-time ranges, arrays of STRING (BD2 wave m40 uL)

- An element of a slice (`u(1 to i)(i)`, `s(2 to 4)(3)`, `l(2 to i + 2)(i
  + 1)`, `l.all(2 to 4)(3)`; IEEE 1076-2008 8.4, 8.5) whose prefix is the
  object an access value of an unconstrained array type designates (8.3), a
  STRING variable or constant, or the STRING a STD.TEXTIO.LINE designates
  (16.4, named `l` or `l.all`) is that
  object's element at the index, read or written in place. It used to be
  the elaboration error FSIM-ELAB-HIR-001 "unsupported index expression".
  Confirmed on Vivado xsim 2025.2.1 (fixture
  m40_slice_element_of_text_and_access). xsim 2025.2.1 gives wrong values
  (or a kernel fatal error) for an element of a slice of an unconstrained
  formal array (`x(x'left + 1 to x'left + k)(x'left + k)`), which fsim
  reads correctly; that case is not in a fixture.
- A slice that is not null has both bounds in the index range of its
  prefix (8.5), checked when the name is evaluated: for an element of a
  slice (`v(j to 3)(i)` with j = -1: index 2 of the slice, bound -1 outside
  0 to 3) and for a slice of a STRING held as text (`s(j to j + 1)` with
  j = 0 of string(1 to 5)). The first used to read the element, the second
  to give the characters inside the range. Run-time errors now ("VHDL
  value outside of the INTEGER subtype range L to H (value V)", "VHDL slice bounds lie outside the
  index range of its prefix"); xsim 2025.2.1 reports the same errors at
  run time (fixtures runtime_errors/m40_slice_element_prefix_bounds,
  m40_access_slice_element_bounds, m40_string_slice_bounds).
- A function returning the unconstrained STRING whose return value is an
  object with an index range known only when its declaration is
  elaborated (`variable r : string(n + 1 to n + 3)`, `return r`) returns
  that range and direction (4.2.1, 5.3.2.2): `up(4)'left` is 5,
  `down(4)'left` 7, `up(4)(6)` 'y'. It used to be FSIM-ELAB-HIR-001.
  Confirmed on xsim 2025.2.1 (fixture m40_string_function_runtime_range).
- A variable of an array type whose elements are STRING values (`array (0
  to 1) of string(1 to 2)`) is a composite of packed characters, not one
  text (5.3.2.1): its aggregate initial value, element reads, writes and
  element indexing now lower. It used to be FSIM-ELAB-HIR-001 at the
  declaration. Confirmed on xsim 2025.2.1 (fixture
  m40_array_of_string_variable). A process-local constant of such a type
  is still FSIM-ELAB-HIR-001 (open item).
- 'LENGTH, 'LEFT, 'RIGHT, 'LOW, 'HIGH of the STRING result of a function
  with no body in the design (TO_STRING, 5.7; the STD.ENV functions,
  16.5), and its elements, are those of its text from 1, as for 'IMAGE
  (the standard leaves that index range to the implementation; existing
  rule of the text model). `to_string(12345)'length` is 5; it used to be
  FSIM-ELAB-HIR-001 or FSIM-ELAB-VHIMAGE-001; `for j in
  to_string(n)'range loop` used to be FSIM-ELAB-071. In VHDL-2019
  `tool_name'length` and `vhdl_version'length` (16.5) are 4 ("fsim",
  "2019"). Confirmed on xsim 2025.2.1 for 'LENGTH (fixture
  m40_bodiless_string_result_attributes).
## Explicit lifetime of initialized static locals, instance and scoped class type actuals (BD2 wave m40 uS)

- A variable declared with an initializer in a static task, function or
  procedural block (an `initial`, `always*` or `final` procedure, a fork, a
  task or function of static lifetime) without `static` or `automatic` is
  rejected with FSIM-SV-SEM-480 (IEEE 1800-2023 6.21, also 1800-2009 to
  2017: "an explicit static keyword shall be required"; the LRM's
  top_illegal example). It used to be accepted as a static variable.
  SystemVerilog 2005 has no such rule and still accepts the form; Verilog
  (1364) mode is unchanged. Class methods (also out-of-block definitions
  `function C::f`, 8.24), automatic tasks and functions and the blocks of a
  module, interface, program or package declared `automatic` default to
  automatic locals and need no keyword. Vivado xsim 2025.2.1 accepts the
  form; 37 sv-tests cases that use it are excluded citing 6.21.
- A class type `C #(U)` whose actual U is a type parameter of the enclosing
  module names the specialization of the type the instance binds U to
  (IEEE 1800-2023 8.25, 23.2.2), and `new` constructs it. It used to fail
  with FSIM-ELAB-HIR-001 (constructor chain not lowered).
- A type actual `WS#(byte)::t`, a typedef selected through an explicit class
  specialization, is the type t renames in that specialization (8.23,
  8.25.1). It used to fail with FSIM-ELAB-HIR-001.

## Base-method calls of native UVM library methods (BD2 wave m40 uS-1)

- A call statement `super.m(...);` in an override of a virtual UVM library
  method (`super.do_copy(rhs);`) runs the library method itself, without
  virtual dispatch (IEEE 1800-2023 8.15, 8.20). It used to dispatch to the
  object's override again, so the override body ran twice per call.

## Typedef chains selected through a class type parameter (BD2 wave m40 uS-2)

- A typedef of a typedef of a class type parameter selected through a type
  parameter (`typedef V::tt u_t` with `typedef t tt; typedef T t;` in V's
  class) is the type V's class binds T to (IEEE 1800-2023 6.18, 8.25.1). It
  used to fail with FSIM-SV-CLASS-SPEC-009 (no finite layout for 'named:t').
## Nested packed defaults, writes into null arrays (BD2 wave m40 uF)

- A `default:` value of an assignment pattern given to a member or element
  of a packed structure type (no simple bit vector type, IEEE 1800-2023
  6.11.1) whose type is not the value's applies to each of its members
  (10.9.2, 10.9.1), in an assignment and in a declaration's initializer:
  `u = '{default: 2}` sets both members of the packed structure member
  `u.i` to 2, and `ar = '{default: 2}` does the same for each
  packed-structure element of `ar`. The whole structure used to take 2
  (`u.i.a` 0, `u.i.b` 2).
- An assignment to an element of a null array whose index is known only at
  run time (`v(i) := '1'` for `v : bit_vector(5 to 2)`) fails its index
  check when the target is evaluated (IEEE 1076-2008 5.3.2.2, 8.4,
  10.6.2.1; owner rule V69 option B), as a read of such an element does.
  It used to be the elaboration error FSIM-ELAB-HIR-001.

## Inline dynamic range constraints (BD2 wave m40 uF, patch uF-2)

- The range constraint of the subtype indication of a variable or constant
  declaration (`variable y : integer range 0 to h`, IEEE 1076-2008 6.3)
  whose bounds are known only when the declaration is elaborated is
  evaluated then (14.4.2.1): an assignment checks the value against it
  (10.6.2.1) and a variable without an initial value starts at its left
  bound (6.4.2.4). The constraint used to be ignored: y took 4, and
  started at INTEGER'LEFT.

## Host standard input (BD2 wave m40 uF, patch uF-3)

- A file opened for reading on the logical name STD_INPUT, as
  STD.TEXTIO.INPUT is, reads the host standard input (IEEE 1076-2008
  16.4); no host file of that name is opened. `readline(input, l)` used to
  stop the run with "cannot open SimIR text file 'STD_INPUT' in mode 'r'".
## Block generic maps, REAL generics, nested generate parameters, case-generate alternatives (BD2 wave m40 uA)

- A formal generic of a block statement has the value of the actual its
  generic map associates (IEEE 1076-2008 11.2, 6.5.6.2), also where the
  value is computed at elaboration: in the condition of an if-generate inside
  the block and in the bounds of a constrained array generic's elements
  (`i(2)`). It used to be read from the formal's default, so such a condition
  failed with FSIM-ELAB-GEN-001 or chose the branch of the default. A generic
  whose instance gave it an actual the region cannot evaluate no longer folds
  to its default either.
- A REAL generic has the value of its actual in elaborated expressions (an
  initializer such as `INTEGER(r * 2.0)`, a loop-generate bound, an
  if-generate condition, 6.5.6.2, 11.8): the specialization identity of a
  static REAL actual is its value. A loop-generate bound `1 to
  INTEGER(r * 2.0)` with `r => 2.5` used to generate 2 iterations (the
  default 1.0) instead of 5.
- Relations between REAL operands (`r > 2.0`, `half <= 1.0`, 9.2.3) in an
  if-generate condition are evaluated; they used to fail with
  FSIM-ELAB-GEN-001.
- A for-generate nested in another may declare a generate parameter with the
  name of the enclosing one; inside it the name denotes the inner parameter
  (11.8, 12.3). Elaboration binds each parameter's value to its declaration;
  the design used to be rejected with FSIM-ELAB-GEN-007 (the SystemVerilog
  genvar rule of that code is unchanged).
- The alternative of a case-generate statement (11.8) is elaborated as the
  body at its position; it used to be found by its label's spelling.

## mod of an elaborated constant, REAL generic actuals through user operators (BD2 wave m40 uA-1, uA-3)

- `a mod b` folded while lowering takes the sign of the right operand
  (IEEE 1076-2008 9.2.7): `-7 mod 3` is 2. The lowering fold of an
  elaborated constant used rem's sign, so `bit_vector(0 to c(0) mod 3)`
  with `c(0) = -7` got the wrong length.
- A REAL generic actual that calls a user operator (`r => 3.0 * 4.0` with a
  user `"*"`) is elaborated as a REAL value (9.4.3, 14.4.2.1). It used to
  be rejected with FSIM-ELAB-GENERIC-004.

## Subtype checks of folded calls (BD2 wave m40 uF, patch uF-1)

- A function call that elaboration folds (its actuals are literals or other
  values known then) is folded only when its execution passes every
  subtype check: each actual belongs to its formal's subtype (IEEE
  1076-2008 4.2.2.2), each variable's initial and assigned values to the
  variable's subtype (6.4.2.4, 10.6.2.1) and the returned value to the
  result subtype (10.13), with bounds that read a formal evaluated from
  the call's actuals (14.4.2.1). A call that fails one runs at run time,
  where the check is reported. `g(3, 4)` with `subtype b is integer range
  0 to hi; variable v : b := 0; v := val;` used to return 4; it now stops
  with a run-time subtype range check, as `g(h, x)` did.
- A folded call's variable declared without an initial value starts at
  its subtype's left bound (6.4.2.4), not 0; a variable whose left bound is
  not known when the call is folded makes the call run at run time.
## NUMERIC_STD integer operand widths, binding formal type conversions, VHPI formal conversions, function signal record elements (BD2 wave m40 uV)

- The NUMERIC_STD arithmetic functions with one UNSIGNED or SIGNED operand
  and one NATURAL or INTEGER operand return the lengths IEEE 1076-2008
  16.8.5.3 declares: "+" and "-" return L'LENGTH (or R'LENGTH) elements,
  the integer converted to that length (`L + TO_UNSIGNED(R, L'LENGTH)`);
  "*" returns 2*L'LENGTH elements of the integer truncated to L'LENGTH;
  "/", "rem" and "mod" return the vector operand's length, a SIGNED result
  resized with its sign (`"/"(SIGNED; INTEGER)` is 0 when the integer
  needs more bits than L'LENGTH; `"/"(INTEGER; SIGNED)` divides in
  MAXIMUM(SIGNED_NUM_BITS(L), R'LENGTH) bits and keeps that width's sign
  bit, so `(-512) / R` with a 10-bit R = -1 is -512, the package's A.26).
  Where that quotient does not fit R'LENGTH the result follows the package
  body (sign bit and low bits, e.g. `-1000 / "1111"` = "0000"); Vivado
  xsim 2025.2.1 truncates to the low bits there ("1000") and is not
  followed. The natively lowered operation used to
  compute and keep 32 bits: `to_string(u + 2)` of a 4-bit `u` printed 32
  characters, `resize(u + 15, 8)` was "00010100" (now "00000100"),
  `resize(s + 4, 8)` of SIGNED "0101" was "00001001" (now "11111001"),
  `(u + 12) = 1` was FALSE (now TRUE: the sum wraps to 1), `u * 17` was
  32 bits of 85 (now "00000101"), and a 20-bit all-ones vector plus 1 was
  21 bits wide (now 20 zeros). Values confirmed on Vivado xsim 2025.2.1.
- A type conversion in the formal part of a binding indication's port map
  (`bit(s) => d`, `level(i) => q`, IEEE 1076-2008 6.5.7.1, 9.3.6) is
  analyzed: name analysis stores its type mark, a STD.STANDARD type or a
  declared type or subtype (12.3), and the conversion is typed as one. It
  used to be rejected with FSIM-VHDL-TYPE-001 ("no interpretation of 'bit'
  fits its operands").
- In the VHPI model, an association element of an instance whose formal
  part converts (`inv(s) => sd`, `level(i) => sq`) has the conversion as
  vhpiFormal (class convFunc or typeConv) and the actual part's signal as
  vhpiActual (IEEE 1076-2019 19.12.2.2); the signals and concurrent
  assignments the tool makes to carry the conversion are not objects or
  statements of the design (19.4.3, 19.5). They used to be listed as
  vhpiSigDeclK `fsim__formal_conversion_<instance>_<n>` and as simple
  signal assignment statements, and the association's actual was that
  signal.
- The VHPI library model follows stored identities: a protected type body
  and its protected type declaration are paired by the type analysis
  stored as the body's completed type (5.6.3), a formal designator by the
  formal declaration analysis stored for it (6.5.7.1, 12.3), and the type
  of a type conversion, qualified expression, allocator or expression by
  its stored type mark or typing's type (12.5). They used to be found by
  name; a mark analysis did not resolve now has no type instead of a
  package type with the same simple name.
- A record element of a signal (`r.clk`, 8.3) is accepted as the actual of
  a signal formal of a function (4.2.2.2, 6.5.7.1), as it already was for a
  procedure: the function reads the element and 'EVENT of the formal is
  the element's event. It used to be rejected with FSIM-ELAB-VHFUNC-010.
## Floating subtype defaults, out-port defaults, partial out-port actuals (BD2 wave m40 uH)

- A signal, port, or record or array element of a floating type with its
  own range (`type r is range -1.0 to 1.0`, IEEE 1076-2008 5.2.5.1) or of a
  floating subtype (`subtype rs is real range c to 4.0`) starts at the left
  bound of its nearest range constraint (6.4.2.3: T'LEFT), folded from a
  literal, a constant, a generic or a predefined operation of them. It used
  to start at REAL'LEFT (scalars) or at 0.0 (record and array elements,
  whose composite default failed as a whole) (F-K-V85). xsim agrees.
- An out, inout or buffer port without a default whose actual it alone
  drives gives the actual its driver's initial value, the default value of
  the formal's subtype (6.5.2, 6.4.2.3, 14.7.3.2, 14.7.5.2), for every type:
  `pb : out bit_vector(1 downto 0)` associated with `a5 := "11"` makes `a5`
  "00", `o : out real range 1.5 to 2.0` makes its actual 1.5. Only integer
  and enumeration scalars did this before; other actuals kept their own
  initial value. xsim agrees.
- An out port associated with a slice, an element or a record element of an
  unresolved signal (`o => s(2 downto 1)`) is that subelement's source: the
  subelement takes the port's driving value at initialization and in the
  same simulation cycle as the port changes (6.5.7.1, 14.7.3.2, 14.7.5.2),
  with all nine STD_ULOGIC values. It used to keep the signal's own initial
  value until the first delta and follow the port one delta late (F150).
  xsim agrees.

## Folded expanded names, declared TRUE/FALSE, elaboration-time assertions, T'LEFT of BIT/BOOLEAN subtypes (BD2 wave m41 wN)

- A unit that names a member of a package (or package instance) only by an
  expanded name (`work.i.k`, IEEE 1076-2019 8.3) depends on that package
  (13.5) even when analysis folds the name into a literal: elaborating the
  unit elaborates the package (14.2, 14.4.2.5), so a package instance whose
  actuals put a constant outside its subtype reports FSIM-ELAB-VHRANGE-003,
  and a package constant that violates its scalar subtype reports
  FSIM-ELAB-PKG-006. Both used to elaborate and print the out-of-range value,
  and a recompiled package instance left the unit with the old folded value
  (F-K-V68). The unit now becomes obsolete when the package is reanalyzed,
  as a unit with a use clause of it does (13.5), so it is not elaborated
  with a stale value. xsim agrees.
- TRUE and FALSE are enumeration literals, not reserved words (5.2.2.1): an
  enumeration type that declares a literal TRUE or FALSE overloads
  BOOLEAN's, and a use of it that typing resolves to the declared literal
  takes that literal's position. `type my_bool is (true, false)` made a
  signal initialized to `true` start at position 1 and comparisons with the
  declared literal fail with FSIM-ELAB-HIR-001 (F-K-V102). xsim agrees.
- A report statement or failed assertion that runs while elaboration
  evaluates the initial value of a signal or the default of a port (14.4.2.5,
  6.5.2, 10.3, 10.4) reports as the same statement does at run time: severity
  note and warning print the HDL report line and elaboration continues;
  severity error prints the report line (error[FSIM-HDL-REPORT]) and severity
  failure the run-time assertion diagnostic (FSIM-RUN-ASSERT-0001, as an
  elaboration error), and both stop elaboration (lead decision 11-27,
  F-K-V97). Failure used to report FSIM-ELAB-HIR-001 "not a bounded integral
  value" for a signal and was dropped for a port; the other severities were
  dropped. xsim prints a failure as an elaboration warning and continues, and
  prints nothing for the other severities.
- A signal, port, or record or array element of a range-constrained subtype
  of BIT or BOOLEAN (`subtype one is bit range '1' to '1'`) starts at the left
  bound of its range (6.4.2.3: T'LEFT). It used to start at '0' or FALSE.
  A VHDL out port of another language's instance shows T'LEFT of its subtype
  to that language until the VHDL side drives it (an INTEGER range 5 to 9 port
  reads 5, a BIT range '1' to '1' port 1, an X01 port x). xsim agrees.
- Two signals whose names differ only as a basic and an extended identifier
  (`s` and `\S\`, 15.4.3) are distinct; the second one used to be rejected as
  a duplicate declaration (FSIM-ELAB-HIR-001). xsim agrees.
- FSIM-ELAB-DRV-001 (an unresolved signal with several sources, 6.4.2.3)
  now names the signal's declaration as its place (it named none). xsim
  accepts the design.
## Floating types with constant bounds, 2008 TO_STRING, integer-array generics in generate conditions (BD2 wave m41 wA)

- A type declaration `type t is range lo to hi;` whose bounds are of a
  floating type is a floating type whatever the bounds are written as
  (IEEE 1076-2008 5.2.3.1, 5.2.5.1): constants of type REAL declared in
  another package, a function call or an attribute. Analysis decides the
  class from the typed bounds; the parser no longer decides it from the
  spelling `real`. Such a type used to be an integer type, and its real
  literals were rejected with FSIM-VHDL-TYPE-001 (F-K-V89). xsim agrees.
- In VHDL-2008, TO_STRING is implicitly declared for a one-dimensional
  array type only when its element type is a character type that contains
  only character literals (2008 5.3.2.4: BIT_VECTOR, STD_ULOGIC_VECTOR, an
  array of ('a', 'b')), and package STANDARD declares no TO_STRING of
  STRING, BOOLEAN_VECTOR, INTEGER_VECTOR, REAL_VECTOR or TIME_VECTOR (2008
  16.3; 1076-2019 16.3 adds them). TO_STRING(x"A" & "01") with only
  STANDARD visible now has the one interpretation BIT_VECTOR ("101001");
  it used to be ambiguous with STRING (FSIM-VHDL-TYPE-002, F-K-V106). A
  2008 call TO_STRING of a STRING or of one of those vector types, or of a
  declared array of CHARACTER, is now FSIM-VHDL-TYPE-001 (no
  interpretation); it used to be accepted (a declared array of CHARACTER
  printed its bits). xsim rejects TO_STRING of STRING (VRFC 10-8875) but
  accepts the declared array of CHARACTER, printing raw bytes.
  With STD_LOGIC_1164 also visible, TO_STRING of a string or bit string
  literal stays ambiguous between BIT_VECTOR and STD_ULOGIC_VECTOR (9.3.2:
  the literal's type is determined from its context, excluding the
  literal itself); xsim accepts that call.
- An element of a generic constant of an integer array type whose actual
  the instantiating region evaluated at elaboration (`i => (-5, 6, 7)`,
  14.4.2.1) is globally static in the instance: `if i(2) = 6 generate`
  selects its branch from the actual's value (6.5.6.2, 11.8). It used to
  be rejected with FSIM-ELAB-GEN-001 (F-K-V108). xsim agrees.
- An operator applied to operands of one anonymous type of a 2019 interface
  object (`L, R : type is range <>`, 6.5.3) is that type's implicitly
  defined operation (5.8.2-5.8.7): analysis records it (gate BD2 E7.2).
  The lowering no longer takes the predefined operation of an operator's
  symbol when typing decided none.

## Analysis imp delivery, default specializations, escaped keywords, struct members of type-parameter properties, copy/do_copy (BD2 wave m41 wS)

- An analysis port's write reaches each `uvm_analysis_imp` it is connected
  to and runs the method `m_imp.write` resolves to in the imp's IMP class
  (IEEE 1800.2-2020 12.2.10.2.2): with `class sb2 extends sb` overriding a
  non-virtual `write`, an imp of type `uvm_analysis_imp#(int, sb)` runs
  sb.write even on an sb2 object (IEEE 1800-2023 8.20); a virtual write runs
  the object's override. It used to run the most derived class's write by
  name (sb2.write). xsim agrees (total=7).
- A `uvm_analysis_imp_decl(SFX)` imp delivers each write to the
  implementing component's write<SFX> (1800.2-2020 B.5.1). It used to
  deliver nothing. xsim agrees.
- A parameterized class's default specialization exists only where the
  design names the class without actuals (IEEE 1800-2023 8.25, 8.25.1); its
  bodies are not lowered and it gets no dispatch arm otherwise. A virtual
  method of `imp_b#(type T = int, type IMP = int)` whose body calls
  `m_imp.write_b(t)`, used only as imp_b#(int, sb) and imp_b#(int, sb2),
  now runs (total=3 and 40); it used to fail elaboration (HIR-001) lowering
  the unused IMP = int default. xsim agrees.
- A local named by an escaped keyword (`automatic int \super = 40;`, IEEE
  1800-2023 5.6.1, 5.6.2) no longer captures the keywords `super` and
  `this` (8.15, 8.11): `super.get()` and `super.set(5)` reach the base
  class. They used to fail elaboration (HIR-001). xsim agrees (f=3).
- A member of a structure-typed class property whose type is a class type
  parameter (`E#(u_t) e; e.v.a`, or `V = s_t` by default) is selected
  through the handle (8.25, 7.2): it used to fail elaboration. xsim agrees.
- `$error`/`$fatal` message arguments that are packed members of an
  unpacked structure member (`u.i.a`) are formatted (20.10, 21.2.1.3); they
  used to fail elaboration (patch wS-2). xsim agrees.
- `copy(rhs)` of a uvm_object runs the field operations and then the
  object's do_copy override with rhs (1800.2-2020 5.3.8.1, 16.6.4.1); it
  used to stop the run (RUN-0002) executing the library copier
  (patch wS-3). xsim agrees.
- Two tests now follow 8.25: the UVM conformance inventory accepts a
  retained, non-forward class declaration for a governed class the design
  never names without actuals (uvm_subscriber), which has no default
  specialization; the class specialization unit test's fixture names
  `Derived` bare once (a package variable) so Derived's default
  specialization exists (patch wS-6).
- Two more tests follow 8.25 (patch wS-6): the UVM phase/TLM test checks
  the base of the class `uvm_analysis_imp_decl(_fsim_legacy)` declares on
  its retained declaration, as the class is never named and so has no
  default specialization; the class specialization rejection test reports
  a missing parameter value where the fixture names `Base` bare without a
  default for W, rather than for an unreferenced default specialization.
- VPI class typespecs follow 8.25 (patch wS-7; the owner approved the
  expected-output drop 11-27): a parameterized class used only with
  actuals (`extends Base#(8)`) has no default specialization, so the
  vpiClassTypespec iteration from its defn returns only the specializations
  that exist (IEEE 1800-2023 37.32 detail 10); a specialization whose
  actuals equal the defaults but is written with them (`Derived#(int) d`,
  `C#(M)` with M = 4) is named as written, `Derived#(int)` and `C#(4)`
  (37.32 detail 4: a valid, tool-dependent name).
- A typed constructor call `C#(.t(23))::new(...)` constructs the
  specialization it names, whatever the target handle's type (IEEE
  1800-2023 8.8, 8.25; patch wS-8): the constructor sees t = 23 and the
  object casts to a C#(23) handle. It used to construct the class's
  default specialization (t = 12). xsim agrees (s=44, a=18).
## Library catalog source keys, NUMERIC_STD truncation warnings of "/", rem and mod, VITAL memories in saved runs, STD.ENV assertion controls in the kernel (BD2 wave m41 wW)

- A workspace library's catalog (`library.sqlite3`, schema 7; since 12-13
  `library.fsimcat`, schema 9) stores each
  source key relative to that library's own directory, for user and
  standard libraries alike; a library directory copied elsewhere keeps its
  units valid (F143). A catalog of schema 6 or older (absolute source keys)
  is refused with "compiled by an older fsim ...; recompile this library";
  it is not migrated (owner decision 11-27). A source on another Windows
  drive or share keeps its absolute key, as an object path does.
- NUMERIC_STD and NUMERIC_BIT "/", "rem" and "mod" of a vector and an
  INTEGER or NATURAL no longer warn "TO_SIGNED: vector truncated" or
  "TO_UNSIGNED: vector truncated" when the integer needs more elements than
  the vector: their package bodies convert the integer to MAXIMUM of its
  NUM_BITS and the vector's length, which never truncates it (IEEE
  1076-2019 16.8.5.3, bodies A.23-A.38; owner decision 11-27). "+", "-",
  "*" and TO_SIGNED/TO_UNSIGNED keep their warnings.
- "/" (L: NATURAL; R: UNSIGNED), "/" (L: INTEGER; R: SIGNED) and "mod" (L:
  SIGNED; R: INTEGER) warn `NUMERIC_STD."/": Quotient Truncated` or
  `NUMERIC_STD."mod": Modulus Truncated` (NUMERIC_BIT likewise) when the
  integer needs more elements than the vector and the known result does not
  fit the vector's length, as their bodies do (A.24, A.26, A.37):
  `100 / to_unsigned(1, 4)`, `-100 / to_signed(-1, 4)`,
  `to_signed(5, 4) mod -100`. They printed the TO_SIGNED/TO_UNSIGNED
  warning instead. The other forms of
  "/", "rem" and "mod" never lose an element and never warn. The counts are
  visible through STD.ENV.GetVhdlAssertCount (16.5.6). Not verified on a
  commercial simulator: Vivado xsim 2025.2.1 issues none of the package
  bodies' warnings (the results it gives agree where it computes them).
- A run with VITAL memories (VitalDeclareMemory, IEEE 1076.4-2000) can be
  saved and restarted on the compiled kernel: the kernel's memories are
  part of the saved state (F-E2-189). Saving used to fail with
  FSIM-SAVE-0011 ("the kernel's VITAL memory table is not empty").
- A process calling the STD.ENV assertion controls and queries
  (GetVhdlAssertCount, IsVhdlAssertFailed, ClearVhdlAssert,
  SetVhdlAssertEnable, GetVhdlAssertEnable, SetVhdlAssertFormat,
  GetVhdlAssertFormat, SetVhdlReadSeverity, GetVhdlReadSeverity; IEEE
  1076-2019 16.5.6) is compiled kernel code (F-E2-192); it used to run on
  the kernel's operation tier. No result changes.
## LINE designated bounds, arrays of STRING constants, function names as prefixes, array-part signal actuals (BD2 wave m41 wL)

- A LINE value (and any access-to-STRING value held as text) designates an
  object with the index range its allocator gave it (IEEE 1076-2008 9.3.7,
  9.3.5, 5.3.2.2): `l := new string'(mk(n))` with `mk` returning
  `string(5 to 7)` makes `l'left` 5, `new string'(s(8 downto 7))` makes it
  8 descending, `new string(4 downto 1)` 4 descending. The bounds follow the
  value through assignments, procedure formals (copy-in and copy-out) and
  function results; `l(i)` and slices index that range. They used to be
  1 ascending always (F-K-V103). The TEXTIO procedures still leave a LINE
  they change with the range 1 ascending (16.4 leaves it to the
  implementation). xsim agrees.
- An array whose elements are STRING values is a composite of CHARACTER
  positions (5.3.2.1), never one text, in the analysis's value domains (as a
  record of STRING elements already was). A process constant of such a type
  (`constant v : pair_array := ("ab", "cd")`) is accepted and read; it used
  to be rejected with FSIM-ELAB-HIR-001 (F-K-V92).
- A string literal's element type is the one typing gave it from its
  context (9.3.2): `v3(1) := "01"` with `v3(1)` a STRING is two CHARACTER
  values. It used to be taken as two BIT values from its characters, and the
  assignment was rejected with FSIM-ELAB-VHARRAY-006 (F-E2-190).
- The name of a function without actuals is a call (9.3.4): `g'length`,
  `k'left` are attributes of the value it returns, with that value's index
  range. They used to be rejected with FSIM-ELAB-VHARRAYATTR-001 (F-K-V104).
- A slice with a bound known only at run time of a STRING held as text
  (`u(1 to i)'length`) has the slice's range (16.2.3); it used to be
  rejected with FSIM-ELAB-HIR-001 (F-K-V105). A non-null slice of such a
  STRING whose direction differs from the prefix's (`l(i downto 2)` of an
  ascending LINE) is an error when the name is evaluated (8.5); it used to
  read the elements (or fail with a length mismatch). xsim reports the same
  error before the run (VRFC 10-1378).
- A slice or an array record element of a signal is a signal actual of a
  signal formal of a function (4.2.2.3), and an unconstrained signal formal
  of a function or a procedure takes that part's index range (4.2.2.2):
  `cnt(s(7 downto 4))`, `cnt(r.v)`. The function call used to be rejected
  with FSIM-ELAB-VHFUNC-010 and the procedure body's `x(i)` with
  FSIM-ELAB-HIR-001 (F-K-V110). xsim agrees.
## FLOAT formats other than binary32 (BD2 wave m41 wX)

- Every float_generic_pkg operation (IEEE 1076-2019 G.5) now works on the
  formats of its operands, as the package body does, and not only on
  float32 `float(8 downto -23)`. Operands of other formats (float64,
  float128, `float(5 downto -10)`, ...) get the body's integer algorithms
  (Classfp, break_number, normalize, add, multiply, divide, remainder,
  modulo, sqrt, reciprocal, dividebyp2, mac, scalb, logb, nextafter, the
  relations, resize, to_float, to_integer, to_real), lowered to ordinary
  kernel operations of the format's widths. A result has the larger
  exponent and fraction width of its operands (`maximum (l'high, r'high)`,
  `-mine (l'low, r'low)`). Operators on float64 operands used to go through
  the generic packed-vector lowering and gave wrong values with no
  diagnostic: for a = 1.5, `a + a` gave 7FF0000000000000, `- a` gave
  C008000000000000, `a * a` gave 0 and `a / a` gave 0000000000000001. Named functions
  used to fail with FSIM-ELAB-VHFLT-002/003. float32 operands keep the
  existing lowering, bit for bit (F-E2-181). The expected values in
  e2_audit_float_17 come from the body; xsim agrees.
- A FLOAT result whose format differs from its target's length is a length
  mismatch (10.6.2.1, 14.7.3.4) and is reported as FSIM-ELAB-VHARRAY-006 at
  elaboration. The value is never resized. It used to be FSIM-ELAB-VHFLT-002
  "requires float(8 downto -23) context".
- to_float of a REAL into a narrow format follows test_boundary
  (:2586-2600): `to_float (70000.0, 5, 10)` is 7C46 (all-ones exponent
  field), not infinity, as the body computes it.
- TO_X01, TO_X01Z and TO_UX01 of a null UFIXED/SFIXED (and of a null
  STD_ULOGIC_VECTOR) return a null array (std_logic_1164 body,
  fixed_generic_pkg-body :3277-3310). An assignment of one to a null target
  used to be rejected with FSIM-ELAB-HIR-001 (F-E2-185, patch wX-3).

## Declared operators in elaboration index checks, composite generics in generate conditions (BD2 wave m42 wO)

- Index, slice and range checks done before the run fold an operator only as
  the predefined operation typing chose for it (IEEE 1076-2019 12.3, 12.5,
  9.2.5, 9.2.6; `semantic::vhdl::applied_operator`). An explicitly declared
  "+" or "-" (binary or sign) that hides the implicit operation of its type
  is a function call. That function may be impure, so the check does not
  fold it. These checks used to add or negate the operands by the
  operator's spelling: `s(c + 4)`, with a declared impure "+"(MYINT, MYINT)
  returning 1, was rejected as FSIM-ELAB-VHARRAYSEL-003 because 5 + 4 = 9
  is outside 0 to 7. It now selects s(1), as xsim does
  (e7_user_operator_index_fold: s=11 22 33 44). Every other rule of the
  elaboration validator reads the parser's stored operator
  (Expression::operator_symbol) in place of its text. Those rules are the
  operand classes of predefined operators, relational results, logical
  array results, division by a static zero, the aggregate operand of a
  relation, and the iterator comparison of a generate range. Their results
  do not change.
- A generic of a composite type keeps its actual's value (6.5.6.2) when the
  instantiating region evaluated that actual at elaboration (14.4.2.1).
  This covers BIT_VECTOR, STD_LOGIC_VECTOR, BOOLEAN_VECTOR and records of
  INTEGER, BIT, BOOLEAN and STD_ULOGIC elements, not only arrays of
  INTEGER. Such a generic's element is globally static, so it can select an
  if-generate branch and size an array in the instance. These generics
  used to fail with FSIM-ELAB-GEN-001 "cannot evaluate compiled VHDL
  conditional-generate condition" (vhdl_generic_elaborated_composite;
  xsim agrees).
## Static elements of arrays of STRING constants, T'LEFT of STD.STANDARD enumeration subtypes, run-time OTHERS STRING aggregates, qualified character-array literals (BD2 wave m42 wL)

- A string literal is a bit string only when the element type of the type
  typing gave it is, by its stored identity, STD.STANDARD's BIT or
  IEEE.STD_LOGIC_1164's STD_ULOGIC, or a subtype of either (IEEE 1076-2008
  9.3.2, 15.7, 15.8, 16.3, 16.7); the element's width or value domain does
  not decide it. The elements of a STRING literal, of a literal of a user
  array of CHARACTER and of a literal of an array of another enumeration
  type are the positions of the literals its characters denote. A
  statically indexed element of a constant whose elements are such values
  (`b(1)` of `constant b : pair_array := ("01", "10")`, 9.4.2) is that
  value in every read; it used to be folded as the two-bit number "10"
  sign-extended to the element's width (bytes FF FE, F-K-V113), and an
  element of an array of `type abc is ('a', '0', '1')` read "11" for
  "10". An element of an array of `type rbit is ('1', '0')` compared
  unequal to the equal variable or constant (`rp(0) = rs` FALSE, the
  literal folded as bits while '1' is position 0); it is TRUE now. xsim
  agrees.
- A variable without an initial value whose subtype is a subtype of a
  STD.STANDARD enumeration type with a range constraint (`bit range '1' to
  '1'`, `boolean range true to true`, `severity_level range error to
  failure`, 16.3) starts at the left bound of that range (6.4.2.3), in
  processes, functions and procedures and as a record or array element.
  It used to start at the type's first value ('0', FALSE, NOTE)
  (F-K-V116a). xsim agrees.
- An aggregate whose only choice is OTHERS, the initial value of a STRING
  variable whose index range is known only at run time (`variable r :
  string(1 to n) := (others => '1')` with a formal n), has as many
  elements as that range has values (9.3.3.3); it used to be rejected with
  FSIM-ELAB-HIR-001 (F-K-V114). xsim agrees.
- A string literal qualified by a user array of CHARACTER (`chars'("ef")`,
  9.3.2, 9.3.5) is the value of that type; an unconstrained type mark takes
  the literal's length. It used to be rejected with FSIM-ELAB-VHQUAL-002
  (F-K-V106). xsim agrees.
## RESIZE of metavalues, FLOAT TO_STRING, signal VitalTruthTable, conversions to array subtypes (BD2 wave m42 wX)

- RESIZE of a UFIXED/SFIXED (IEEE 1076-2019 G.4) and TO_UFIXED/TO_SFIXED of
  an UNSIGNED/SIGNED with bounds (which call it) now compute what the
  package body computes (fixed_generic_pkg-body :3312-3475, :2678-2736).
  The elements the result keeps are copied as they are: metavalues, 'L'
  and 'H' included, and an SFIXED's sign element extends as it is. The
  saturation tests are the body's `or`/`and` reductions. Rounding is
  round_fixed/round_up (:160-261): the tests are std_ulogic equalities, so
  'H' does not round. A rounded value that holds a metavalue is all 'X',
  and for an SFIXED that counts as an overflow, so fixed_saturate saturates
  it. fsim used to resize with arithmetic, which put 'X' in every element
  next to a metavalue and treated 'H' as '1'. Examples:
  `resize (ufixed'("01X1H0"), 5, -4)` gave XXX1X1.1XXX and now gives
  0001X1.H000. `resize (sfixed'("1W0101"), 5, -4)` gave XXXXXX.XXXX and now
  gives 111W01.0100. A 'U'-initialized operand now gives 00UUUU.UU00, not
  all 'X'. `resize (ufixed'("0011H1"), 3, -1)` gave 0100.0 and now gives
  0011.H. Fixture: e2_audit_fixed_misc_26 (24 cases; xsim agrees).
- TO_STRING of a FLOAT (and its aliases) is float_generic_pkg's own
  (:5584-5602): the sign, ':', the exponent, ':', the fraction. It used to
  print the bare element string through the implicit TO_STRING of the
  array type, which the package's declaration hides (12.3).
  `to_string (to_float (-0.75))` was 10111111010000000000000000000000 and
  is now 1:01111110:10000000000000000000000. TO_HSTRING and TO_OSTRING are
  unchanged: they have no separators (:5604-5620). Fixture:
  e2_audit_float_18 (xsim agrees).
- The signal VitalTruthTable procedures (IEEE 1076.4-2000 13.4, body
  :24144-24190) are lowered. Each call computes the function
  VitalTruthTable (TruthTable, DataIn) once and assigns Result <= TempResult.
  A std_logic Result takes TempResult(0), the rightmost output column,
  after the WARNING ErrTabResLrg when the table has more than one output
  column. A vector Result whose length differs from the table's output
  width gets the WARNING ErrTabResSml/ErrTabResLrg, then the run-time
  length error of the signal assignment (14.7.3.1). These calls used to
  fail with FSIM-ELAB-HIR-001 and no message. A Result actual that is not a
  whole standard-logic signal is FSIM-ELAB-VITAL-004. Fixture:
  e2_audit_vital_27 (sequential and concurrent calls; xsim agrees).
- (patch wX-2) A type conversion to an unconstrained array subtype gets
  its operand's index range, as a conversion to the unconstrained type
  does (9.3.6). Examples are UFIXED, a subtype of UNRESOLVED_ufixed, and
  `subtype plain_word is word`. It used to fail with FSIM-ELAB-VHCONV-002
  "target type is indefinite". The subtype has no type definition of its
  own, and the conversion profile looked only for one (F-E2-179).
  Fixture: e2_audit_fixed_misc_27 (xsim agrees).
## Casts to module-scope parameterized classes, TLM port sizes (BD2 wave m42 wS)

- `$cast` to a parameterized class declared inside a module now targets
  that instance's specialization of the class (IEEE 1800-2023 6.22, 8.25,
  8.16): with `class C #(int t = 12)` declared in a module, an object
  constructed as `C#(.t(23))` (or a plain `new` of a `C` handle) casts to a
  `C#(23)` (or `C`) handle and not to another specialization. The cast used
  to fail (c=0), as its target was the declaration's own specialization
  rather than the per-instance one the object was constructed from. xsim
  agrees (s=44, a=18, plain a=17).
- A TLM port's `size()` returns the number of implementation ports its
  connections resolve to, valid from end_of_elaboration (IEEE 1800.2-2020
  5.5.2.12; resolution at 5.5.2.15, after connect 5.5.2.14): a port bound
  through ports and exports to one imp is 1, a port bound to two distinct
  imps (one twice, through two paths) is 2, an unconnected port 0, an
  implementation port 1. It used to return 0 for every port. xsim agrees
  (p1=1 p2=1 p3=1 e1=1 both=2 lone=0).
## Formal defaults of collapsed ports, resolved formals in the compiled kernel, binding port maps in VHPI, elaboration-time failures (BD2 wave m42 wN)

- A driver starts at the default of its own signal (IEEE 1076-2019 14.7.2):
  a process inside an instance drives a formal port that shares its actual's
  storage (6.5.2) with the formal's default, not the actual's. A
  user-resolved INTEGER actual (`res integer`) of an out or inout port
  declared `:= 0` used to start every driver at the actual's default
  (INTEGER'LEFT, -2147483648), so the resolved value at initialization and
  the values after it were wrong on every engine; it now starts at
  res(the drivers' initial values) (14.7.3.2, 14.7.5.2), and with nested
  ports the innermost port's default applies. A STD_LOGIC actual whose port
  inside drives 'Z' at the first delta now changes from its initialization
  value to the resolution of 'Z' with the other drivers at that delta (an
  inout or out port: 'U' at initialization, 'L' after the first delta,
  then the driven value); the event used to be missing (F-K-V115b,
  F-K-V116b). xsim agrees.
- A resolved formal port of a resolved actual on the compiled kernel
  (`--engine v4`, FSIM_STATIC_KERNEL) took its source from the actual only
  after the actual's update: the actual started at INTEGER'LEFT and the
  value written at 1 ns was lost. The kernel now feeds every resolved
  source at initialization and resolves an actual before it feeds the
  formals that read it (F-K-V115a). The interpreter and xsim agree.
- VHPI: the formal of an association element of a component instance
  bound by a configuration specification is the entity port the binding
  indication associates with the component local the element names
  (7.3.2.1, 6.5.7.1); a positional element names the local at its position
  in the component declaration. A port map that renamed the locals gave no
  formal (vhpiFormal null), and one that swapped them gave the entity port
  of the local's own name (F-K-V110b). The default binding still associates
  the entity port of the same simple name (7.3.3).
- An assertion of severity failure that runs while elaboration evaluates an
  initial value or a port default now reports `fatal[FSIM-RUN-ASSERT-0001]`,
  as the same assertion does at run time (lead decision 11-27, F-K-V122);
  it used to report `error[FSIM-RUN-ASSERT-0001]`. Elaboration still stops.
- A top-level unit, or the architecture of a top-level entity, that a
  compile removed from its library because a unit it depends on was
  analyzed again (13.5) is now reported as obsolete, naming the unit and the
  changed dependency (`FSIM-WS-002 library 'work' entity 'tbu' must be
  recompiled: dependency 'work.i' has changed or was deleted`), for a use
  clause and for an expanded name alike. It used to be reported missing
  (`FSIM-WS-001 top-level 'tbu' was not found` or `FSIM-ELAB-004 entity 'tb'
  has no architecture`), depending on which unit the dependency was in
  (F-K-V122, lead decision 11-27). The library catalog records the removed
  units (catalog schema 8); a library of schema 7 asks to be recompiled.
## Anonymous interface types, hidden TRUE and FALSE, signature-selected subprogram instances (BD2 wave m42 wA)

- Each object of an interface declaration written with an unspecified type
  indication (VHDL-2019 `type is range <>`, `is private`, and the other
  5.8 classes) has an anonymous type of its own (6.5.2), and an identifier
  list declares one object, so one type, per identifier (6.4.2.1). An
  expression of such a type returned as, assigned to, or associated with a
  formal of INTEGER or any other type is now FSIM-VHDL-TYPE-001 (6.5.3,
  12.5); it used to be accepted untyped and took the actual's value
  (F-K-V118, owner decision 11-27). `Left + Right` of two formals of one
  identifier list `Left, Right : type is range <>` is TYPE-001 too (two
  types); conversions such as `integer(Left) + integer(Right)` (9.3.6) are
  legal. A port `a, b : type is range <>` associated with an INTEGER and a
  BOOLEAN actual is now legal (two types), as is a call of a function with
  formals `Left, Right : type is private` given an INTEGER and a BOOLEAN
  actual (was FSIM-ELAB-VHUNSPEC-001), and two formals of one list infer
  two type identities. xsim 2025.2.1 rejects the flows into INTEGER
  (VRFC 10-1471) but takes an identifier list as one type (it accepts
  `Left + Right` and rejects the INTEGER/BOOLEAN pair); its xelab stops
  with SIGSEGV on every subprogram with an unspecified-type parameter, so
  only analysis results were compared.
- TRUE and FALSE are identifiers (5.2.2.1, 15.4): a declaration of an inner
  region that is a homograph of BOOLEAN's literal hides it (12.3), and the
  name then denotes that declaration (a constant, signal, variable,
  parameterless function or declared enumeration literal named TRUE).
  A constant named TRUE used to be FSIM-VHDL-TYPE-001, and a signal named
  TRUE read as BOOLEAN's TRUE (F-K-V121). The condition a loop statement
  without an iteration scheme (10.10) and a wait statement without a
  condition clause (10.2) have writes no identifier, so they stay BOOLEAN's
  TRUE whatever the region declares. A `wait until true;` written with
  BOOLEAN's TRUE visible is no longer recognized from its spelling as a
  wait without condition; it is a wait whose condition names no signal, so
  it suspends forever as before (10.2). xsim agrees.
- The signature of a subprogram instantiation (4.4) selects, among the
  uninstantiated subprograms its name denotes, the one whose parameter and
  result base types are those its type marks denote (4.5.3). Such an
  instantiation used to be FSIM-VHDL-NAME-002 ("denotes more than one
  uninstantiated subprogram") whenever the template name was overloaded;
  a signature matching none is FSIM-VHDL-NAME-001 (F-E2-194, nvc
  issue810). The template body in the package body is paired with its
  declaration by that profile too (4.10: overloaded templates of one
  designator and generic clause differ only there), so the instance gets
  the body that conforms. xsim analyzes the same sources (it rejects a signature that
  matches none, VRFC 10-8605) but does not simulate generic subprograms.
- VHDL HIR schema 33: a library object (.fsimobj) compiled by an earlier
  binary is rejected as stale instead of being read into the new layout
  (Expression::boolean_value, RecordElement::symbol,
  Name::element_positions, and m41's Expression::folded_from and
  TypeIdentity::interface_object, which had no schema bump).
## TLM connection counts, UVM_EXIT in the native run (BD2 wave m43 wS)

- Just before end_of_elaboration each TLM port, export and imp resolves its
  connections and checks the count of implementations it reaches against
  the minimum and maximum it was constructed with (IEEE 1800.2-2020
  5.5.2.1, 5.5.2.15): below the minimum it reports UVM_ERROR
  `[Connection Error] connection count of N does not meet required minimum
  of M`, above a bounded maximum `connection count of N exceeds maximum of
  M`, from the port's component, whose name is the port's full name
  (5.5.2.2, 5.5.2.3). The objects resolve in the order the library's
  uvm_component::do_resolve_bindings visits them (children by name, each
  child's subtree first, a port's component among its parent's children;
  providers first, by full name). Any error by then stops the run with the
  UVM_FATAL `[BUILDERR] stopping due to build errors` the library's
  uvm_root::phase_started reports. Neither was reported before (F-K-SV34);
  xsim prints the same lines. A port's component takes its instance number
  when the port is constructed (5.3.4.3), as the library makes it in
  uvm_port_base::new, so instance numbers of objects made after a port are
  those xsim reports.
- A report whose action holds UVM_EXIT (a UVM_FATAL by default, or the
  quit count reached) now ends the native `run_test` as uvm_root::die does
  (F.2.2.2, F.7.3.2): no further phase method runs, the run phase ends,
  the report summary prints and the run finishes with `$finish`. It used to
  be ignored, and the run went on through every phase. Not done: die's
  pre_abort calls (F.7.3.2 b, c), and UVM_EXIT outside a native
  `run_test`; the statements after the report in the method that issued it
  still run until that method returns or waits, where xsim stops at once.

## Record elements written as basic and extended identifiers (BD2 wave m43 wA)

- An extended identifier is distinct from every basic identifier (IEEE
  1076-2019 15.4.3), so a record type may declare the elements f, \f\ and
  \F\ side by side (5.3.3), and a mode view may name each of them (6.5.2).
  Both used to be a false duplicate declaration (FSIM-VHDL-SEM-035,
  FSIM-VHDL-SEM-107) for f and \f\, because the parser compared decoded
  identifiers; f and F stay one identifier (15.4.2, FSIM-VHDL-SEM-035).
- A suffix of a selected name (8.3), an element-name choice of a record
  aggregate (9.3.3.2), a step of a record constraint (5.3.3) and a mode
  view element name select the element whose identifier has their lexical
  identity: r.\F\ selects \F\ and r.f selects f. r.\F\ used to be
  FSIM-VHDL-NAME-009 (F-K-V111e); a record whose only element is \f\ used
  to accept r.f, which now is FSIM-VHDL-NAME-009.
  The front end stores record-constraint steps, mode view
  element names, element-name choices and the suffix of a selected element
  of a call result or dereference in their lexical form (a basic
  identifier folded, an extended one as written) instead of decoded; VHDL
  HIR schema 34 rejects older library objects, whose strings meant the
  decoded identifier. xsim agrees on every source (the fixtures'
  values: o.g=2, o.\F\=8, v.g=8; the view gives f mode out and \F\ mode in).
- The formal part `p.\F\` of an individual association (6.5.7.1) names
  the element by its lexical identity in every port map: analysis stores
  the element's position (AggregateAssociation::record_element) for the
  groups of block headers, entity and component instantiations and the
  binding indications of configuration specifications and component
  configurations, nested groups by the element's record type. In a
  subprogram call (`proc(r.\F\ => x)`) the parser keeps the choice in its
  lexical form, and overload resolution matches it by symbol.
- The collision suite (tests/fixtures/compliance/
  vhdl_record_element_collision_*_20261128.vhd, VHPI test
  vhpi-record-element-collision) gives f and \F\ different types and
  widths (integer and a 5-element std_logic_vector), one assertion per
  form; xsim passes every source it accepts. It rejects the partial
  association of a component port in a binding indication (VRFC 10-1223),
  so the binding fixture's values come from the LRM.

## Values of null-target assignments and null actuals, run-time-sized UNSIGNED/SIGNED locals (BD2 wave m43 wL)

- The value of an assignment is evaluated even when its target is a null
  array (IEEE 1076-2008 10.5.2.1, 10.6.2.1), and so is a null actual of a
  procedure call (9.3.4): every function the value calls runs, with its
  reports and side effects, through TO_01, RESIZE and the reductions of a
  null operand too. `n := to_01(f)`, `nv := f(1)`, `s <= f(2)` with null
  targets and `p(f(3))` with a null result used to skip the calls entirely
  (F-K-V125). An aggregate's named element expressions are evaluated once
  per element they associate (9.3.3.3), so none of a null aggregate's is.
  A value of the wrong length for a null target is evaluated before the
  length check fails. xsim agrees.
- The same holds wherever a result is decided by a null length without the
  value: a parameterless call written as a name (`nv := f`), the null
  operand of a concatenation (`f & '1'`, 9.2.5), the operands of a relation
  with a null operand or of arrays of different lengths (9.2.3), the value
  of TO_STRING or 'IMAGE of a null array (5.7), the prefix of an array
  attribute (`f(x)'length`, 16.2.3), and the actuals of the standard
  functions whose null-argument result is a constant: TO_01, TO_X01,
  TO_X01Z, TO_UX01, RESIZE, the reductions, FIND_LEFTMOST and
  FIND_RIGHTMOST, STD_MATCH, RESOLVED and TO_INTEGER, and the fixed_pkg
  operations on a null operand (F-K-V125). Each used to skip the calls;
  xsim evaluates them.
- TO_X01, TO_X01Z and TO_UX01 of a null array assigned to a null target
  return a null array (std_logic_1164-body, fixed_generic_pkg-body
  :3277-3310); now that the value is evaluated they no longer reach the
  FSIM-ELAB-VHLOGIC-002 rejection of a null operand.
- NUMERIC_STD and NUMERIC_BIT TO_INTEGER of a null UNSIGNED or SIGNED of
  static length warns "NUMERIC_STD.TO_INTEGER: null detected, returning 0"
  (NUMERIC_BIT. for numeric_bit) and returns 0 (numeric_std-body :3030,
  :3056; numeric_bit-body :2177, :2195); it used to be rejected with
  FSIM-ELAB-VHLOGIC-002. xsim returns 0 without the warning.
- TO_01 of a null UFIXED or SFIXED warns "<instance name>TO_01(ufixed):
  null detected, returning NULL" (or sfixed) unless the fixed_generic_pkg
  instance's no_warning is TRUE (IEEE 1076-2019 G.4, fixed_generic_pkg-body
  :3242-3247, :3258-3263), as xsim does; it used to print nothing.
  TO_01 of a null UNSIGNED or SIGNED keeps the NUMERIC_STD body's warning
  "NUMERIC_STD.TO_01: null detected, returning NAU", for a SIGNED operand
  "... returning NAS" (numeric_std-body :3760, :3773; the SIGNED text used
  to say NAU); xsim's own numeric_std prints none.
- A subprogram's UNSIGNED, SIGNED or STD_LOGIC_VECTOR variable whose index
  range is known only when the subprogram is called (`variable u :
  unsigned(s'length - 1 downto 0)`, 14.4.2.5) takes, by whole assignment,
  a slice of a run-time-sized object and a concatenation with one (`u :=
  u(u'left - 1 downto 0) & '1'`, 8.5, 9.2.5, 10.6.2.1); it used to be
  rejected with FSIM-ELAB-HIR-001. NUMERIC_STD and NUMERIC_BIT TO_INTEGER
  of such an UNSIGNED or SIGNED value reads its elements from the left
  (16.8.5, the package body's loop): a metavalue warns and gives 0, a null
  value warns "NUMERIC_STD.TO_INTEGER: null detected, returning 0"
  ("NUMERIC_BIT." for a BIT vector), and a
  value outside INTEGER is the same failure as for a value of static
  length. It used to be FSIM-ELAB-VHLOGIC-002 (F-K-V120). xsim agrees.
## Null slices, string literals of user enumeration arrays, MINIMUM/MAXIMUM of anonymous interface types, TO_SLV of fixed-point values (BD2 wave m43 wE)

- A slice whose discrete range is a null range is a null slice (IEEE
  1076-2019 8.5): its bounds need not belong to the prefix's index range.
  A static null slice (`X(5 to 4)` of an `X(0 to 3)`, `X(2 to 1)`,
  `D(0 downto 1)`) is now a value with no elements wherever it appears.
  As the actual of an unconstrained formal it has LENGTH 0, a recursive
  call on `V(V'LEFT + 1 to V'RIGHT)` ends on it, and it adds nothing to a
  concatenation (9.2.5). It used to be FSIM-ELAB-068 ("a VHDL slice
  requires constant in-range bounds") when out of range and "unsupported
  slice expression" when in range. xsim agrees
  (tests/fixtures/compliance/vhdl_null_slice_values_20261128.vhd).
  `get_slice(s1, 3, 0)` in nvc issue467 now elaborates and sums to 0.
- Each call has its own formals (4.2.2.1). A recursive call whose formal
  takes its index range from its actual (4.2.2.2) now has that actual's
  length, not the length of the activation that makes the call:
  `ones(V(V'LEFT + 1 to V'RIGHT))` counts 2 for "0011". It used to keep
  the caller's width and give a wrong count. xsim agrees (ones and total
  in the same fixture).
- An index of a null array (5.3.2.2: it has no elements) lies outside its
  prefix's index range (8.4). Evaluating it now reports that run-time error
  and halts (`V(V'LEFT)` for a null actual); it used to be "unsupported
  index expression" at elaboration. An index that is never evaluated
  (under `if V'LENGTH = 0 then return ...`) is no error. xsim reports the
  same error during static elaboration (VRFC 10-9239).
- A string literal is a value of the one-dimensional array type its
  context gives, one element per character (9.3.2), so its width is its
  length times the element width. `constant SA : ABC_VECTOR(1 to 2) :=
  "10";`, where ABC is an enumeration of three character literals, used to
  be FSIM-ELAB-VHINIT-002 (the literal was sized one bit per character).
  Its elements now read '1' and '0' in every read form: index, slice,
  'POS, comparison, and element of an array of such arrays. xsim agrees
  (tests/fixtures/compliance/vhdl_enumeration_string_literal_width_20261128.vhd).
- The implicit MINIMUM (L, R: T) and MAXIMUM (L, R: T) return T (5.2.6),
  also for the anonymous type of an interface object written with an
  unspecified type indication (6.5.2). `integer(minimum(V, V - 1))` used
  to be FSIM-ELAB-VHCONV-003 because the call had no value domain; it now
  converts the operands' value. The value is the LRM's: xsim does not
  elaborate subprograms with unspecified-type parameters (see m42 wA).
- TO_SLV, TO_SULV, TO_STDLOGICVECTOR and TO_STDULOGICVECTOR of a UFIXED
  or SFIXED value (G.4, the fixed_generic_pkg body) return a
  STD_ULOGIC_VECTOR (ARG'LENGTH-1 downto 0) holding the argument's
  elements unchanged ('X' and 'H' included). They used to be
  FSIM-ELAB-VHOVER-001. The result can be indexed (`TO_SLV(U)(4)`). xsim
  agrees (tests/fixtures/compliance/vhdl_fixed_to_slv_20261128.vhd).
- The lowerer's record element readers select elements by the positions
  analysis and typing stored (Name::element_positions, the aggregate
  element-choice positions, AggregateAssociation::record_element). They
  match elements of two record types by RecordElement::symbol, and find
  element constraints by the element's lexical identifier (15.4.3). They
  used to compare spellings case-insensitively (F-K-V111e). A record
  aggregate association whose HIR carries a choice spelling but no choice
  expression and no stored element is an inconsistent payload, reported as
  FSIM-ELAB-VHAGG-002; no source produces one.

## Metavalue composite generic actuals, record elements by stored position in elaboration and VHPI, top-unit index (BD2 wave m43 wN)

- A composite generic actual (or a composite generic default that calls a
  function) that elaboration evaluates (IEEE 1076-2019 6.5.6.2, 14.4.2.1)
  takes the value the evaluation gives, whatever values of the formal's
  subtype its elements have: a STD_LOGIC_VECTOR actual `f(1)` returning
  "0HX0" used to be FSIM-ELAB-GENERIC-004 ("not a locally static packed
  value") because a value with a digit other than '0' or '1' was taken for an
  incomplete evaluation (F-K-V126, hierarchy part). An evaluation that does
  not complete gives no value, as before.
- Elaboration and VHPI select a record element (5.3.3, 8.3, 9.3.3.2) by the
  position typing stored for it by the element's lexical identity (15.4,
  Name::element_positions), not by its spelling: the element a port actual
  `r.f` (and `r.q.y`, each suffix in turn) denotes, the element-name choices
  of a static record aggregate, the elements of a record aggregate a VHPI
  constant takes, the members of an elaborated record type VHPI refines
  its fields from, and the selected names VHPI makes for every element
  (vhpiSelectedNames) or for a signal parameter's element chain (F-K-V111e).
  A VHPI name query (vhpi_handle_by_name) still matches the foreign
  program's text against the element names. Elaboration writes and compares
  each step of an element constraint's path (5.3.3.1) as the element's
  lexical form (15.4: basic identifier folded, extended identifier exact),
  the text of RecordElement::symbol, and finds the element a step names by
  its symbol. Results are unchanged on every existing test; records with
  elements f and \F\ need the other owners' conversions too.
- A record element named by an extended identifier keeps it as written,
  backslashes included, wherever elaboration and VHPI name the element
  (15.4.3, 19.4.3): the member of the elaborated record layout (the names
  of mode-view endpoints and of dumped record members) is the element's
  lexical form (basic folded, extended as written) instead of the decoded,
  case-folded name, and a VHPI record field's vhpiNameP / vhpiCaseNameP is
  `\F\` (a basic identifier's vhpiNameP stays upper case). The elements f
  and \F\ were both `f` before, so a mode view with `f : out; \F\ : in`
  gave both endpoints one name (FSIM-ELAB-VHVIEW-007) and VHPI could not
  tell them apart. Elaboration selects the element-constraint path, the
  formal parts of a port group (specialization of a record port from its
  parts) and the VHPI formal part of an individually associated port by
  the position analysis stored for each choice
  (AggregateAssociation::record_element), never by its spelling.
- Top-unit selection (13.2, 15.4) looks a requested top up in one index per
  library, keyed by the identifier's lexical form (basic identifiers folded,
  extended identifiers exact), instead of walking the library's units for
  each requested top; the units chosen are the same.

## PSL report clauses, STRING and BOOLEAN_VECTOR elements in generate conditions (BD2 wave m43 wO)

- A PSL assert or cover directive is `assert Property [ report String ] ;`
  (`cover Sequence [ report String ] ;`, IEEE 1850-2010 7.1.1, 7.1.4;
  IEEE 1076-2019 11.5 NOTE 4). The reserved word `report` ends the property.
  The parser used to keep the report clause inside the property, so
  `assert always (x = y) report "m";` failed although x = y held (the
  property became `(x = y) report "m"`, read as FALSE). The property now
  holds or fails by itself (m43_psl_report_clause). A report clause on an
  assume or restrict directive, and a severity clause on any PSL directive,
  are FSIM-VHDL-PSL-006: neither is in the PSL directive grammar. The
  report String is parsed and checked but not yet shown. Showing it is
  scheduled for round m44: the String will be the whole message, at
  severity error.
- An element of a STRING constant or generic constant is globally static
  (IEEE 1076-2019 8.4, 9.4.3), so it can select an if-generate branch:
  `if s(2) = 'y' generate`. The value is the CHARACTER at the index's offset
  in the object's index range, ascending or descending, and a generic uses
  its actual's bounds. The same holds for an element of a generic or
  constant of the compiler-served type BOOLEAN_VECTOR (16.3), whether the
  generic takes its default, a constant actual or an aggregate actual.
  Both used to fail with FSIM-ELAB-GEN-001 "cannot evaluate compiled VHDL
  conditional-generate condition"
  (m43_generate_string_boolean_vector_elements; Vivado xsim 2025.2.1
  agrees). A generic of STRING type that takes its default reads the
  default's characters. Element, attribute and slice forms that elaboration
  still cannot evaluate stay FSIM-ELAB-GEN-001. They are never given a value:
  an element or 'LEFT/'LENGTH of an unconstrained STRING constant or of a
  STRING generic with an unconstrained default, a slice `s(1 to 2)`, and a
  STRING constant initialized by an aggregate.
- The FSIM-ELAB-GENERIC-008 scalar subtype check read the packed value of
  an array generic as a scalar. A BOOLEAN_VECTOR formal's subtype has the
  domain of its element, BOOLEAN, so an actual (TRUE, FALSE), packed as the
  integer 2, failed the BOOLEAN range 0..1 and was rejected. A scalar
  constraint applies only to scalar formals (IEEE 1076-2019 5.3.2, 6.5.6.2).
  The scalar check now skips every array subtype, which it identifies by the
  subtype's stored type, so no element type is affected. The length of a
  composite actual is still checked as before.
- An element of an array of STD_ULOGIC (STD_LOGIC_VECTOR and any declared
  one-dimensional array of STD_ULOGIC) is any of the nine STD_ULOGIC
  literals (IEEE 1076-2019 16.7). A string literal such as "0HX0", or a
  positional aggregate such as ('0', 'H', 'X', '0'), used as a generic
  actual or a constant value, keeps each element as written. A generate
  condition compares two such arrays element by element (9.2.3): 'H' equals
  only 'H', and 'X' equals 'X'. A generic actual with metavalues, an
  aggregate in a generate condition, and the elements of such generics used
  to fail with FSIM-ELAB-GEN-001 (m43_generate_std_ulogic_literal_values).
  In one case Vivado xsim 2025.2.1 differs. During elaboration it evaluates
  `if g /= "0110" generate` with g = "0H10" as FALSE, as if 'H' were '1',
  but its own process reads the same `g /= "0110"` as TRUE. fsim follows
  16.7: 'H' and '1' are distinct values.
- A matching case statement (`case?`, IEEE 1076-2019 10.9) selects the
  alternative whose choice gives "?=" = '1' with the selector. A '-' choice
  element matches any element, 'H' matches '1', and 'L' matches '0'
  (16.7). Elaboration's evaluator used to compare the choice with the
  selector by ordinary equality. That gave no wrong value only while
  choices containing '-' could not be evaluated. With the change above,
  `check_case("110")` against `when "1--"` returned FALSE (nvc issue643,
  vhdl-compliance tb_matching_case). Elaboration now compares by "?=". A
  scalar selector, and a selector that is held only as an integer, are left
  to run time (m43_matching_case_elaboration). Vivado xsim 2025.2.1 selects
  the generate branches the same way, but its process reads
  check_case("0H1") as FALSE.
- A record constraint addresses each record element by the element's own
  identifier (IEEE 1076-2019 5.3.3, 15.4.3). For subtype
  vrec(f(0 to 1), \F\(0 to 4)), v.\F\'LENGTH is 5 in array bounds and
  generate conditions (m43_record_element_constraint_lexical_steps; xsim
  agrees). Elaboration's evaluator now finds an element's constraint by the
  element's stored lexical identity. The same read inside a process is
  converted by the lowerer's reader, which is wave m43 wE's change.
- A generic of a record type takes its actual's elements (IEEE 1076-2019
  6.5.6.2, 8.3). The elements may include a one-dimensional array of BIT
  or STD_ULOGIC, such as `f : integer; h : std_logic_vector(0 to 4)`. A
  selected name gr.f or gr.h then selects the element's value in an array
  bound or an if-generate condition. Elaboration used to read such an
  actual only when every element was a scalar. Any other actual failed with
  FSIM-ELAB-GEN-001, the m42 baseline included
  (vhdl_record_element_collision_generics_20261128 with distinct element
  names).

## Subprogram-call formal parts, mixed-record parts, block out and buffer port groups, VHPI scalar formats on arrays (BD2 wave m43b wR1)

- A call that associates a record formal part by part (`func(r.x => 1,
  r.y => 2)`, `Proc1(P.a => V.b, P.b => V.a)`, `update(r.x => a, r.y => b)`
  with a signal formal; IEEE 1076-2019 6.5.7.1) names each part by the
  element of the formal's record type, which the chosen overload decides
  (4.2.2.1, 12.5). Typing now stores that element's position on each part
  once it has chosen the callee (AggregateAssociation::record_element and
  the choice's Name::element_positions), and for a nested part (`r.e.g`)
  by the record type of element e, as analysis does for the port maps. The
  readers of these positions found none after wave m43 (which deleted
  their spelling comparison), so such calls failed with FSIM-ELAB-VHAGG-003
  or FSIM-ELAB-VHPROC-022 (vests tc133 tc158, nvc func21 signal27 vests47,
  vhdl_individual_association). Values are those of wave m42.
- A record element of a record held as STD_ULOGIC values (a record mixing
  INTEGER and STD_LOGIC_VECTOR elements) is selected as a value of the
  element's type (5.3.3, 8.3). The interpreter used to take an INTEGER
  element's bits with their STD_ULOGIC codes, and failed with FSIM-RUN-0001
  ("VHDL integer operand contains an unknown or high-impedance value") when
  the element took part in an arithmetic operation, such as `i.f + 1` in the
  leaf of vhdl_record_element_collision_binding_20261128. The output part
  of an individually associated port (`o.f => b_f`) is converted the same
  way. The static kernel gave the right values before and still does.
- A block statement's port of mode out or buffer may be associated part by
  part (6.5.7.1, 11.2): `port map (bo.a => ya, bo.v => yv, bo.n.x => yx)`.
  The port is a signal of its own, read back by a buffer port (6.5.2). Each
  part drives the whole signal it is associated with and is one source of
  that signal (14.7.3.1), selected by the position analysis stored for its
  formal part. fsim used to reject such a port map with
  FSIM-ELAB-VHBLOCK-002 (m43b_block_output_port_subelement_association,
  m43b_block_port_subelement_association_logic,
  vhdl_record_element_collision_ports_20261128; Vivado xsim 2025.2.1
  agrees). An inout port associated part by part is still rejected with
  FSIM-ELAB-VHBLOCK-002. Its effective value comes from its actuals, while
  only its own drivers give its driving value (14.7.3.2-3), and fsim does
  not yet compute that driving value from drivers of separate elements.
- vhpi_get_value and vhpi_put_value of a one-dimensional array in a
  scalar value format (vhpiIntVal, vhpiEnumVal, vhpiSmallEnumVal,
  vhpiLogicVal) read or deposit the array's element when the array has one
  element, and fail (-1 or a nonzero result, vhpi_check_error reporting
  vhpiError) when it has several elements or none. IEEE 1076-2019 23.19
  makes it an error only when the format "cannot be used to represent the
  value"; 22.4 lets an implementation read in formats other than the
  native one; 23.28 (NOTE) says a program does not update with a format
  that cannot represent all the values of the object's type. One element
  is represented without loss; whether a scalar format may stand for a
  one-element array is not specified, and this is the lead's decision on
  that point (m43b). fsim used to read the leftmost element of any array
  (`3` for a 5-element enumeration array whose first value has position
  3) and deposit into it. nvc issue1505 reads and deposits a
  std_logic_vector(0 downto 0) with vhpiLogicVal.
- Specialization (elaboration-time evaluation) selects a record element
  only by the position typing stored for the name (Name::element_positions,
  AggregateAssociation::record_element, 15.4.3). The transitional comparison
  of an element's spelling for names typing had not stored is deleted. In
  verify mode (FSIM_VERIFY_LOOKUP_INDEXES=1) a name without a stored position
  aborts; the full verify ctest and the vests, nvc and vhdl-compliance corpora
  meet none. Results are unchanged.
## Selected names in process sensitivity lists, nine-valued access objects, fixed_generic_pkg null and truncation reports (BD2 wave m43b wR2)

- A process sensitivity list is the sensitivity clause of the equivalent
  wait statement at the end of the process (IEEE 1076-2019 11.3). A
  selected name in it, such as `process (r.f)` or `process (p.\F\)` on a
  mode-view port (6.5.2, 8.3), now denotes the element it names, as it
  already did in `wait on`. The process resumes when that element changes
  and not when another element of the record changes. f and \F\ are
  distinct elements (15.4.3). Such a process used to fail with
  FSIM-ELAB-HIR-001 (vhdl_sensitivity_selected_names_20261128,
  vhdl_record_element_collision_mode_view_20261128; Vivado xsim 2025.2.1
  agrees). `wait on r.f` used to resume on an event on any element of r
  (a wrong count of resumptions); it now resumes only on an event on r.f
  (10.2).
- An inout formal of a record type associated subelement by subelement
  (`io.p => wp, io.q => wq`) has one driving value per scalar subelement,
  which only that subelement's drivers give (6.5.7.1, 14.7.3.2). A driver
  of io.p used to count as a source of io.q, so its 'U' resolved into
  io.q and the actuals read 'U' on both engines. They now read the
  resolved values ('0', 'H')
  (vhdl_inout_subelement_driving_values_20261128; xsim agrees).
- An access type may designate an object of a nine-valued subtype:
  std_ulogic, a constrained std_logic_vector, or a record with such
  elements (9.3.7, 16.7). An allocator without an initial value gives the
  object its subtype's default value, 'U' for each std_ulogic element
  (6.4.2.3). Reads and writes through p.all, p.e and p.all(i) keep all nine
  values. DEALLOCATE followed by a new allocator gives a new object. These
  types used to fail with FSIM-ELAB-VHACCESS-007, which is retired
  (vhdl_nine_state_access_objects_20261128,
  vhdl_record_element_collision_objects_20261128; xsim agrees).
- fixed_generic_pkg (G.4): a matching relational operator (`?=`, `?/=`,
  `?<`, ...) with a null UFIXED or SFIXED operand now prints the body's
  warning `"?=": null detected, returning X` and returns 'X'. It used to
  return '0' with no warning. IS_X of a null array is FALSE, because no
  element is a metavalue (16.7). It used to fail with FSIM-ELAB-VHLOGIC-002.
  TO_UFIXED and TO_SFIXED of a REAL, NATURAL or INTEGER outside the result
  range now print `TO_UFIXED(REAL): vector truncated` (and the
  TO_SFIXED(REAL), TO_UFIXED(NATURAL) and TO_SFIXED(INTEGER) forms) when
  the instance's no_warning is FALSE. A fixed operator's INTEGER or REAL
  operand, converted the same way, prints the same warning. The values were
  already right; only the warnings were missing
  (vhdl_fixed_null_truncation_reports_20261128; xsim prints the same values
  and warnings).

## Unresolved split inout formals, block inout port groups, dynamic null slice targets, wait sensitivity by stored names (BD2 wave m44 wF)

- An inout formal of a record of unresolved elements (BIT, BIT_VECTOR,
  INTEGER) can be associated subelement by subelement with parts of one
  signal, for example `io.p => w.q, io.q => w.p` or
  `io.p => x(0), io.v => x(1 to 2)`. Its leaf drives each element from a
  separate process (6.5.7.1, 14.7.2, 14.7.3.2). The static kernel used to
  take the formal's whole driving value from its first driver, so the
  actual parts read 'X', and an INTEGER part stopped the run with
  FSIM-RUN-0001. Now each element takes the value of the driver that drives
  it, as the interpreter already did
  (vhdl_inout_subelement_bit_driving_values_20261128; xsim agrees).
- An inout port of a block statement can be associated subelement by
  subelement (`io.p => wp, io.q => wq`, 6.5.7.1, 11.2). It is split the
  way an instance's inout formal is (14.7.3.2-3): its effective value
  comes from its actuals, and its driving value comes from its own drivers
  only, one per scalar subelement, which drives each part's actual. Such a
  port map used to fail with FSIM-ELAB-VHBLOCK-002
  (m43b_block_port_subelement_association_logic; xsim gives wp = '0',
  wq = 'H', and the block reads '0' and 'H').
- A slice whose bounds differ by a constant that makes it null, such as
  `x(m to m - 1)`, is a null slice whatever the run-time value of m
  (8.5). Assigning "" to it, by a variable or a signal assignment, changes
  nothing (10.6.2.1). Both forms used to fail with FSIM-ELAB-HIR-001
  (vhdl_null_slice_dynamic_target_20261128; xsim agrees).
- A wait statement's sensitivity list is now bound by the declarations its
  names denote, never by their spelling (10.2, 6.6.2, 15.4.3).
  `wait on \S\` resumes only on events on the extended identifier \S\,
  not on events on s; it used to resume on events on s. `wait on av`, where
  av is an alias of v(2), resumes only on events on v(2); it used to resume
  on events on any element of v
  (vhdl_wait_on_stored_names_20261128; xsim agrees).
- (patch wF-1) A null string literal "" associated with an unconstrained
  BIT_VECTOR formal is a positional aggregate with no elements (9.3.2,
  9.3.3.3): the formal takes the null range 0 to -1 and its 'LENGTH is 0.
  A run-time call used to fail with FSIM-ELAB-VHARRAYATTR-001
  (vhdl_null_literal_vector_actual_20261128; xsim agrees).
- (patch wF-2) TO_UFIXED and TO_SFIXED of a run-time REAL or INTEGER with
  fixed_wrap now follow the fixed_generic_pkg body (G.4). A value beyond
  the range is taken modulo 2**(left_index+1); for a negative value the
  magnitude is taken modulo, then negated in two's complement. A carry
  from round_fixed is dropped, and the "vector truncated" warning is
  printed. A fixed operator's run-time INTEGER or REAL operand under an
  instance whose fixed_overflow_style is fixed_wrap converts the same way.
  Both used to fail with FSIM-ELAB-VHFIX-001
  (vhdl_fixed_wrap_runtime_conversion_20261128; xsim agrees).
## Length mismatches reported as length mismatches, packed dimensions over non-packed types (BD2 wave m44 wY)

- A VHDL subprogram call whose actual has another length than its
  constrained array formal (`p("101")` for `x : bit_vector(3 downto 0)`)
  calls the subprogram overload resolution chose: 12.5 does not read
  lengths, and the actual does not belong to the formal's subtype (4.2.2.1,
  14.6). It is now FSIM-ELAB-VHARRAY-006 "the actual of a VHDL constrained
  array formal does not have the formal's length"; it used to be
  FSIM-ELAB-VHOVER-005 (procedure) or FSIM-ELAB-VHOVER-002 (function) "no
  matching overload". xsim 2025.2.1: VRFC 10-666 (fixtures
  vhdl_procedure_actual_length_20261128, vhdl_function_actual_length_20261128).
- A positional array aggregate without others has as many elements as its
  associations (9.3.3.3). With another length than its fully constrained
  context it is a length mismatch: FSIM-ELAB-VHINIT-002 when it is an
  object's initial value (14.4.2.5), FSIM-ELAB-VHARRAY-006 elsewhere (an
  actual, an assignment value). It used to be FSIM-ELAB-VHARRAYAGG-005
  "missing an index" (fewer elements) or FSIM-ELAB-VHARRAYAGG-004 "too many
  positional values" (more). A named aggregate without others that is an
  initial value, `(0 => '1', 1 => '0', 2 => '1')` for bit_vector(3 downto
  0), is FSIM-ELAB-VHINIT-002 too (was FSIM-ELAB-VHARRAYAGG-006); elsewhere a
  named aggregate keeps FSIM-ELAB-VHARRAYAGG-006. xsim 2025.2.1: VRFC 10-666
  for each (fixtures vhdl_*_aggregate_*_length_20261128,
  vhdl_positional_aggregate_long_initializer_20261128).
- A slice with bounds known only at run time and another length than its
  target (`w := v(n downto 0)`, n = 5, w 4 elements; 8.5, 10.6.2.1) fails
  with "VHDL array length does not match its target's length" when the
  statement runs; it used to fail with "VHDL integer subtype range check
  failed". n is no static expression (9.4), so the error stays a run-time
  one (owner rule V69 option B); xsim 2025.2.1 reports it at elaboration
  (VRFC 10-666, it propagates the variable's initial value; fixture
  runtime_errors/vhdl_dynamic_slice_length_20261128).
- A process whose declaration reported its own error (the initial value
  length mismatch FSIM-ELAB-VHINIT-002 of `variable v : bit_vector(3 downto
  0) := "101"`) is no longer followed by two FSIM-ELAB-HIR-001 "could not be
  lowered" errors for the same process (fixture
  vhdl_variable_initializer_length_only_20261128). A process lowering that
  reported an error never adds the process-level FSIM-ELAB-HIR-001.
- SystemVerilog packed dimensions after an integer type of predefined width,
  a real type, string, chandle, event or a type reference (IEEE 1800-2023
  7.4.1, A.2.2.1) are FSIM-SV-SEM-424 in every declaration form: an event
  declaration (`event [1:0] e;`), a typedef (`typedef int [1:0] t;`,
  `typedef event [1:0] t;`, `typedef type(x) [1:0] t;`), a structure member
  (`struct packed { int [1:0] m; }`, `{ real [1:0] m; }`), a class property
  and a subprogram formal (`int [1:0] a`, `event [1:0] a`), reported once
  with no error following from it. These used to be FSIM-SV-PARSE-001 with
  cascaded PARSE/UNSUPPORTED/SEM-411 errors, or FSIM-SV-UNSUPPORTED-028/024.
  xsim 2025.2.1 xvlog rejects each (VRFC 10-3184 or a syntax error; fixtures
  elaboration_errors/sv_packed_dimensions_*_20261128).
## Extended identifiers keep their own identity, range-choice aggregate bounds, recursive slice actuals, local-package protected bodies (BD2 wave m44 wX)

- Each VHDL declaration keeps the identifier its own name token writes
  (IEEE 1076-2019 15.4.3: \s\ and s are different identifiers). The
  written form used to be taken per design unit from the first
  declaration with the same decoded name, so a later basic s took the
  identity of an earlier \s\. A process variable s beside an architecture
  \s\ then bound reads of s to a package constant s visible by a use
  clause (silent wrong value: '1' for '0'), and an inner \s\ beside an
  outer s, a generic \g\ beside a port g, a parameter \x\ beside a
  constant x or a block signal \s\ beside an architecture s were rejected
  (FSIM-VHDL-NAME-001/NAME-004/SEM-014). The parser's duplicate checks
  (SEM-002/003/013/014/019/020/036/042/044/050/052/071/083/091/093/094/100)
  compare identities, so `signal s` beside `signal \s\` is accepted. A
  record aggregate choice `\F\ =>` names the element \F\ (9.3.3.2); it
  used to be folded to f and rejected with FSIM-ELAB-VHAGG-003 "no
  element 'f'" (vhdl_extended_identifier_hiding_20261128,
  vhdl_extended_identifier_regions_20261128; xsim agrees;
  vhdl_extended_identifier_local_package_20261128, values from the LRM:
  xsim does not simulate a package in an architecture).
- An array aggregate with one range choice and no others choice (9.3.3.3)
  has the bounds of its smallest and largest choice and, without a
  constrained context, the direction of the index subtype when its
  expression is of the element type: `constant c : bit_vector := (3 downto
  0 => '1')` is 0 to 3 (it was 3 downto 0). A qualified expression whose
  type mark is a constrained subtype is a context: `w4'(0 to 3 => '1')`
  with w4 = bit_vector(3 downto 0) is 3 downto 0 (it was 0 to 3). An
  allocator `new bit_vector'(3 downto 0 => '1')` used to fail with
  FSIM-ELAB-HIR-001; it gives a 0 to 3 object "1111"
  (vhdl_aggregate_range_choice_bounds_20261128; xsim agrees). Changed
  result: an allocator of an access type whose designated subtype is
  bit_vector(3 downto 0) with that operand is now FSIM-ELAB-VHACCESS-023
  (the 0 to 3 value does not belong to the designated subtype, 9.3.7,
  5.3.2.2; xsim relabels it). vhdl_access_subtype_satisfied wrote that
  form as legal; it now qualifies the aggregate with a constrained
  subtype bv4 (3 downto 0, 9.3.3.3 i)).
- A recursive function whose recursive actuals are slices with a bound
  held in a local variable (`bsum(v(v'left to m - 1))`) used to fail with
  FSIM-ELAB-HIR-001; each call gives its formal the slice's index range
  (4.2.2.2) (vhdl_recursive_slice_local_bounds_20261128; xsim agrees).
- A protected type declared in a package declared in an architecture, with
  its body in that package's body, used to fail with
  FSIM-ELAB-VHPROTECTED-006 "has no body" (and VHOVER-005 on method calls
  of an architecture shared variable of that type): the body now finds its
  declaration through the package region (12.1, 5.6.3)
  (vhdl_local_package_protected_shared_20261128, values from the LRM:
  xsim does not simulate a package in an architecture). Objects declared
  in such a package itself are not yet elaborated (open).
- A package declared in a protected type body (VHDL-2019 5.6.3) or in a
  sequential block statement (10.15), and a use clause in a sequential
  block's declarative part (12.4), used to be rejected with
  FSIM-VHDL-UNSUPPORTED-055 / FSIM-VHDL-UNSUPPORTED-056: the package's
  declarations now elaborate, are visible by selection and by a use clause
  (vhdl_protected_body_local_package_20261128,
  vhdl_sequential_block_local_package_20261128; values from the LRM: xsim
  2025.2.1 rejects both forms, XSIM 43-4187 and 43-5639).
- A static index of a null-range array constant (`string(1 downto 3)`)
  read during elaboration is FSIM-ELAB-VHARRAYSEL-003 (every index is
  outside a null range, 8.4); it used to fall through to the run-time
  index check because the bound test ignored the direction.
- FSIM-ELAB-VITAL-003 is retired: typing checks every VITAL call's actuals
  before lowering, so the lowering site reports an internal failure
  (FSIM-ELAB-HIR-001) guarded by FSIM_VERIFY_LOOKUP_INDEXES.
## NUMERIC_STD and NUMERIC_BIT on operands of run-time length, zero divisors, concatenation of slices with run-time bounds (BD2 wave m44 wV)

- The functions of IEEE.NUMERIC_STD and IEEE.NUMERIC_BIT (IEEE 1076-2008
  16.8.5; their bodies, G.2, are normative) now take UNSIGNED and SIGNED
  operands whose lengths are known only when they are evaluated (locals of
  a subprogram sized by an argument or by the length of a STRING argument,
  14.4.2.5), mixed with static vectors, elements and integers: "+", "-",
  "*", "/", "rem", "mod", "abs", unary "-", "=", "/=", "<", "<=", ">",
  ">=", STD_MATCH, SHIFT_LEFT, SHIFT_RIGHT, ROTATE_LEFT, ROTATE_RIGHT,
  "sll", "srl", "rol", "ror", "sla", "sra", RESIZE, and TO_UNSIGNED /
  TO_SIGNED with a run-time SIZE. Each result has the length, index range
  (SIZE-1 downto 0, a null array as 0 downto 1) and value the body gives,
  including its metavalue and null rules and its warnings ("metavalue
  detected", "null argument detected", "vector truncated", "Quotient
  Truncated", ...). Such operations used to fail with FSIM-ELAB-HIR-001.
  The result is never resized: assigned to an object of another length it
  is the run-time length error of 10.6.2.1
  (m44_runtime_sized_numeric; Vivado xsim 2025.2.1 agrees except for "/"
  and "mod" (L: NATURAL; R: UNSIGNED) when L needs more elements than R,
  where the body computes in UNSIGNED_NUM_BITS(L) elements and gives 2 and
  1 for 23 / "1011" and 23 mod "1011", and xsim's built-in package gives 0).
- TO_INTEGER of a type conversion of such an object, such as
  `to_integer(unsigned(v(w - 1 downto 0)))` with v a STD_LOGIC_VECTOR of
  run-time length (9.3.6), now gives the value. It used to fail with a
  wrong FSIM-ELAB-VHOVER-001 ("ambiguously matches visible overloads").
  The elaboration unit test test_vhdl_dynamic_width_formal_remains_unresolved,
  which expected the design to be rejected with FSIM-ELAB-HIR-001, now
  checks the value 6 (xsim agrees).
- A NATURAL actual outside NATURAL, such as a negative SIZE or COUNT, is
  the run-time subtype error of the formal (5.2.1, 14.7.3.4). NUMERIC_STD's
  "rem" (L: NATURAL; R: UNSIGNED) assigns the remainder to a variable of
  L's length without RESIZE: a null R, or an L that needs more elements
  than R has, is the body's length error (10.6.2.1).
- "/", "rem" and "mod" by a zero divisor (CHANGED RESULT): the body's
  DIVMOD reports "NUMERIC_STD.DIVMOD: DIV, MOD, or REM by zero" (severity
  error; NUMERIC_BIT likewise). When the divisor is no longer than the
  dividend, DIVMOD then indexes its quotient out of range, a fatal run-time
  error. When it is longer, DIVMOD reports "internal error in the division
  algorithm" once per '1' element of the dividend and returns a quotient
  of '1' elements and the dividend as the remainder. This holds for
  operands of static length too: the static lowering used to return an
  all-'X' result with no report. (m44_numeric_zero_divisor; xsim's
  built-in package stops at the first report with a severity failure.)
- A slice whose bounds are known only at run time of an object of static
  length, as an operand of a concatenation, such as
  `x(n to 3) & x(0 to n - 1)` (8.5, 9.2.5, F-K-V142): each bound is
  checked against the prefix's index range when the slice is evaluated, a
  null slice contributes no element, and the concatenation has the length
  of its operands. It used to fail with FSIM-ELAB-HIR-001
  (m44_dynamic_concatenation; xsim agrees).
## Typed PSL Booleans, built-in functions, report Strings, verification-unit binding (BD2 wave m44 wP)

- Each maximal HDL Boolean of a PSL property (IEEE 1850-2010 5.1.2) is now
  a VHDL condition of its unit (IEEE 1076-2019 9.2.9), parsed with the VHDL
  expression parser and typed like any other expression. Overload
  resolution picks the visible "=" (a user "=" of a user type too). The
  predefined STD_ULOGIC "=" is the enumeration equality, so 'X' = 'X' is
  TRUE and 'H' = '1' is FALSE. Integers, vectors, records and function calls
  have their VHDL values. These Booleans used to be sampled by name as
  scalar truths: a user "=" was ignored, 'X' = 'X' read FALSE and 'H' read
  as '1'. Integer and vector operands were rejected with FSIM-VHDL-PSL-012,
  and function calls read as unknown, so FALSE
  (m44_psl_scalar_conditions, m44_psl_typed_leaves; the leaf values were
  checked on Vivado xsim 2025.2.1 with the equivalent clocked VHDL
  assertions).
- The clock of a directive is a condition too, so any condition is
  accepted, including `clk'event` on a NATURAL signal. A clock used to be
  FSIM-VHDL-PSL-011 unless it sampled a scalar Boolean, bit or logic
  name. `clk'event and clk = '1'` and `rising_edge(clk)` are different
  clocks: they differ on 'X' -> '1'.
- The built-in functions (1850 5.2.3) are evaluated in the compiled
  kernel. prev(e [, n]) is the value of e at the n-th previous tick of the
  directive's clock. Before that tick it is the initial value (5.2.3.1).
  stable(e) is prev(e) = e, rose(e) is prev(e) = '0' and e = '1', and
  fell(e) is prev(e) = '1' and e = '0' (5.2.3.3-5.2.3.5); each uses the
  visible "=". countones() counts the bits that are '1'; a bit with an
  unknown value is ignored (1850 3.1: any value other than 0 or 1, so 'H'
  too). onehot() and onehot0() count the same way, and isunknown() is TRUE
  when a bit is neither '0' nor '1' (5.2.3.7, 5.2.3.8, 5.2.3.11). These
  functions used to give FALSE or 0. A prev() Number that is not a
  positive static integer is FSIM-VHDL-PSL-014.
- A directive's report String (1850 7.1.1, 5.1.5) is a VHDL expression of
  type STRING, evaluated at the tick of the failure. When the directive
  fails, the String is the whole message at severity error
  (`error[FSIM-HDL-REPORT]: limit n=2`). Without a report clause the
  message is unchanged.
- A verification unit bound to an entity (`vunit v (e)`) applies to every
  architecture of e in its design file, and one bound to `e(a)` applies
  to architecture a (1850 7.2, 7.2.1). Its names denote the declarations
  visible in each architecture it is copied into. Such a unit used to
  compile, but its directives never fired, because their names were
  looked up by spelling across the design. A directive of an entity's
  statement part applies to every instance of the entity
  (m44_psl_vunit_binding; xsim agrees on the equivalent assertions).
- A PSL declaration is a declarative item (1076-2019 3.2, 3.3.2, 6.1). It
  is checked where it is declared even when no directive uses it. Its
  Booleans are typed as conditions in its region. In a parameterized
  declaration (1850 6.3.1), the names that are not formals are checked.
  FSIM-VHDL-PSL-011, -012 and -017 are retired; typing's own codes report
  these errors: a clock that is no condition (formerly -011) and a Boolean
  that is none (formerly -012) are FSIM-VHDL-TYPE-001, and a name with no
  visible declaration (formerly -017) is FSIM-VHDL-NAME-001. A declaration
  that no directive used was not checked before, so an undeclared name in
  it used to compile (analysis_errors/m44_psl_declaration_*).
- A Bit type, BIT or STD_ULOGIC and its subtypes, is a PSL Boolean in
  every VHDL edition (1850 5.1.1, 5.1.2). Its True is '1', and 'H' for
  STD_ULOGIC (1850 clause 3), the same mapping as 2008's condition
  operator. The baseline sampled such a leaf by name. The typed leaves of
  this wave first applied only the 2008 condition operator, so a
  STD_ULOGIC leaf of a VHDL-93 unit (`assert always x or y`) became
  FSIM-VHDL-TYPE-001. That is fixed before the merge
  (m44_psl_bit_type_booleans_93, nvc psl1, psl2, psl5 and psl6; the values
  were checked on Vivado xsim 2025.2.1).
- S'DELAYED(T) is an implicit signal (1076-2008 16.2.3). A wait on it, and
  a wait until a condition that names it (`S'DELAYED(0 ns)'EVENT`), has
  the implicit signal in its sensitivity set, not S (10.2, 11.3). Such a
  wait used to resume on S's events, one delta before the implicit signal
  is updated. A wait until S'DELAYED(0 ns)'EVENT therefore never resumed,
  and a wait on S'DELAYED(0 ns) read the old value
  (m44_delayed_event_sensitivity, nvc psl3; checked on xsim).
- A sequence instance is a sequence (1850 6.1.1, 6.2.1.1): a directive
  whose property is a sequence, written or through a sequence
  declaration (`assert {req[*2]}`), holds where the sequence matches and
  fails where no match remains possible. A written `{b[*2]}` used to fail
  at the first tick the second b could not yet be sampled at.
- Save and restart (1076-2019 20.7-20.9) keep the PSL attempts in progress,
  the sample history they read, the coverage counts and the directive
  controls (run-state section app.vhdl_psl); the sampling processes keep
  their prev() registers. A restart used to drop the attempts active at the
  save, and their failures were never reported (run_state application
  test, both engines).
- Unsupported constructs are FSIM-VHDL-PSL-020: ended(), nondet() and
  nondet_vector(); the union expression; the clock argument of prev(),
  stable(), rose() and fell(); a built-in function in a clock or an
  async_abort condition; the clock of a subproperty; and a verification
  unit bound to a design unit of another design file. Before, such a vunit
  was rejected with FSIM-VHDL-PSL-011. Binding across files is scheduled
  for round m45 (F-K-V153). A verification unit with no binding is still
  FSIM-VHDL-PSL-001. 1850 7.2 leaves the use model of unbound units to the
  tool (lead decision).
## Class typedefs through a written specialization, specialization-bound override arms, class member updates (BD2 wave m44 wU)

- A typedef in a parameterized class whose type depends on the class's
  parameters now names the type of the specialization written in the
  selection (IEEE 1800-2023 6.18, 8.25.1). Example: `D #(bit)::type_id`,
  with `typedef D #(P) this_type; typedef R #(this_type) type_id`.
  `D #(bit)::type_id::create()` now calls the static method of
  R #(D #(bit)). It used to name R's default specialization, and the
  elaboration stopped with FSIM-ELAB-HIR-001. This holds for a typedef of
  the class's own type used as an actual too
  (sv_class_typedef_through_specialization; xsim agrees).
- An override of a virtual method is a dispatch arm of a call only when a
  specialization of its class derives from the call's specialization
  (8.20, 8.25). Every specialization is materialized at elaboration.
  Example: `S #(T) extends P #(string, T)`, whose `get` indexes with a
  string, is no arm of a call through a `P #(int, int)` handle. That call
  now lowers; it used to stop the elaboration with FSIM-ELAB-HIR-001
  (sv_class_override_specialization_arms; xsim agrees).
- Three class forms now lower as generated code. They used to stop the
  elaboration with FSIM-ELAB-HIR-001 (sv_class_member_update_forms; xsim
  agrees):
  - an increment or decrement of a static class property inside an
    expression (`id = g_id++`, IEEE 1800-2017 11.4.2, 8.9);
  - a property initializer `C #(T) h = new(...)` of a parameterized class
    type, which now constructs the property's specialization (8.8, 8.25);
  - `delete`, `push_front`, `insert` and `pop_back` of a queue or
    associative array of class handles held by an object (`q.delete()` in
    a method, 7.10.2, 7.9.1).

## Drivers of the longest static prefix of a run-time indexed target (BD2 round m45)

- A signal assignment statement drives the longest static prefix of its
  target name (IEEE 1076-2008 14.7.2, 8.1). For `s(3 downto 0)(i)`, with
  `i` known only at run time, that prefix is `s(3 downto 0)`. The process
  now has drivers for s(3 downto 0) only, as for a static slice. It used to
  drive all of `s` (F-K-V32):
  - when another process drives `s(7 downto 4)` of a `bit_vector`, the
    elaboration no longer stops with FSIM-ELAB-DRV-001 (6.4.2.3). The value
    is 10100001 for i = 0 and "1010" from the other process.
  - for a `std_logic_vector`, each element now resolves from the processes
    that drive it (14.7.3.2). The 'U' defaults of the indexed process no
    longer reach s(7 downto 4). The value is 1010UUU1; it used to be
    UUUUUUU1.
  - The same holds for an ascending prefix and for a slice of an array of
    vectors indexed at run time: `m(1 to 2)(k)` drives m(1) and m(2) only.
  Fixture m45_dynamic_index_static_prefix; Vivado xsim 2025.2.1 agrees.
- An index outside the slice's range (`i = 5` for s(3 downto 0)) is still
  an error when the target is evaluated (8.4, 8.5), a run-time failure
  (runtime_errors/m45_dynamic_index_static_prefix_range).
  - Vivado xsim 2025.2.1 reports "Index 5 out of bound 3 downto 0" when `s`
    has no other driver.
  - With a driver of s(7 downto 4), xsim skips the check and continues.
    fsim keeps the 8.4 error.

## PSL strong operators and VHDL-flavor bounds (BD2 round m45)

- The strong forms `eventually!`, `next!`, `next_a!`, `next_e!`,
  `next_event!`, `until!` and `before!`, and the strong SERE `{...}!`, are
  analyzed and evaluated (IEEE 1850-2010 4.2.1, 6.1.2, 6.2.1.3, 6.2.1.6).
  - The `!` written directly after the reserved word, or after the SERE's
    closing brace, belongs to the operator. VHDL text reads `!` as the
    replacement of `|` (IEEE 1076-2008 15.10).
  - Since m44 every strong form stopped the analysis with
    FSIM-VHDL-PARSE-035 and FSIM-VHDL-PSL-006.
  - Before that, `eventually! b` and `next! b` evaluated `! b` and always
    failed (F-K-V166).
- A temporal or repetition bound written with the VHDL-flavor RANGE_SYM
  `to` (`next_e[1 to 3]`, 4.3.2.7) now has both its bounds. It used to be
  read as the bound 1, so `req -> next_e[1 to 3] ack` failed when ack
  followed two cycles later.
- An attempt of a strong operator whose obligation is still open when the
  run ends fails (4.4.6.1).
- Fixture m45_psl_strong_operators. Its sampled values were checked on
  Vivado xsim 2025.2.1 with the equivalent clocked VHDL; xsim has no VHDL
  PSL.

## Index ranges of a constrained port formal (BD2 round m45)

- A port formal of a constrained subtype has its own index ranges, also
  when it shares its actual's signal (IEEE 1076-2008 6.5.6.3, 6.5.7.1).
  Example: `p : out bit_vector(11 downto 8)` associated with
  `s(3 downto 0)`.
  - `p(9)` is the element of s matched to it by position, s(1).
  - Writes and reads through such a formal of any mode, with a constant or
    a run-time index, used to check the index against the actual's range
    (3 downto 0) and stop the run with FSIM-RUN-0001 (F-K-V25).
  - An alias of such a formal with other ranges selects the same elements
    (6.6.2).
- Fixture m45_port_formal_own_index_range; Vivado xsim 2025.2.1 agrees.
- The inout block port associated element by element
  (`v(0) => io(0), v(1) => io(1)`, F-K-V24) has been fixed since m44. It is
  now pinned by m45_block_port_inout_indexed_parts (xsim agrees).

## Run-time check failures, PSL directive attempts, function result checks, run-time numeric sizes (BD2 round m45)

- A failed VHDL language check now ends the run with one diagnostic,
  `file:line:col: fatal[FSIM-RUN-CHECK]: <message>; process '<name>'`
  (F-K-V174, F-K-V177; owner-approved form). This covers value ranges,
  index ranges, lengths, null access and division by zero (IEEE 1076-2008
  5.2.1, 5.3.2.2, 8.4, 8.5, 9.2, 10.6.2.1).
  - The location is the statement that executes the check. It used to be
    an internal process and instruction.
  - The same failure is no longer also printed as a report line.
  - Index checks say "VHDL index is outside the index range of its prefix".
  - Fixtures runtime_errors/m45_run_check_*: Vivado xsim 2025.2.1 reports
    the range and length failures at run time. For the index, null-access,
    slice and division fixtures, xsim reaches PASS; fsim keeps the LRM error.
- PSL directives (IEEE 1850-2010 7.1.1, 7.1.3, 4.4.5, 6.2.1.6; F-K-V176):
  - A `cover` directive starts one attempt at every tick.
  - An `assert` or `assume` whose property is a top-level `always` or
    `never` checks its operand at every tick.
  - Any other directive, `restrict` included, starts one attempt at the
    first tick of its clock.
  - Before, every directive started an attempt at every tick, so one
    failing cycle was reported by every attempt still running.
  - fsim.application.vhdl_psl expects the measured counts: 61 attempts,
    30 reports, `always request = '1'` failing only at the cycle where
    request is 0, and restrict_response one passing attempt
    (owner-approved). It also checks plain directives on both engines.
  - Fixture m45_psl_directive_attempts.
- The length or subtype check of a function's returned value is the
  check of the assignment that uses the call (10.6.2.1; F-K-V178,
  owner-approved).
  - A function whose return type is unconstrained returns its value
    converted to the result the call's context gives it. The lowerer marks
    that conversion's length check (VhdlShapedOperation::to_result and
    slice_result, Report and Assert result_conversion;
    Call::result_conversion for a returned call; runtime schema 143).
    Only a slice_result's length check is the call's; its index checks are
    the `return`'s. The marks add no operation and change no code the
    engines run.
  - A predefined operation whose result has an operand's length lowers
    that operand into the result itself, so the operand's conversion is
    marked too. These are the array logical operators (9.2.2), not, the
    shifts' left operand (9.2.4) and a 2019 conditional expression's
    values (9.2.10). Typing's applied operation decides; an operator
    overloaded by a declared function is a call.
  - A failed run-time check carries the process's active calls. The
    reporter climbs from a marked check to the caller's Call, and on
    through returned calls, so FSIM-RUN-CHECK names the statement that
    makes the call, not the `return`.
  - This holds for a whole object, a slice of a static or a run-time
    length object, a call (`return f(x);`), a concatenation, an aggregate,
    a type conversion, not, a logical operator, a shift and a conditional
    expression.
  - A check inside the returned value (an index or slice bound) still
    names the `return`.
  - So does the conversion to a constrained return type: 10.13 makes it
    an error "at the place of the return statement". Vivado xsim 2025.2.1
    makes no check there and prints PASS; fsim follows the LRM.
  - Fixtures runtime_errors/m45_run_check_function_length, _slice_length,
    _shaped_slice_length, _nested_length, _concat_length,
    _aggregate_length, _conversion_length, _not_length, _not_call_length,
    _and_length, _shift_length, _conditional_length and
    _constrained_length. xsim reports "Array sizes do not match" for all
    but the last.
- A type conversion to a STD.STANDARD array type (BIT_VECTOR, STRING,
  ...) of an object whose length is known only at run time is a
  conversion (9.3.6; F-K-V180, owner-approved for m45).
  - Analysis stores such a type mark as its STANDARD row, with no
    declaration. fsim read `bit_vector(u)` inside a subprogram as a call
    naming no visible function (FSIM-ELAB-VHNAME-001).
  - The conversion now takes its target subtype from typing.
  - STRING and another one-dimensional array of CHARACTER convert both
    ways, statically or at run-time lengths. fsim rejected STRING(c) of such
    an array in every context (an assignment, a return, a report, "="), and
    a CHARACTER-array conversion of a run-time STRING.
    - STRING(c) has c's characters and bounds; a constrained STRING subtype
      gives its own bounds (9.3.6 b), and a run-time length that does not
      match fails the conversion where it is evaluated.
    - A declared array of STANDARD's CHARACTER takes CHARACTER's element
      identity, as STRING does: its run-time-length values image as their
      characters (5.7) and convert to and from STRING.
    - Vivado xsim 2025.2.1 gives str4(c) the operand's bounds; fsim follows
      9.3.6 b).
  - A declared one-dimensional array converts to a constrained subtype of a
    STANDARD array type (BIT_VECTOR, INTEGER_VECTOR, BOOLEAN_VECTOR, ...)
    whose element type is its own, and back (9.3.6). fsim reported it "not
    closely related" (FSIM-ELAB-VHCONV-003): the STANDARD type has no array
    declaration to compare. A static length mismatch stays VHCONV-003; a
    run-time one fails where the conversion is evaluated.
  - Fixtures m45_standard_array_conversion_shaped (BIT_VECTOR and STRING
    targets, run-time lengths), m45_string_character_array_conversion
    (static), m45_standard_array_subtype_conversion, and
    runtime_errors/m45_run_check_string_subtype_conversion_length and
    _standard_subtype_conversion_length.
- An attribute name whose prefix is a type conversion
  (`BIT_VECTOR(u)'LENGTH`) is an error at analysis, FSIM-VHDL-TYPE-007
  (8.1: prefix ::= name | function_call; F-K-V181, owner-approved for m45).
  - fsim rejected it before only at elaboration (FSIM-ELAB-HIR-001).
  - Vivado xsim 2025.2.1 accepts it, which is an extension.
  - A qualified expression as a prefix (`T'(x)'LENGTH`) was already a
    syntax error (FSIM-VHDL-PARSE-120); xsim rejects it as well.
  - Fixture analysis_errors/m45_conversion_attribute_prefix.
- RESIZE's NEW_SIZE and TO_UNSIGNED's and TO_SIGNED's SIZE may be any
  NATURAL expression (16.8.5.3; F-K-V179).
  - A size known only at run time gives the result NEW_SIZE-1 downto 0
    then. The target's length is checked when the assignment executes.
  - The attribute of such a call (`resize(a, n)'length`) reads the result.
  - fsim used to stop elaboration with FSIM-ELAB-VHNUM-002.
  - Fixtures m45_numeric_dynamic_size and
    runtime_errors/m45_run_check_numeric_dynamic_size; xsim agrees.

## Containers held by class objects, class enumeration typedefs (BD2 round m45)

- The array locator methods of a queue held by an object
  (`st.q.find_index with (...)`, IEEE 1800-2023 7.12.1) are lowered from
  the held container (F-K-SV47).
- `num()` and the other query methods of a held container
  (`$sformatf("%0d", obj.aa.num())`) have their int width (7.9.1).
- A string element of a container held by an object
  (`st.names[7] = "seven"`, 7.4, 7.8) is written as a string (F-K-SV48).
- An enumeration typedef selected from a class (`C::t`, `p::C::t`,
  `C#(8)::t`; 8.23, 8.25.1) keeps its name and the specialization's actuals
  (F-K-SV49). Its values keep their literals and methods (6.19.5), in the
  same file and in a library compiled apart.
  - The loop variable of `foreach (obj.aa[k])` over an associative
    property indexed by such a typedef has that typedef's type (12.7.3).
    This holds in a module that does not import the class's package.
- A container query whose receiver lowers to no container is reported, no
  longer a silent 0 (F-K-SV50).
- Fixtures m45_sv_class_held_containers_scoped_enum and
  m45_sv_param_class_scoped_enum, plus the workspace case
  sv-library-class-scoped-typedef-from-another-file. Vivado xsim 2025.2.1
  agrees.

## VHDL aggregates, extended identifiers, local packages, port and generic actuals, generate targets (BD2 round m45)

- A string literal in a range choice of an aggregate of scalar elements is
  a slice (`(3 downto 0 => "1010")`, IEEE 1076-2008 9.3.3.3, 9.3.2). This
  now holds for a user array type of BIT too (F-K-V151); it used to fail
  with VHARRAYAGG-009. Fixture m45_aggregate_string_slice_named_array;
  xsim agrees.
- An extended identifier and a basic identifier of the same letters are
  different identifiers (15.4.3; F-K-V155, F-K-V162).
  - Example: `\al\` beside `al`. Each object now has its own hierarchy
    path, and 'PATH_NAME prints `:t:\al\` (16.2.5).
  - Functions, deferred constants and physical units now keep the two
    names apart.
  - Before: an alias `\al\` beside a signal `al` failed in DesignIR; two
    signals shared one path; `f.x` beside a signal `\f\` gave TYPE-001;
    a unit `\u\` beside `u` gave a wrong value.
  - Fixtures m45_extended_identifier_*; xsim agrees except for its own
    'PATH_NAME printing.
- Objects declared in a package declared in an architecture, block or
  generate region have storage in each instance of that region (4.7,
  14.4.2.1; F-K-V156). They used to fail with HIR-001. Fixture
  m45_architecture_local_package_objects.
- The driving value of a split formal is 'Z' for the elements its driver
  does not drive (VHPI vhpiDrivers, IEEE 1076-2019 14.7.3; F-K-V159). It
  used to be X.
- NUMERIC_STD.TO_INTEGER's metavalue warning has the package body's text
  ("NUMERIC_STD.TO_INTEGER: metavalue detected, returning 0") and is
  given at every call, as the body asserts (F-K-V163). Fixture
  m45_numeric_to_integer_metavalue_each_call.
- A port or generic actual expression of a length other than its formal's
  is an elaboration error (6.5.6.3, 14.3.3.2; F-K-V172).
  - Ports give VHARRAY-006 and generics GENERIC-008.
  - This covers literals, aggregates, qualified expressions,
    concatenations and constants.
  - fsim used to read `"101"` for a bit_vector(3 downto 0) port as 1101.
  - Fixtures elaboration_errors/m45_port_*_actual_length and
    m45_generic_*_actual_length; xsim rejects each (VRFC 10-9565).
- In a generate statement, a signal assignment target whose static index
  or slice bound lies outside its prefix's range is an elaboration error
  (VHARRAYSEL-003; 14.5.5, 14.7.2, 8.4, 8.5; F-K-V175). This covers every
  dimension. It used to give a false DRV-001 "multiple sources". Fixtures
  elaboration_errors/m45_generate_*; xsim rejects each.

## Reports of elaboration-time evaluations (BD2 round m45)

- A report statement or failed assertion in a function that computes a
  constant's value or an index bound now reports at elaboration, as it
  would at run time (IEEE 1076-2008 14.4.2.1, 14.4.2.5, 10.3, 10.4;
  F-K-V183).
  - fsim used to drop these reports. An error-severity assertion in an
    unread constant's initializer never fired.
  - Severity note and warning print and elaboration continues. Severity
    error, or a failure, stops elaboration, as for a signal's initializer.
  - The function runs once per elaboration of the declaration. A scalar
    constant whose call reports is read from that value; fsim used to run
    the call again for reads (in a signal initializer and at run time).
  - Fixture m45_vhdl_constant_initializer_reports.
- Two instances that evaluate the same initializer each print its reports
  (F-K-V174P). fsim keeps the reports with the reused value. Fixture
  m45_vhdl_elaboration_memo_reports.
- Vivado xsim 2025.2.1 gives the same values in both fixtures but prints
  none of the initializers' reports.

## PSL syntax and verification units (BD2 round m45)

- A PSL verification unit is a library unit (IEEE 1076-2008 13.1; IEEE
  1850-2010 7.2, 7.2.1; F-K-V153).
  - `vunit v (e)` resolves its names in entity e's region and runs in
    every instance of e.
  - `vunit v (e(a))` resolves them in architecture a's region and runs in
    instances of a.
  - Both forms work across files and separate compiles. They used to give
    PSL-020.
  - An m44 fixture whose entity-bound unit named architecture-local
    objects was not LRM source and was corrected.
- Formal parameter lists have the 1850 form (6.5, Syntax 6-57):
  `const n; sequence s` separated by `;`, each `Param_Spec id {, id}`
  (F-K-V168).
  - The old name-first form with `,` separators and `:=` defaults is
    rejected.
  - A const formal may appear in any expression (6.5.1; F-K-V169).
  - The name of a declaration's body followed by a parenthesized formal is
    checked at analysis (F-K-V167).
- The VHDL-flavor DEF_SYM is `is` (4.3.2.9, Syntax 4-10). `=` and `:=` are
  rejected (F-K-V170).
- The VHDL-flavor range is `to` (4.3.2.7), and `eventually!` takes no range
  (6.2.1.3.3). The Verilog-flavor `:` is rejected (F-K-V173). Fixtures
  analysis_errors/m45_psl_*.
- A PSL assertion failure is reported at its directive's file, line and
  column (F-K-V171). It used to be a synthetic location.

## SystemVerilog foreach over selected collections, type-parameter calls, type operators, library classes (BD2 round m45)

- `foreach (h.m[k])` iterates a collection selected through another object
  by its type (IEEE 1800-2023 12.7.3; F-K-SV35, F-K-SV41).
  - An associative level is iterated with first/next, and its loop
    variable has the index type.
  - This includes a key that is a class handle, a typedef'd container and
    a library collection (F-K-SV44).
  - These forms used to be iterated by bounds and fail with SVQUERY-003.
  - The loop variable over a library collection takes its index type from
    the compiled HIR when analysis builds the source HIR (owner Q-m45-17).
    The parsed declaration only refers to it, so no source record is
    rebuilt from a library type.
- A static method called through a type parameter (`T::make()`,
  `Tcreator::create_by_type(...)`) runs in the class the specialization
  binds T to (8.25.1, 8.23; F-K-SV36, F-K-SV42). It used to be
  unsupported, or to run in the default specialization.
- `typedef type(e) t;` declares the type of e (6.18, 6.23; F-K-SV38).
  It used to give UNSUPPORTED-024.
- A class scope name whose qualifier is a source typedef of a library class
  (`other_id::create()`, `mine::type_id::create()`) resolves when the
  package is compiled apart (8.23, 3.12.1; F-K-SV40).
- A container property of a library class written through a handle in a
  separately compiled unit (`st.fixed[1] = 6`, `st.by_name["a"] = 3`) is
  written to the property (7.4, 7.8; F-K-SV45). It used to read back 0 or
  fail with HIR-001.
- A string variable of an enclosing block is a string argument of
  `$sformatf` in a nested block (21.3.3; F-K-SV46).
- Fixtures m45_sv_selected_foreach_collections, m45_sv_dependent_static_call,
  m45_sv_typedef_type_operator, m45_sv_package_assoc_foreach_index_types,
  m45_sv_nested_block_sformatf_string, plus the workspace cases for
  separately compiled libraries. Vivado xsim 2025.2.1 agrees.

## Class constraint names bound by the semantic class specializations (BD2 round m45, owner Q-m45-25)

- The frontend class specializer is retired. Each name of a class constraint
  is bound in every specialization deriving the declaring class by the
  semantic class specializer, at compile and at every object load (IEEE
  1800-2023 18.5, 8.13, 8.15, 8.25). Each class property type and parameter
  value the solver reads is the exact one of that specialization, and the
  specialization identity is the semantic one the run-time object carries.
- A name that is no class member is resolved by scope lookup from the class
  (23.9, 26.3): a parameter, an enumeration literal (6.19) or a variable of
  the enclosing design element (a state variable of the solve). The old
  binder also looked the spelling up in a design-wide table of parameters
  and in the enumerations of any property type; a name only those found is
  no longer bound (strict LRM).
- A parameter of a package or compilation unit is a constant of the solve;
  a parameter of a module, interface or program has its instance's value
  (23.10), never the declared default.
- A random property whose type is an enumeration through a type parameter,
  or an array of an enumeration, takes only the enumeration's values from
  the specialized type (18.4).
- The class parameter and layout errors are reported at compile from the
  semantic specializer under the codes the frontend used
  (FSIM-SV-CLASS-SPEC-001..012), for parameterized classes too. Fixtures
  analysis_errors/m45_sv_class_spec_*. Vivado xsim 2025.2.1 agrees for
  SPEC-001, 003, 004 and 006. It accepts a repeated named actual and a mix of
  named and positional actuals, both of which 23.3.2 and the A.4.1.1 grammar
  exclude; a layout too large for the host (SPEC-010) is an fsim limit; and
  fsim keeps one specialization per inherited interface class (SPEC-012).
- Trace channel `sv-constraint-binding` records each bound name.
- A built-in packed integral type actual is identified by its range and
  state, so `C #()` with a default `logic [3:0]` and `C #(logic [3:0])` (or
  `C #(reg [3:0])`) are one specialization with one set of static
  properties (6.22.1, 8.25; F-K-SV60). The frontend specializer's unit
  tests of correct behavior are kept as the run fixture
  m45_sv_class_specialization_identities (matching actuals, `#()` default,
  string defaults, method-local typedefs, automatic class methods; Vivado
  xsim 2025.2.1 agrees) and the semantic specializer test (override slots).

## type(this), `this` contexts, solve-before variables, definitive class actual errors (BD2 round m45)

- `type(this)` in a non-static method is the class handle type of the
  enclosing class's current specialization (6.23, 8.11, 8.25; F-K-SV58,
  owner Q-m45-24): it is built as `C #(.P1(P1), ...)` with each parameter
  bound to its own formal. Fixture m45_sv_type_this (Vivado xsim 2025.2.1
  stops with SIGSEGV on type(this); the values are the LRM's).
- An object typed `type(h)` with h a class handle is a handle of h's class
  and selects its members (6.23; F-K-SV64, previously "unsupported name
  expression" at elaboration), in a method and at module level. Fixture
  m45_sv_type_operator_handle (xsim PASS for the module's object; SIGSEGV
  on the method-local one).
- Typedefs selected through a class scope are typed by the semantic
  specializer only (owner Q-m45-25 R3b: the frontend substitution of
  `C #(...)::t`, src/frontend/class_selected_type.cpp, is deleted). A
  typedef of a specialization as the scope (`typedef C #(8) c8_t;
  c8_t::t`) selects the typedef of C #(8) (6.18, 8.25.1; F-K-SV65,
  previously C's defaults: 2 bits for 8); a typedef a specialized base
  declares (`D::t`, D extends B #(8); `E #(6)::t`, E #(N) extends B #(N))
  is the base specialization's (8.13); a static call through a class
  typedef of a specialization (`D #(bit)::type_id::create()`) runs in the
  class that typedef denotes in D #(bit). A package typedef's actuals
  that name the package's parameters mean them wherever the typedef is
  used (26.3; `pkg::cp_t::t`, cp_t = PC #(PW)). Fixture
  m45_sv_class_scope_through_typedef_base (xsim PASS).
- `this` outside a non-static method, constraint, inline constraint or class
  covergroup is FSIM-SV-SEM-483 (8.11, owner Q-m45-26 strict): in a static
  method (F-K-SV61, previously accepted; xsim VRFC 10-865) and in a property
  declaration, the UVM-style `static var type(this) m_inst;` included (xsim
  SIGSEGV). Fixtures m45_sv_this_static_method,
  m45_sv_type_this_static_property.
- A solve-before ordering names random variables only (18.5.10): a
  non-random variable is FSIM-SV-SEM-484 (F-K-SV62, previously accepted;
  xsim VRFC 10-9234 once the class is randomized); a `randc` one stays
  FSIM-SV-CLASS-030. Fixture m45_sv_solve_before_nonrandom. The
  class HIR unit test's source had such an ordering and an unimplemented
  pure constraint in a concrete class (18.5.2); it is corrected.
- A class type's actual errors that hold in every context (an unknown or
  missing parameter, a wrong-kind actual, an actual that reads a variable,
  net or port) are reported at compile even where the class type is only
  specialized speculatively, such as a module variable's type (8.25, 6.20.2;
  F-K-SV63). An actual that only does not fold at compile (a module or
  enclosing-class parameter) is specialized where its value is known.
  Duplicate and mixed actuals are rejected first by the parameter value
  assignment rules (FSIM-SV-SEM-018, FSIM-SV-SEM-019).

## One foreach statement, typed loop variables, one foreach plan (BD2 round m45, owner Q-m45-19/20)

- A procedural foreach statement is kept as one statement over all its
  positions, and its body is written once (IEEE 1800-2023 12.7.3).
  - Before, the parser rewrote an array foreach into nested loops, spelling
    each loop variable's type and bounds from parser tables.
  - The parser tables, the generated loops, the foreach break marker and
    the compiled foreach index types are deleted.
- Each loop variable is automatic and typed by the collection.
  - An associative position takes the index type.
  - Any other position takes int.
  - The type comes from the specialization the statement runs in.
- One semantic helper (the foreach plan) decides how each position is
  iterated, per specialization, from the typed collection:
  - by the bounds of the element it selects (20.7);
  - by dimension number when every dimension is fixed, or when an omitted
    position comes before it;
  - by first/next for an associative array (7.9.4, 7.9.5);
  - over a string's characters (6.16).
  - The lowerer, the constant evaluator (its tree walk, and its compiled
    programs for the bounded forms) and the class-body executor all iterate
    from it. The class-body executor reads the plan analysis recorded for
    each specialization of the method (`SpecializedClassMethod::foreach_plans`,
    FSIMSVCS 9).
  - VPI (37.12, 37.51): every loop variable of a foreach statement is a
    variable of its scope, a string foreach's too (`foreach (str[k])` now
    lists `k`), with its type: vpiIntVar for a position that is not
    associative, the index type's variable kind for an associative one.
- An omitted loop variable iterates no dimension (12.7.3: "Loop variables
  may be omitted to indicate no iteration over that dimension").
- "foreach-loop variables are read-only" (12.7.3): an assignment to any
  loop variable is FSIM-ELAB-SVFOREACH-004. It used to apply to a string
  foreach only.
- "It shall be an error for any loop variable to have the same identifier
  as the array" (12.7.3): FSIM-ELAB-SVFOREACH-003.
- An associative or string position after an omitted one iterates an
  element no loop variable selects. The LRM gives it no meaning, so it is
  FSIM-ELAB-SVFOREACH-001 (lead decision).
- More loop variables than the array's dimensions is FSIM-SV-SEM-420
  (12.7.3).
  - The dimensions are unpacked, then packed, and a string element counts
    as one dimension.
  - It is reported at analysis, called or not (owner K5: a moved rule
    keeps its analysis code), for every collection whose dimensions do not
    depend on a type parameter, a property through a class handle
    (`h.m[i, j, k]`) included. A collection whose dimensions a type
    parameter decides has them only in a specialization: it is checked by
    that specialization's plan where it is elaborated, so code of a
    specialization never elaborated is not checked. The parser used to
    check only types it could spell.
  - An integer atom element has one [n-1:0] dimension (7.4.1, 20.7):
    `int m[2]; foreach (m[i, j, k])` is SEM-420 (it was accepted; xsim
    VRFC 10-9240). An enumeration or packed structure element is not counted
    yet (owner question Q-m45-28).
  - A string has one dimension, so `foreach (text[i, j])` over a string is
    SEM-420. It used to be SVFOREACH-001.
- A loop variable's `type(...)` is no type operator written in the source,
  so FSIM-SV-SEM-482 (6.23) does not apply to it.
- VPI: a declaration typed by `type(e)` gets the typespec of e's type
  (37.33). The foreach statement's vpiVariables are its written loop
  variables (37.51).

## Members of function and method results, dependent selections in class bodies (BD2 round m45, owner Q-m45-29)

- A member selected from a call's result (`f().a`, `f().in.x`, `k.get().a`,
  IEEE 1800-2023 7.2, 13.4.1) evaluates the call once and selects from its
  result. Packed results extract the member's bits. Unpacked results are
  captured and read through the value path. The member has its declared
  width and signedness (11.8.1), so a `byte` member extends by its context
  (11.8.2).
- A class property declared with a structure that has a packed image is
  stored as that image. A `return` of it, or passing it as an argument,
  converts the image to the unpacked value, as an assignment does
  (F-K-SV72).
- Compile reports a misspelled member of a plain function call's result
  (`fu().nosuch`) as FSIM-SV-SEM-485 when the call names its function
  lexically (23.9, 26.3). The lookup order is:
  - the enclosing regions, innermost first (a generate block's function
    hides the module's);
  - else an explicit import of the name;
  - else exactly one wildcard-imported package that declares it.

  The result type resolves where the function is declared, so a package
  structure the caller does not import is still known. A class method's
  result resolves in the declaring class, never in the caller's scope
  (8.4, 8.25).
- The deliberate limits (lead decision, owner Q-m45-29) are reported at
  elaboration as FSIM-ELAB-SVSELECT-002, with the reason:
  - a function found only by the upward hierarchical search (23.8), which
    depends on where the module is instantiated;
  - a result whose type a specialization decides (a class type parameter,
    8.25).

  A module that is never elaborated does not report these.
- A selection in a parameterized class's body (`t.id` with `T t`) binds in
  the class scope of each specialization being lowered (8.25). A unit that
  shares the body among specializations does not bind it.
- A class whose base is its own type parameter (`class C #(type T = B)
  extends T`, 8.25, 8.13) inherits the members of the class each
  specialization binds T to (F-K-SV77, R3c). Analysis types no member that
  only that base would declare. The member is bound in each specialized
  unit: a property selection, a method call, a function called without
  parentheses, and a task or function call written as a statement. This
  holds through a handle (`c.b`, `c.get()`, `c.t(x);`), in the class's body
  (bare and through `this`), and for static methods (8.10). A
  specialization whose base declares no such member reports
  FSIM-ELAB-SVSELECT-002 ("method 'get' cannot be called: ..."), as xsim
  rejects it at xelab (VRFC 10-2991). The built-in pre_randomize and
  post_randomize called explicitly do nothing when no class of the chain
  declares them (18.6.2). randomize, srandom, get_randstate and
  set_randstate are always the built-in methods (18.6.1, 18.13).
- An array reduction (`sum`, `product`, `and`, `or`, `xor`, 7.12.3) of an
  object's container property (`p.q.sum()`) has the element type's
  signedness, as one of an array named directly does (F-K-SV69). A `byte`
  queue's sum is therefore a signed byte in a self-determined context and
  in a comparison. Vivado xsim 2025.2.1 prints 0 for
  `(q.sum() with (item)) < 0` over a negative sum; fsim gives the with
  expression's type (the element's), as 7.12.3 states.
- A reduction's with clause on an object's container property
  (`p.q.sum() with (int'(item))`, `with (item > 50)`, in a class method
  too) takes any integral expression, as one on an array named directly
  does: both lower through one reduction lowering (F-K-SV78). The result
  has the with expression's width and signedness ("the width of the
  reduction method result shall be the same as the width of the expression
  in the with clause", 7.12.3), so over a `byte` queue {100, 31}
  `sum() with (item - 8'sd1)` is 8'h81, which an `int` reads as -127;
  fsim read 129 before m45, for an array named directly too. Vivado xsim
  2025.2.1 prints 129 (the context's width) and 0 for
  `p.q.sum() with (int'(item))`; fsim follows 7.12.3.
- Class property access at run time indexes each class layout once
  (property name, handle view, member name) instead of searching the
  object's property list (F-K-SV68); behavior is unchanged.
- A foreach loop variable over an associative-array property of a class
  from a separately compiled package (`foreach (st.by_enum[k])`) has the
  array's index type (12.7.3, 7.8), as in a single compile. An m45 build
  typed it `int` (FSIM-ELAB-SVTYPE-004, SVCONTAINER-017) because the
  compiled-class binder never bound the operand of a type operator
  (F-K-SV79). The m44 behavior is restored.
- A foreach loop variable may select the one dimension of a packed
  structure or union element (`ps_t m[2]; foreach (m[i, j])`), as of an
  enumeration or integer atom element: each is integral (6.11.1), and the
  array query functions describe a dimension of an integral type (20.7;
  owner Q-m45-33). One loop variable more is FSIM-SV-SEM-420 (12.7.3); before
  m45 neither was checked. `$dimensions`, `$size` and the other query
  functions are unchanged. Vivado xsim 2025.2.1 rejects a loop variable over
  a packed structure element (VRFC 10-9240).
- Packed dimensions over a typedef that is itself packed dimensions over a
  named type (`typedef e_t [1:0] pair_t; pair_t [2:0] x;`) hold the whole
  inner element (7.4.1): `$bits(x)` is 192 for a 32-bit enumeration. An m45
  build composed it from the typedef before the typedef was composed and
  lost the enumeration's width (6 bits, F-K-SV80). Vivado xsim 2025.2.1
  rejects packed dimensions over an enumeration (VRFC 10-3184), which 7.4.1
  allows.
- A plain `new` assigned to a property or variable constructs the target's
  class (8.7). It does not construct a type of the same spelling visible
  in the caller.

## Elaborated occurrences, per-occurrence storage, small LRM fixes (gate BE round R1)

- Every elaborated scope is an occurrence: a top-level or design entity
  instance, an element of an array of instances, a generate block or one
  iteration of a loop generate, or a package. Storage belongs to an
  occurrence and a declaration. The full hierarchical path is a display
  name only (IEEE 1800-2023 23.6, IEEE 1076-2019 19.4.2).
- A VHDL shared variable declared in a loop generate body is a separate
  object in each iteration (IEEE 1076-2019 14.5.3). Before, every iteration
  used the first iteration's protected object (F-BE-02). Process variables
  of protected types were already per iteration.
- An SV generate block nested under an unnamed `else` that adds no scope
  (IEEE 1800-2023 27.5) sees the declarations of the named block around it
  (27.6). Before, the nested block's parent was chosen by path text and
  skipped that named block (F-BE-01).
- A VHDL-2019 variable port of a protected type denotes the shared variable
  its instance associates with it (6.5.2, 6.5.6.3); two instances of one
  entity update their own actuals. Vivado xsim 2025.2.1 leaves the actuals
  unchanged; the fixture keeps the LRM values.
- SV fixed arrays of strings: a read out of range yields "", and a write out
  of range is ignored (7.4.6). Reshaping a string array (`string t[1:3] =
  s`) copies elementwise (7.6).
- SV `sort() with (...)` and the array reduction methods may read
  `item.index` (7.12.2, 7.12.4). Any other `.index` reference is
  FSIM-ELAB-SVORDER-007 or SVREDUCE-005. A reduction over real or chandle
  elements is SVREDUCE-006 (7.12.3).
- An `'{default: v}` pattern for a large automatic fixed array fills it with
  a loop instead of one store per element.
- VHDL-2019 FILE_OPEN_STATE and FILE_ORIGIN_KIND (16.3, 5.3.3.2) are
  STD.STANDARD enumerations: objects of them, `'pos`, `'image` and literals
  work in every context.

## VITAL timing checks as the package body makes them, design unit names (gate BE round R5)

- The VITAL timing check procedures follow the IEEE 1076.4-2000 VITAL_Timing
  package body statement by statement: VitalSetupHoldCheck and
  VitalRecoveryRemovalCheck over InternalTimingCheck, VitalPeriodPulseCheck,
  VitalInPhaseSkewCheck and VitalOutPhaseSkewCheck. Changed results:
  - A violation reports the body's text (ReportViolation, ReportSkewViolation),
    for example `vff:  SETUP High VIOLATION ON d WITH RESPECT TO clk;` then
    `  Expected := 4 ns; Observed := 2 ns; At : 33 ns`, where fsim used to
    report `vff: VitalSetupHoldCheck(d,clk)`. Times are written as TEXTIO
    writes a TIME in ns.
  - TestDelay, RefDelay, Signal1Delay and Signal2Delay are constants of the
    body's arithmetic: they adjust the reported Expected and At times of a
    setup/hold or recovery/removal violation, the At time of a period or
    pulse-width violation, and a skew check's expectations. The checks read
    the signals as passed. fsim used to check a `'DELAYED` copy of each
    signal, so a check with a nonzero delay reported at other times or not
    at all.
  - One VitalPeriodPulseCheck call can report a pulse-width violation and a
    period violation, as the body does.
  - A std_logic_vector test signal is one call: an element is named by its
    index in the actual's range (`d(1)`), and `d(...)` names the vector when
    all elements changed at the same time (one report). The hold check of the
    vector form runs (owner ruling, see "Package bodies that disagree with the
    standard's own text").
  - The skew checks read Signal1, Signal2 and Trigger events of the current
    delta, `'LAST_VALUE` and `'LAST_EVENT`, and report a POSSIBLE violation
    where the body does.
  nvc 1.23.1 and Vivado xsim 2025.2.1 agree with these results, except that
  nvc follows the printed vector hold misprint.
- IEEE 1076.4-1995 prints no package body and leaves the report message to
  the model (8.1); VHDL-87 designs, which use VITAL 95, get the same checks.
- Within a design unit, the unit's simple name (the entity name, also inside
  its architectures, and the package name) hides a use-visible declaration
  with the same designator (IEEE 1076-2008 12.2, 12.4 a): `attribute foo of
  foo : architecture is true` in architecture `foo` names the architecture,
  not a use-visible attribute `foo` (FSIM-VHDL-SEM-099). fsim used to accept
  it; nvc and xsim reject it.
- A VITAL check limit or HeaderMsg may be any static expression: an element
  of a vector timing generic (`tsetup_d_clk(0)`, IEEE 1076.4-2000 5.2.7.3.3)
  and `InstancePath & "/cell"`. These were rejected (FSIM-ELAB-VITAL-011),
  so a per-bit VITAL cell did not elaborate.
- SDF `PORT` records of one port apply in order of occurrence (IEEE 1364-2005
  16.3): `(PORT u1.a[1] (5)) (PORT u1.a[0] (3))` and `(PORT u1.a (3)) (PORT
  u1.a[2:1] (7))` give each bit its last record. Two PORT records of one port
  in one file were rejected as duplicate ownership (FSIM-SDF-PLAN-003), so
  such a file did not elaborate; VPI now reads a bit's delay from the last
  record of that bit, not the whole port's (IEEE 1800-2023 38.32).
- `fsim simulate --sdf` over a snapshot of `fsim elaborate --sdf` keeps the
  snapshot's net delays and applies its files after them (16.3, as path
  timing already layered): a simulation's `(PORT u1.a[1] (5))` over the
  snapshot's `(PORT u1.a (3))` delays bit 1 by 5 ns and the rest by 3 ns.
  The snapshot's net delays used to be dropped (the run kept 3 ns on every bit
  while VPI read 0, with FSIM-SDF-SESSION-004).
- `$reset` keeps the delays a plug-in put on a gate whose writes have a delay
  slot (`buf #1 g`; IEEE 1800-2023 D.8, 38.32): the second life ran with the
  declared delay.

## Access values of LINE, run-time checks of statements that do not run, VITAL vendor cells (gate BE round R5)

- A STD.TEXTIO.LINE value is an access value (IEEE 1076-2008 5.4, 9.3.7):
  `tmp := l` makes both variables designate one STRING object, a change
  through one (`tmp(1) := 'x'`, WRITE, READ, DEALLOCATE) is seen through the
  other, and an out or inout LINE formal passes the access value. fsim used to
  hold a LINE as the text it designates and copied that text, so an alias
  kept the old text and an inout formal lost the caller's object (the
  "TextIO" note of batch 26 and the m41 LINE note describe the old model).
  `new STRING'(...)` takes the bounds of its value, a named aggregate's too
  (`new string'(5 to 7 => 'q')` has 'LEFT 5; it was 1). A dereference of a
  null LINE (`l.all`, `l(i)`, `l'length`) is a run-time error (8.5). The
  processes keep running in the static kernel (the per-process LINE heap is
  a kernel container); nvc 1.23.1 and Vivado xsim 2025.2.1 agree.
- Run-time checks of statements that never run (owner rulings 12-03): a
  static length mismatch, a waveform whose delays do not ascend, and another
  static check failure in a statement that is not evaluated before the run
  (a statement under `if`, `case` or a loop, IEEE 1076-2008 10.5.2.2,
  10.6.2.1, 14.7.5.2) fail when, and only if, the statement executes. A
  string or bit-string literal or an aggregate whose length differs from its
  constrained target stays an elaboration error (FSIM-ELAB-VHARRAY-006) also
  there, as nvc (analysis) and xsim (elaboration) report it. xsim 2025.2.1
  reports the other cases at elaboration (Xilinx X_TOCBUF and X_SPI_ACCESS
  elaborate with xsim because their mismatching branches are not lowered
  there); nvc agrees with fsim.
- A slice of a null array element (`mem(i)(w-1 downto 0)` where the element
  is `std_logic_vector(-1 downto 0)`) whose bounds lie outside the null range
  is an error when it is evaluated (8.5), not an unsupported slice: the
  Xilinx X_RAMB16BWE, X_RAMB16BWER, X_RAMB8BWER, X_RAMB18E1, X_RAMB36E1 and
  X_ARAMB36_INTERNAL cells elaborate with their default widths (nvc = xsim).
- TO_01, TO_X01, TO_X01Z and TO_UX01 of a null fixed-point value return a
  null value (IEEE 1076-2008 G.4); they were rejected.
- A negative VITAL Period, Hold or Removal limit is legal (IEEE 1076.4-2000
  8.2, negative timing constraints); fsim used to reject it
  (FSIM-ELAB-VITAL-011). A limit or CheckEnabled flag read from a variable is
  read when the check runs.
- A top-level port with a default and no actual takes its default, and an
  unconstrained composite top-level port takes the default's shape
  (implementation-defined, IEEE 1076-2008 14.2; nvc and xsim do the same). A
  top-level generic with no actual and no default is FSIM-ELAB-GENERIC-012
  (as nvc and xsim): the FMF s27kl0641 model needs `--generic TimingModel=...`.
- Vendor sources fsim rejects (as nvc does; xsim accepts): the Xilinx
  simprim X_DCM_CLKGEN converts `(tmp_val1 / 1 ps) * 1.0` to REAL, a product
  of universal operands that 9.3.6 does not convert (TIME / TIME is a
  universal_integer that converts only to an integer type), so it stays
  FSIM-VHDL-TYPE-001 and the cell is not in the simprim corpus set (owner
  ruling 12-03, as tb_018 for 'BASE).


## Virtual interfaces, values of names and strings, generate alternatives (gate BE round R5)

- A null virtual interface used for a member (`vif.d`), a clocking block
  event (`@(vif.cb)`) or a task or function (`vif.t()`) is a fatal run-time
  error (IEEE 1800-2023 25.9). fsim used to read X, fall through the wait at
  time 0, and skip the call. Vivado xsim 2025.2.1 stops on the member and on
  the call; it waits on a null `@(vif.cb)` until the handle is assigned
  (recorded as X-BE-R5-VINULL).
- A component reached through a virtual interface in a continuous assignment
  (`assign x = vif.d`, `vifs[1].d`, through a class object's handle, or
  `vif.f()`) is FSIM-ELAB-SVIFACE-013: such components "can only be used in
  procedural statements" (25.9). fsim used to run the read, object and call
  forms. xsim rejects all forms except the call, which it runs (X-BE-R5-VICONT).
- `@(h.cb)` waits for clocking block cb of the instance h designates when the
  wait begins. This holds for every form of h: a variable, an element of an
  array of handles, a modport handle, a class property in a method or through
  an object, and a hierarchical name. xsim waits on the first instance's
  clock in every form except the class method (X-BE-R5-VICB).
- Tasks and functions called through a handle a class property holds run on
  the instance the handle designates. This covers `this.vif.t()`, `dv.vif.t()`
  and the nested `vif.sub.f()` forms (25.9, 8.11). The `this.` and object
  forms used to be rejected (FSIM-ELAB-HIR-001). xsim runs the nested calls
  on the first instance's nested instance (X-BE-R5-VICALL).
- Still kept: `always @(vif.cb)` and an always_comb that reads through a
  handle. Whether 25.9's "sensitivity lists" covers them is an open owner
  question.
- A type named through a written class specialization (`C#(8)::t`,
  `$bits(C#()::t)`) and an unqualified typedef inherited from a type-parameter
  base (`class leaf #(type B = base) extends B; value_t v;`) take the
  specialization's actuals (8.25.1, 8.23). The inherited typedef used to
  take the base's default specialization (a wrong size), and `$bits` of a
  class-scoped type was FSIM-ELAB-SVQUERY-001. xsim 2025.2.1 agrees.
- `STRING'VALUE(x)` (IEEE 1076-2019 5.7, 16.2.2) is x with leading and
  trailing whitespace removed. It used to be rejected (FSIM-ELAB-HIR-001).
  nvc agrees; xsim rejects the syntax. `T'VALUE` of an array of CHARACTER
  type returns the string's characters.
- NUMERIC_STD `"="` with a metavalue operand returns FALSE and `"/="`
  returns TRUE, with the body's warning. Their operands are TO_01'd first,
  so 'H' compares as '1' (IEEE 1076-2008 G.2 package body). fsim used to
  compare the raw elements. nvc agrees; xsim's `"/="` returns FALSE without
  a warning (an xsim deviation).
- A null operand of a concatenation (`b & ""`, `x"" & b`) adds no elements
  (9.2.5). `constant k : bit_vector := b & ""` has b's length (it was 1). nvc
  agrees.
- An else, elsif or case alternative of a generate statement adds no
  'PATH_NAME element; the generate label names the block (IEEE 1076-2019
  14.5.3, 16.2.5): `:t:g1:s2`, where fsim printed `:t:g1:g1:s2`. nvc prints
  the alternative label, and xsim drops the generate level (deviations). A
  block configuration names an alternative by `for g (alt)` (3.4.2). A bare
  `for alt` is FSIM-FE-VHCONFIG-001, and `alt : when` in a case generate
  is FSIM-VHDL-PARSE-070. xsim parses `for g (alt)` but applies none of its
  block configurations; nvc rejects it.
- An extended identifier declaration is found by its own identifier, case
  included (15.4.3). `\Inc\` and `inc` are different declarations; fsim used
  to fold them.
- A skew check whose Trigger is 'U' never reports (`not 'U'` is 'U';
  IEEE 1076.4-2000 package body). nvc and xsim agree.
- A port map conversion converts its object whether or not the function's
  result depends on that object (IEEE 1076-2008 6.5.7.1, 14.7.3.3). In
  `scalar_complex(f1) => s1`, a function that returns a constant still has
  the port f1 as its source, so s1 takes the constant. fsim rejected such a
  conversion (FSIM-ELAB-VHCOMP-009; VESTs tc406-tc481, nvc vests11). nvc and
  xsim agree.
- A record type has no whole-value signedness. A port of a record subtype
  (here a record with an INTEGER_VECTOR element) associates with an actual
  of that subtype, and its elements are checked by their own subtypes
  (5.3.3). fsim reported a signedness mismatch for block ports and entity
  ports alike (nvc issue950). nvc and xsim agree.
- GETENV returning LINE gives null when the variable is not defined
  (IEEE 1076-2019 16.5.6). STD.TEXTIO.LINE values compare as access values
  (9.2.3): two allocators holding equal text are different values, and a
  copy of a LINE equals the original. fsim compared the designated strings.
  nvc agrees with the new results.
- The driver of `p(sel).g <= ...` with a non-static index covers the target's
  longest static prefix, all of p (8.1, 10.5.2.2). When p is a mode-view
  port whose element f has mode in, the assignment drives an input
  element, FSIM-ELAB-VHVIEW-007. A static index `p(0).g` drives only that
  element and stays legal. nvc rejects the design at initialization ("element F of
  signal P has multiple sources"; nvc regress driver22).

## Virtual interfaces in sensitivity lists, untyped patterns as equality operands (gate BE, owner 12-04)

- IEEE 1800-2023 25.9 says the components reached through a virtual interface "cannot be used in continuous assignments or sensitivity lists". The owner ruled that this covers every always procedure's sensitivity list:
  - The event control of an always, always_ff or always_latch (`always @(vif.cb)`, `always_ff @(posedge vif.clk)`, `@(vifs[0].d)`, `@(h.vif.d)`) is FSIM-ELAB-SVIFACE-014.
  - A read in an always_comb or always_latch, or in a function either calls, is FSIM-ELAB-SVIFACE-015. Those reads form the implicit sensitivity list (9.2.2.2.1); a task's reads do not.
  - `always begin @(vif.cb); ... end` waits in a procedural statement and stays legal, as do waits in initial procedures, tasks and class methods. A null handle there is a fatal run-time error.
- Changed result: before R5, fsim ran `always @(vif.cb)` with a handle assigned later by waiting. R5 made it a fatal run-time error at time 0. It is now rejected at elaboration.
- Vivado xsim 2025.2.1 runs the edge, value, always_ff and always_comb forms. It rejects the clocking-event form in both positions, including inside the body (XSIM 43-3254, a support limit). Recorded as X-BE-R5-VIALWAYS.
- An untyped assignment pattern takes its type only from an assignment-like context (10.9). As an operand of `==`, `!=`, `===`, `!==`, `==?` or `!=?` it is FSIM-SV-SEM-486, reported by the parser.
  - Before, elaboration typed it from the other operand in some forms and rejected it in others (SVTYPE-005, HIR-001).
  - xsim runs all three comparisons in the fixture. Recorded as X-BE-R5-APEQ.

## UVVM as VHDL-2008: conditional variable assignments, type aliases, legacy shared variables (gate BF round R1)

- **Conditional variable assignment without a final `else`** (IEEE 1076-2008 10.6.3;
  1076-2019 9.1 `conditional_or_unaffected_expression`). `v := x when c;` is legal: its
  equivalent `if` statement has no `else` part. A conditional variable assignment with an
  `unaffected` alternative, written or implied, is held as that equivalent `if` chain.
  The target is evaluated and assigned only in an arm that assigns: an index or impure
  function of the target is not evaluated when no condition holds. The chain is one
  statement: VHPI reports a single `vhpiVarAssignStmtK` (lhs and rhs from the first
  assigning arm), and coverage treats it as one conditional-assignment chain (owner 12-04).
  Fixture `bf_uvvm_cond_var_no_else`; Vivado xsim 2025.2.1 instead rejects an out-of-range
  index of the never-executed assignment at static elaboration.
- **Protected-type methods** (1076-2008 5.6.2): before VHDL-2019, a method's formal of an
  access or file type, or with an access subelement, and a function method returning such a
  type, are `FSIM-ELAB-VHPROTECTED-026`. This is checked on the resolved types at analysis,
  not by spelling. A formal of the protected type itself is legal. A protected type body
  declares no name (5.6.3): inside the body the type's name denotes the protected type.
- **Type aliases** (6.6.3 c), d), e)): whether `alias T is name;` names a type is decided
  by name analysis, for a type declared in any library unit. A nonobject alias of an
  enumeration or physical type (or subtype) implicitly declares an alias of each literal or
  unit and of each predefined operation of the type. This applies whether the alias's
  package is analyzed earlier or in the same compile. nvc 1.23.1 omits the unit aliases;
  xsim omits the unit and operation aliases.
- **Same named entity through two use clauses** (12.3, 12.4 c)): potentially visible
  non-overloadable declarations with one designator that all denote the same named entity
  (a declaration and whole-entity aliases of it) are made directly visible as that entity.
  Different entities stay `FSIM-VHDL-NAME-002` (owner 12-04; xsim agrees, nvc agrees for
  types but not for object aliases).
- **Element targets**: `r.f := (others => x)` takes the element's subtype as the
  aggregate's context (9.3.3.1), and a slice of an indexed STRING element
  (`a(i)(1 to n) := s`) is checked when it executes (8.5).
- **Legacy unprotected shared variables**: under
  `--vhdl-compatibility legacy-unprotected-shared-variable` (still a strict error by
  default, owner 12-04), such a variable keeps the VHDL-1993 rules for reads during
  elaboration. 1076-1993 12.3 has no shared-variable rule, so a declarative item may read its
  initial value. Protected shared variables keep `FSIM-VHDL-ELAB-001` (2008 14.4.1).

## UVVM as VHDL-2008: elaboration-time evaluation and run-time STRING shapes (gate BF round R1, continued)

- **Package objects are elaborated before their users, whatever the library order**
  (IEEE 1076-2008 14.2, 14.4.2.5). A package's signals and shared variables (protected
  objects included) are materialized when first named, also while another package's
  signal initializer is being evaluated. Before, they were materialized in library and unit
  order, so `uvvm_util`'s objects were missing while `bitvis_vip_*` packages elaborated.
  An initializer may call a function that names a protected method in a branch it does not
  take; 14.4.1 forbids only evaluating such a call. Fixtures
  `bf_uvvm_protected_package_object_order`, `bf_uvvm_shared_variable_package_order`
  (legacy switch), `bf_uvvm_shared_default_parameter_init`.
- **Signal initializers of STRING and record values computed by functions** (14.4.2.5),
  including a STRING held as text and an enumeration literal actual. Fixtures
  `bf_uvvm_signal_init_string_function`, `bf_uvvm_string_function_enum_formal`.
- **`(others => c)` with run-time bounds** (9.3.3.3): the context's run-time index range
  sizes the aggregate (`bf_uvvm_string_others_runtime_bounds`).
- **STD.TEXTIO JUSTIFY with run-time SIDE or FIELD** (16.4)
  (`bf_uvvm_textio_justify_runtime`).
- **TO_STRING (VALUE: TIME; UNIT: TIME) and WRITE of a TIME** (5.2.6, 16.4): the unit is
  the TIME unit whose value UNIT has, so a constant (`C_LOG_TIME_BASE := ns`) or any equal
  value (`1000 fs` is PS) selects it. Vivado xsim 2025.2.1 ignores UNIT and writes in its
  resolution; nvc agrees with fsim (`bf_uvvm_time_to_string_constant_unit`).
- **MINIMUM/MAXIMUM of a STD.STANDARD scalar type as a loop bound** (5.2.6, 10.10)
  (`bf_uvvm_loop_bound_minimum_length`).
- **`'LENGTH` of an unconstrained STRING formal as an actual** (4.2.2.3, 16.2.3): the
  attribute reads the run-time length of the formal's actual, also as an actual of a call
  whose STRING result is assigned (`v := pad_string(x, ' ', v'length)`)
  (`bf_uvvm_string_runtime_length_argument`).
- **Elements of designated records with unconstrained elements are written in place**
  (IEEE 1076-2008 8.3, 5.3.3, 10.6.2.1). In `p.element_data.alert_stop_limit(level) := 3`,
  `element_data` is a record that has an unconstrained STRING element. The target is
  now written into the statically laid-out element of the designated object. Before,
  only reads of such parts were supported.
- **An element of a designated object can be an `out` or `inout` variable actual**
  (6.5.7.1, 8.3, 4.2.2.2). The value the formal leaves is copied back into the designated
  object, as in `propagate_hierarchy_level(node_ptr.next_sibling)`. Before, the copy-out
  had no path for such a part and the call could not be lowered.
- **A protected method is completed by its body wherever the body is** (5.6.2, 5.6.3,
  4.10, 12.3). An unprefixed call written in the protected type body before the called
  method's own subprogram body denotes the method's declaration. It now resolves to the
  conforming subprogram body of the protected type body, which may be in another library
  unit (a package body) than the declaration. Before, the call had no matching overload
  (FSIM-ELAB-VHOVER-005).
- **A selected element of an element of a designated object has the element's subtype**
  (8.1, 8.3). `p.parent.parent` selects from the object `p.parent` designates, so it is
  compared with `null` by its access type's predefined equality (9.2.3). Before, when the
  designated record had an unconstrained element, the name had no subtype and the
  comparison was rejected (FSIM-ELAB-VHACCESS-019).
- **TIME is written in a UNIT known only at run time** (16.4, 5.2.6). `write(l, value,
  right, 0, u)` and `to_string(value, u)` with `u := get_time_unit(value)` select the unit
  of TIME whose value `u` has when the text is made. A value that is no unit of TIME is a
  failure. Before, only a static UNIT was accepted (FSIM-ELAB-VHTEXTIO-010)
  (`bf_uvvm_textio_write_time_runtime_unit`). Vivado xsim 2025.2.1 ignores UNIT in
  TO_STRING.
- **STD_MATCH of slices with run-time bounds** (16.8.5, 8.5). The 2008 NUMERIC_STD STD_MATCH
  of two STD_ULOGIC_VECTOR slices whose lengths are known only at run time is evaluated
  as the package body does: it warns and returns FALSE for a null argument or for unequal
  lengths, and otherwise matches elementwise by MATCH_TABLE
  (`bf_uvvm_std_match_runtime_slices`).
- **Protected type private variables of a STRING subtype** (5.6.3, 6.4.2.4). They hold
  their value as a string, as a STRING variable does. They are initialized from their
  declaration (also from an aggregate such as `(1 to 4 => "?_SB", others => NUL)`), else
  to NULs, and are read and assigned by the methods, including in a generic package
  instance. Before, no STRING private variable could be read or assigned; the gap
  predates gate BF (`bf_uvvm_protected_string_private_variable`).
- **A STRING constant with a run-time initial value is computed once** (6.4.2.2, 14.4.2.5).
  The value of `constant C : string(1 to l'length) := l.all;` in a subprogram is the
  value of the initializer when the declaration is elaborated. Later changes to what the
  initializer read (here `l := new string'(...)`) do not change it. Before, each read of
  the constant evaluated the initializer again (`bf_uvvm_constant_string_elaborated_once`).
- **A concatenation is a null array only when both operands are** (9.2.5). The null
  test of a long `&` chain asks the two operands, not the shape of the whole chain.
  Before, each level of the chain computed the width of its whole subtree twice, so
  elaborating UVVM's `check_stable` log messages took over 18 minutes. It now takes 5
  seconds. This changes elaboration time, not results.
- **'LENGTH of an unconstrained NUMERIC_STD formal signal** (4.2.2.3, 6.5.6.3, 16.2.3,
  16.8.1). A signal formal of type UNSIGNED or SIGNED takes the index range of its actual
  signal, as a STD_LOGIC_VECTOR formal does. Before, `addr'length` of `signal addr : inout
  unsigned` was rejected (FSIM-ELAB-VHARRAYATTR-001)
  (`bf_uvvm_unsigned_signal_formal_length`).
- **Signal formals of a record type with unconstrained elements** (4.2.2.3, 6.5.6.3,
  5.3.3). The formal takes the element constraints of its actual, so `sif.wdata <= x"A5"`
  in `procedure wd(signal sif : inout t_if)` drives the actual's WDATA element. Before,
  the formal's elements had no widths, and the writes landed in other bits of the actual
  (`bf_uvvm_record_signal_formal_elements`).
- **A port associated by its subelements whose type mark is a subtype** (6.5.6.3,
  6.5.7.1, 16.7). `port map(ei_in(0) => x)` for `ei_in : in std_logic_vector` gives the port
  the index range 0 to 0. That range is in NATURAL, the index subtype of
  STD_ULOGIC_VECTOR, of which STD_LOGIC_VECTOR is a subtype. Before, elaboration stopped
  with an internal error (FSIM-CLI-0003) (`bf_uvvm_port_subelement_unconstrained`).
- **A STRING element of a record that also has logic elements** (10.6.2.1, 4.2.2.2). The
  element takes the value of a function call whose result length is known only at run
  time, such as UVVM's `shared_vvc_cmd.proc_call := pad_string(proc_call, NUL,
  shared_vvc_cmd.proc_call'length)`. Before, the assignment was rejected (unsupported
  call expression) whenever the record also had a STD_LOGIC_VECTOR element
  (`bf_uvvm_string_element_of_logic_record`).
- **Allocators of INTEGER_VECTOR and of user array subtypes** (9.3.7, 16.3, 9.2.5).
  `new t_null_integer_vector`, `new integer_vector(1 to 3)` and `new T` for a constrained
  subtype T of an array of INTEGER create an object of that subtype. `new
  integer_vector'(old.all & v)` creates one with the bounds of the concatenation. UVVM's
  rand_pkg uses these forms. Before, only allocators of STRING and BIT_VECTOR were lowered
  (`bf_uvvm_allocator_constrained_integer_vector`).
- **A run-time slice of a shared variable's element** (10.6.2.1, 8.5, 6.4.2.4).
  `shared_vvc_cmd.msg(1 to msg'length) := msg` assigns the value element by element and
  checks its length when the statement runs. The variable is updated at once. Before, the
  assignment was rejected for a shared variable (it passed for a process variable)
  (`bf_uvvm_shared_record_string_runtime_slice`).
- **A run-time-bounded variable assigned a run-time slice of an object of static length**
  (10.6.2.1, 8.5). UVVM's `v_normalized_value := a_value(a_target'length - 1 downto 0)`,
  with a static-length value and a target of run-time length. Before, it was rejected
  (`bf_uvvm_runtime_slice_of_static_value`).
- **An `others` aggregate assigned to a whole unconstrained formal or port is an error**
  (9.3.3.3 e), FSIM-VHDL-SEM-132). `x <= (others => '1')` for `signal x : out
  std_logic_vector` is rejected at analysis, as nvc rejects it. The target must be fully
  constrained or a slice name: `x(x'range) <= (others => '1')` is legal
  (`analysis_errors/bf_others_assignment_unconstrained_formal`,
  `bf_others_assignment_constrained_target`). Before, fsim accepted it. Vivado xsim
  2025.2.1 accepts it too.

## UVVM as VHDL-2008: designated objects, run-time slices, range-attribute slices (gate BF round R1, continued)

- **Allocators of a value whose length is known only at run time** (9.3.7, 9.2.5), for any
  element type, including `new integer_vector'(old.all & v)` and the predefined
  REAL_VECTOR and TIME_VECTOR (`new T` gives each element its type's 'LEFT, 6.4.2.3)
  (`bf_uvvm_allocator_real_time_vector`).
- **An object alias without a subtype indication is the aliased object** (6.6.2), also
  through an alias of an alias: its value and its image are the object's (16.2.2)
  (`bf_uvvm_image_of_object_alias`).
- **A null array concatenated with an element** (9.2.5) is the one-element array of that
  element, also as an element of an array aggregate (9.3.3.3) and with a REAL literal
  element (`bf_uvvm_null_concat_aggregate_element`).
- **A run-time slice target assigned a value of run-time length** (10.6.2.1, 8.5): the
  lengths are checked when the statement runs, then the elements are assigned by
  position. This holds for a slice of a member of a shared variable assigned a
  concatenation (`bf_uvvm_runtime_slice_target_runtime_value`,
  `bf_uvvm_shared_record_slice_of_concatenation`).
- **Elements of designated objects** (8.1, 8.3, 8.4). An index of an implicitly
  dereferenced record element has the designated subtype. A member of a record element of
  a designated array (`p(1).min_value`, `p(0).inner.code`) is read and written in place. An
  access value held by a member of an array element (`entries(idx).state.activity`) is a
  prefix of an index or an attribute. A member or element is an access value only by its
  own subtype (`bf_uvvm_heap_record_element_member`, `bf_uvvm_protected_record_access_member`,
  `bf_uvvm_access_shaped_record_element_write`).
- **IMPLICIT MAXIMUM/MINIMUM with an operand that fails to evaluate** is an ordinary
  failure of the expression, no longer an internal error.
- **TO_HSTRING and TO_OSTRING of an operand of run-time length** (16.7), directly and
  through an alias with its own index range: the value is padded on the left to whole
  digits, as the STD_LOGIC_1164 body does (`bf_uvvm_to_hstring_runtime_length`).
- **Record ports constrained by the entity's generics** (6.5.6.2, 6.5.6.3, 14.3.2): the
  element constraints are those the instance's generic map gives
  (`bf_uvvm_port_record_generic_constraints`).
- **A slice or index of a member of an element selected by a run-time index**
  (`v(i).proc_call(1 to n)`, 8.3, 8.5) as a value and as a target, with static or run-time
  bounds (`bf_uvvm_record_element_member_slice`).
- **IS_X of an operand of run-time length** (16.7).
- **Slices by a range attribute** (`a(r'RANGE)`, `a(r'REVERSE_RANGE)`, 8.5, 16.2.2): the
  slice has the index range and direction the attribute denotes, as a value and as a
  target, including a STRING target held as text (`bf_uvvm_range_attribute_slice`).
- **Initial values of protected private variables that read earlier private variables**
  (5.6.3, 14.4.2.5): `variable b : integer_vector(0 to N) := (others => a)` sees the value
  `a` was just given.
- **STANDARD array type marks after a context reference** (13.4, 16.3): `integer_vector`,
  `bit_vector` and the other STD.STANDARD array types keep their identity when the unit
  reaches STD.STANDARD through a context declaration analyzed in an earlier compile. The
  identity comes from the analyzed declaration, not from the mark's spelling. Before,
  `type p is access integer_vector` was rejected there
  (`bf_context_reference_standard_arrays`).
- **A STRING function result of run-time length as an element of a record aggregate**
  (9.3.3.1, 10.6.2.1): `(source => pad_string(source, NUL, C_SB_SOURCE_WIDTH), ...)`
  takes the call's characters, and their number is checked against the element's length
  when the aggregate is evaluated. Before, the element was rejected (FSIM-ELAB-VHAGG-006)
  (`bf_uvvm_string_call_record_aggregate`).
- **A record element of an array element as an `out` or `inout` variable actual**
  (4.2.2.2, 6.6.2, 8.3, 8.4): `bump(v(1).n)`, `bump(v(i).a)`, and
  `disable(id, vvc_config.msg_id_panel)` with `alias vvc_config is shared_config(IDX)`. The
  value the formal leaves is copied back to that element only. For a run-time index, the
  index is evaluated and checked against the prefix's range at the call. Before, such a
  call could not be lowered; the gap predates gate BF
  (`bf_uvvm_indexed_element_member_copy_out`).
- **A slice with run-time bounds of a record element as a target** (8.3, 8.5, 10.6.2.1),
  such as `cov_bin.bin_vector(n to n + k - 1) := ...` for an `out` record formal
  (`bf_uvvm_record_member_slice_copy`).
- **An index outside its prefix's range is an error only when the name is evaluated**
  (8.4). A subprogram called with the actual NO_ALERT may index an array whose range
  starts at NOTE, as long as it does so only under `if l /= NO_ALERT`. This holds for an
  element of any width, including through an access value (UVVM's
  `v_current_ptr.element_data.alert_level_print(alert_level)`). If the index is evaluated,
  it fails its index check when it runs. Before, a one-bit element of an object an access
  value designates was rejected at elaboration; the gap predates gate BF
  (`bf_uvvm_static_index_outside_range_unevaluated`).
- **A scalar constant has the value of its initializer when the declaration is elaborated**
  (6.4.2.2, 14.4.2.5). `constant C_INIT_VALUE : std_logic := target;` in UVVM's `gen_pulse`
  (`target` is a signal formal) keeps the value `target` had at the call. Later
  assignments to `target` do not change it, so `target <= C_INIT_VALUE` after the pulse
  restores the old value. Before, a constant of an enumeration, logic or BOOLEAN type whose
  initializer did not fold was evaluated again at each read. In irqc_demo_tb, the reset
  pulse therefore never ended. The gap predates gate BF
  (`bf_uvvm_scalar_constant_from_signal_formal`).
- **A context declaration names no library as WORK** (13.3, FSIM-VHDL-PARSE-304). A
  library clause in a context declaration may not define the logical name WORK. A use
  clause or context reference in it may not have a selected name whose prefix is WORK.
  The extended identifier `\work\` is another name (15.4.3). A design unit's own context
  clause may still name WORK (13.2). nvc 1.23.1 and Vivado xsim 2025.2.1 reject such
  context declarations too. Before, fsim accepted them; fsim's own test sources that used
  them now place the packages and contexts in another library.
- **A vector constant whose index range is a formal's range** (`constant C : std_logic_vector(target'range) :=
  target;`, 16.2.3) takes that range's direction from the formal's actual (4.2.2.2). Before, the constant had folded
  bounds but no direction, so it had no width and was evaluated again at each read, like the scalar case above
  (`bf_uvvm_scalar_constant_from_signal_formal`).
- **An unprefixed call of a sibling method from a subprogram declared in a protected method** runs on the object the
  enclosing method runs on (5.6.2, 12.1). An example is UVVM generic_sb_pkg: `check_received` declares
  `check_received_instance`, which calls `get_pending_count(instance_num)`. Before, the call found no object, and the
  callee's read of a private variable failed to elaborate (sb_uart_sbi_demo_tb, the cr_fc and uart scoreboards). The
  gap predates gate BF (`bf_uvvm_sibling_method_from_nested_subprogram`).
  A subprogram declared in a method also reads and writes the object's private variables. Before, a write from such a
  nested subprogram was lost when the method continued. The gap predates gate BF.
- **A scalar constant whose value is set at elaboration is a local of its declared subtype** (6.4.2.2, 14.4.2.5). Its
  readers read that local. Before, the constant from the entry above had no run-time binding in a subprogram.
- **An array aggregate with an `others` choice may not be assigned to `p.all`** when the access type designates an array
  subtype that is not fully constrained (9.3.3.3 e), FSIM-VHDL-SEM-132). The aggregate then has no index range. nvc
  1.23.1 and Vivado xsim 2025.2.1 reject it too. Before, fsim accepted it
  (`analysis_errors/k5_others_aggregate_unconstrained_dereference`). An access type that designates a constrained array
  subtype is still accepted, as both checkers accept it (owner question Q-BF-02).
- **An alias of an element of a multidimensional array denotes that element** (6.6.2, 8.4). Every name through the alias
  is rewritten into the aliased name, as for an alias of an element of a one-dimensional array. An example is UVVM's
  `alias vvc_config : t_vvc_config is shared_uart_vvc_config(GC_CHANNEL, GC_INSTANCE_IDX)`. Before, such an alias was not
  rewritten: it was rejected as a variable actual, its element assignments failed to elaborate, and its element reads
  gave 'U' (`bf_uvvm_alias_of_multidimensional_element`).
- **A variable of an array subtype whose bounds are known only at run time has those bounds** (5.3.2.2, 14.4.2.5), also
  when it has an initial value. The value is assigned with its length checked (10.6.2.1). An example is UVVM's
  `variable v : std_logic_vector(config.num_data_bits - 1 downto 0) := ...`. Before, such a variable took the length of
  its initial value but had no index range, so indexing it failed to elaborate
  (`bf_uvvm_runtime_bounds_variable_initializer`).
- **The reduction operators accept vectors whose length is known only at run time** (9.2.2, 16.7). This covers both
  `xnor v` and `xnor(v)`. The elements are combined in turn, starting from the operator's identity, so a null vector gives
  that identity. Before, such a vector was packed into a single bit, and the length check failed at run time (UVVM
  uart_bfm_pkg `odd_parity`, sb_uart_sbi_demo_tb). Vivado xsim 2025.2.1 gives '0' for `and` of a null BIT_VECTOR, while
  9.2.2 gives '1' (`bf_uvvm_reduction_of_runtime_length_vector`).

## UVVM as VHDL-2008: values of run-time shape, copy back into parts, protected-object heaps (gate BF round R1, continued)

- **A null value assigned to a variable whose bounds are known only at run time** (10.6.2.1): the value is evaluated, and
  its length (zero) is checked against the target's when the statement runs. TO_BITVECTOR, TO_STDULOGICVECTOR and
  TO_STDLOGICVECTOR of a null array, also through a qualified expression (9.3.5), give the null result after their
  actuals are evaluated (16.7). Before, both failed to elaborate; the gaps predate gate BF
  (`bf_uvvm_null_vector_conversion_and_assignment`).
- **An element of a two-dimensional signal as a signal actual** (4.2.2.3, 8.4), written as a call-form name: the
  formal denotes that element (`bf_uvvm_signal_actual_multidimensional_element`).
- **Writes to a part of an element of a designated array of run-time bounds** (8.1, 8.4, 8.5): `p(i)(j) := v` and
  `p(i).m(j) := v` update that part of the designated object. Before, such writes were lost or written into the access
  value itself. This was a silent wrong result; the gap predates gate BF
  (`bf_uvvm_heap_array_element_nested_part_write`).
- **An `out` or `inout` formal whose actual is a slice of run-time length** (4.2.2.2, 8.5), and one whose actual is a
  whole variable of run-time bounds or a slice of a part of an element of such a variable: the formal's value is copied
  back element by element into that slice when the call returns (`bf_uvvm_out_formal_runtime_length_slice_actual`,
  `bf_uvvm_runtime_bounds_whole_actual_and_element_slice`).
- **A slice or element of a record element as an `out` or `inout` actual** (4.2.2.2, 6.6.2, 8.3): `f(v_cmd.data(4 downto
  0))` copies back into those bits of that element only. Before, the copy back wrote the low bits of the whole record:
  the element kept its value and other elements were overwritten. This was a silent wrong result; the gap predates
  gate BF (`bf_uvvm_record_element_slice_actual_copy_back`).
- **Array aggregates of run-time index range** (9.3.3.3). `(X'RANGE => e)` and `(X'REVERSE_RANGE => e)` take the index
  range the attribute denotes. `(a to b => e)` with bounds known only when it is evaluated takes that range, as an
  operand of `=` and `/=` and as a value assigned to a variable of run-time bounds. An aggregate with an `others` choice
  and positional elements or named choices takes the target's index range: positions count from the target's left bound
  in its direction. Before, `q = (1 to nn => true)` failed with a false length error, and a named aggregate initializing
  a variable of run-time bounds failed to elaborate; the gaps predate gate BF
  (`bf_uvvm_range_choice_aggregate_runtime_bounds`, `bf_uvvm_range_choice_aggregate_relation`,
  `bf_uvvm_others_aggregate_runtime_bounds`). Vivado xsim 2025.2.1 reverses `(X'REVERSE_RANGE => e)` and aborts on the
  relation fixture; nvc 1.23.1 agrees with fsim.
- **A choice of an array aggregate that is not locally static, or a null range choice** (9.3.3.3), is legal only in an
  aggregate with one element association that has one choice: `FSIM-ELAB-VHAGG-022`. Before, fsim accepted it when the
  aggregate's context has run-time bounds (a static context already gave `FSIM-ELAB-DYNINDEX-002`). An `others` choice
  is not held to the rule: nvc 1.23.1 and Vivado xsim 2025.2.1 accept `(n => '1', others => '0')`'s `others`. nvc 1.23.1
  rejects variable and generic choices too; xsim accepts them
  (`analysis_errors/aggregate_choice_not_locally_static`).
- **The logical operators on arrays of run-time bounds** (9.2.2): AND, OR, NAND, NOR, XOR, XNOR and NOT combine the
  elements by position, with the operands' lengths checked when they are evaluated
  (`bf_uvvm_logical_operators_runtime_bounds`). STD_MATCH of STD_ULOGIC_VECTOR operands of run-time length uses the
  NUMERIC_STD relation (16.8) (`bf_uvvm_std_match_runtime_slices`).
- **The image of a slice with run-time bounds** (TO_STRING, 16.2.2, 16.7) of an object of static length, and of an element
  of a designated array: the slice's elements. Before, it failed to elaborate (`bf_uvvm_runtime_slice_image`). Vivado
  xsim 2025.2.1 reverses the slice's direction there; nvc 1.23.1 agrees with fsim.
- **A conditional variable assignment** (10.6.3) **and a selected expression** (2019 9.3.x) are typed as their equivalent
  forms: each value has the target's type (9.3.2), so `s := "abcd" when c else "ab" & "CD"` resolves its `&` to the
  STRING concatenation. A value of STRING held as text is evaluated only in the arm the conditions choose. Before, the
  front end represented both as an untyped call, and a value whose meaning needs the context type (a concatenation)
  failed to elaborate; the gap predates gate BF (`bf_uvvm_conditional_value_string_slice`).
- **Designated objects created inside a shared protected object's methods** (5.4, 5.6.2). An access value that a private
  variable holds designates the same object for every process that calls the object's methods. The heap of each access
  type that the private variables reach (directly, as elements, or through designated objects) belongs to the object.
  It is read where a method starts and written back where the method ends or calls another subprogram, as the private
  variables are. Before, each process had its own heap, so a process dereferencing a value another process allocated
  failed with "null, stale, or foreign handle" (UVVM `ti_protected_types_pkg`, cr_fc and uart demos). A process that
  also allocates values of the same access type outside the object's methods is not covered yet (owner question Q-BF-03)
  (`bf_uvvm_protected_heap_shared_by_processes`; Vivado xsim 2025.2.1 fails it, nvc 1.23.1 agrees with fsim).
- **A choice that is one simple name** (9.3.3.3). The rule above applies to it like any other choice of an array
  aggregate. The front end leaves such a choice unmarked because it could name a record element, and the check had
  skipped it, so `(n => '1', others => '0')` with `n` a variable was accepted. In an aggregate with run-time bounds, a
  constant's name as a choice failed to elaborate (`bf_uvvm_others_aggregate_constant_choices`).
- **An alias whose aliased name is a locally static primary is locally static** (9.4.2 d; 1993 7.4.1 c). A simple alias
  follows the object it names, and an element or slice alias is checked through the name it aliases. Before, only the
  globally static rule (9.4.3 f) knew aliases, so UVVM rand_pkg's `(C_MAX_LENGTH => '1', others => '0')` (an alias of
  an adaptations_pkg constant) was rejected (`bf_uvvm_aggregate_alias_choice`). The same rule now also keeps a loop
  parameter out, since it is no constant declared by a constant declaration.
- **"*" of a physical value and a REAL, and "/" of a physical value by a REAL** (9.2.7): the value is
  `Tp'Val(INTEGER(REAL(Tp'Pos(P)) * F))`, rounded to the nearest integer (9.3.6). fsim rounds a value exactly half way
  away from zero, as nvc 1.23.1 does. Before, when the REAL was computed at run time, the physical operand's integer was
  read as a REAL, and a negative product came out with only its sign bit set. UVVM clock_generator_vvc's jitter sum
  made uart_vvc_demo_tb wait for a negative time. The gap predates gate BF (`bf_uvvm_real_times_physical`). Vivado xsim
  2025.2.1 truncates toward zero (0.6 um gives 0 um); nvc 1.23.1 agrees with fsim.
- **An allocator in a protected object's private variable's initial value** (5.6.2, 6.4.2.4) designates an object of
  the object's heap. The private variables are initialized at the first method call, after the object's heaps are read.
  Before, the initializer allocated into the method's own heap, which the heap read then replaced, so the first
  dereference failed (UVVM rand_pkg `ran_incl => new t_null_range_int_vec`, cr_fc demo)
  (`bf_uvvm_protected_private_allocator_init`).
- **The INTEGER operand of a NUMERIC_STD operator with a vector** (16.8.5.3) is an INTEGER expression, computed at
  INTEGER's width. The package body then converts its value to the operation's length (TO_SIGNED, TO_UNSIGNED).
  Before, when the operation was wider than 64 bits, an operand that is an expression (`v * (i + 1)` with a 33-bit `v`,
  `s + (-2)` with a 66-bit `s`) was computed at the operation's width and came out unknown. UVVM func_cov_pkg's
  create_bin_range (cr_fc demo) hit it. The gap predates gate BF (`bf_uvvm_numeric_integer_expression_wide`).
- **A function that completes other than by a return statement** (10.13) fails where its statements end:
  `FSIM-RUN-CHECK` "VHDL function 'f' completed without executing a return statement", and the run ends. Before, the
  call returned the result subtype's default value and the run went on. This was a silent wrong result; the gap
  predates gate BF (`runtime_errors/bf_function_end_without_return`, F-BF-25). nvc 1.23.1 and Vivado xsim 2025.2.1
  stop with an error.

## Run-time check wording (Q-BF-10, owner 2026-12-05)

Each run-time check reports one message whichever lowering emits it (static
packed body, shaped/generic body, captured value): a length check is "VHDL
array length N does not match its target's length" (N where the path knows
it, IEEE 1076-2008 10.6.2.1, 14.7.3.4), an index check "VHDL index is outside
the index range of its prefix" (8.4), an integer subtype check "VHDL value
outside of the INTEGER subtype range L to H (value V)" (5.2.1, 14.7.3.4).
LRM-neutral wording change; tests keyed on the old texts were updated.

## Protected object writes in a recursive private procedure (gate BF)

A private procedure of a protected body that calls itself (UVVM
func_cov_pkg add_bins_recursive) updates the object's variables in every
activation (IEEE 1076-2008 5.6.2): fsim lost the writes of the inner
activations (the caller's automatic frame restore put back its cached copy of
the member after the call). Fixed for every budget; fixture
bf_vhdl_protected_recursive_member_write, values checked on nvc 1.23.1 and
Vivado xsim 2025.2.1.
