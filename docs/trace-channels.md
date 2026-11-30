<!-- SPDX-License-Identifier: Apache-2.0 -->
# Compiler trace channels

fsim records the decisions its compiler phases take (name lookup, overload
resolution, typing, box defaults, specialization, elaboration binding) on
named trace channels. A channel is off unless the environment turns it on,
and costs one relaxed atomic load and one bit test at each site while off.
Channels replace temporary probes and debugger breakpoints: a channel is a
documented, permanent feature of every build.

These channels are not waveform tracing; see [tracing.md](tracing.md) for
VCD and FST.

## Environment

| Variable | Value | Effect |
| --- | --- | --- |
| `FSIM_TRACE` | `<name>[,<name>...]` or `all` | Turns the named channels on (`all`: every channel). Names are exact; blanks around a name and empty items are ignored. A name that is no channel is ignored, and the process prints one warning line on stderr naming it and listing the valid names. Unset or empty: every channel is off. |
| `FSIM_TRACE_FILE` | a path | Appends the records to this file instead of stderr. A file that cannot be opened is reported once on stderr and the records go to stderr. |

Each process reads `FSIM_TRACE` once, at the first site it reaches; a change
of the environment after that changes nothing in that process. Every fsim
command (`compile`, `elaborate`, `simulate`, ...) reads it, so one setting
covers a whole compile-elaborate-simulate sequence:

```sh
FSIM_TRACE=vhdl-overload,vhdl-box-default FSIM_TRACE_FILE=trace.log \
  fsim compile --standard 2019 design.vhd
```

## Record format

Every record is one line:

```text
fsim-trace <channel> <path>:<line>:<column>: <message>
fsim-trace <channel>: <message>
```

The location is the source position of the decision (the name, expression,
association or instance it is about) where the site has one, as the
diagnostics spell it; the second form has none. The message names the
decision: the candidates or their count, the choice, and its reason. A line
is formatted whole and written under one process-wide mutex, so records of
concurrent threads (lowering and compile run threads) never interleave; a
newline inside a message is written as a blank. The order of records from
different threads is not defined.

## Channels

| Channel | Phase | Each record |
| --- | --- | --- |
| `vhdl-lookup` | analysis (name resolution) | One ordinary VHDL name resolved by visibility (IEEE 1076-2019 12.3, 12.4): the name, how many of its parts were looked up, the status (found, ambiguous, not found), the counts of declarations, STANDARD entries, implicit operations and units it denotes, conflicting use clauses, and for one declaration where it is declared. Also, at any later phase, a name of an analyzed unit for which a reader found no stored result (gate BD D6': an internal error for a declaration, counted for an entity without one): the reading site, the name and the scope. |
| `vhdl-overload` | typing; analysis (generic map) | Overload resolution (12.5): an expression whose interpretations are several, with the one chosen (its designator, operand and result types), how many there were, how many fit the context type and the least cost; an ambiguous expression (FSIM-VHDL-TYPE-002) with the candidates. Also the subprogram an explicit actual of a formal generic subprogram denotes (6.5.7.2). |
| `vhdl-typing` | typing | A complete context left untyped (unmodeled, for example a classified interface type), a condition converted by `??` (9.2.9), an expression with no interpretation or none of the context type (FSIM-VHDL-TYPE-001), and a type its context does not determine (FSIM-VHDL-TYPE-003). Also each user-defined attribute name given its value (7.2, 8.6): the designator, the prefix and where the decorating attribute specification is written, and whether the value's node replaces the prefix node; a rejection prints its code. Each subprogram and architecture the FOREIGN attribute decorates (7.2, 20.2.4), with the specification's value. A FOREIGN specification naming, through an alias, a subprogram of another design unit (not marked). Also, at lowering (gate BD2 K5), an attribute name typing left without an interpretation where a lowering reader reads its stored predefined attribute (16.2) or operation (the designator is never compared, the node denotes none), with the reader and the instance; and a subtype with no written type mark where a VHDL conversion reads what its element mark denotes (9.3.6). |
| `vhdl-box-default` | analysis (generic map, project bindings) | The actual of a formal generic subprogram left to its default (6.5.6.2): the box default or the subprogram-name default, the subprogram chosen (and where it is declared), a STD.STANDARD or implicit predefined operation, ambiguity (FSIM-VHDL-INST-004) or no actual, with the number of visible candidates. Also each instance an `fsim::bind` target retargets: the entity whose formals and box defaults analysis then decides. |
| `specialization` | specialization | A design-unit specialization created (unit, language, its actual identities, hierarchy identities, units, generates selected and left out); a derived parameter specialization (`with_parameter_bindings`) with the formals it fixes, or its refusal and the reason; a selected name the specialization evaluator reads as an element of a record object (the prefix, whether it has a value, the actual of a formal generic prefix, whether the element was projected); a `'SUBTYPE` actual of a generic type it refuses, and why. Also a SystemVerilog class type actual named through a type parameter of the instance being lowered (`E #(V::t)`, IEEE 1800-2023 8.25.1): the class and the canonical identity the actual binds, or `(unresolved)`. |
| `elab-binding` | elaboration | The unit an instance binds to and why: a project binding (`fsim::bind`), the target analysis linked, or the one candidate of the library search scope; each failure (FSIM-ELAB-BIND-012/013/015/016/017/059) with its candidates. Also each instance path a project binding names, and duplicates; a VHDL formal port subtype completed from its actual, a port range taken from its actual, and a VHDL block port that does not match its actual (FSIM-ELAB-VHBLOCK-003). Also each VHDL name an elaboration or lowering site asked for a signal and found none by declaration identity (VHDL signals, ports, aliases and the constants and generics kept as signals are bound to their declarations, never found by simple name): a name actual (block, entity, component, mixed-language or SystemC port; a slice prefix; a mode-view element; an alias target; a VITAL delay actual) with no stored declaration (an analysis gap; it denotes no signal), and a VHDL object the lowerer finds no signal bound to (`lowering: VHDL object ...`). |
| `hir-parameter-units` | lowering | A derived parameter unit (K4) asked for by a call's facts: derived within the budget (its count of the budget), found built (memo), refused by its derivation, refused by the (base unit, body) budget, or derived past the budget because a native operation needs its facts (native exemption, owner decision 11-24); each with the body and its key's value and shape counts. Also each call lowered generically past the budget, with how many formals the native exemption still fixes. And the shape a VHDL formal takes from its actual (`actual shape`): a string literal actual of an unconstrained formal, a formal skipped (no array or predefined vector type), and the width, element width and ranges an unconstrained formal takes. |
| `hir-frames` | lowering | A callable frame of a VHDL function, STRING function or procedure call: new or reused, the body, whether it lowers in a derived parameter unit, and its key. Also why a callable body is not memoized: `body-memo no key <memo key>: <reason>` and `body-memo refused <memo key>: <reason>` (with the operation type that refused). And each lowered callable body (`callable-body`): its name, declaration, operation count and lowering time in microseconds. |
| `hir-vhdl-shape` | lowering | How the prefix of a VHDL selected name (a record element, or an element of the object an access value designates) resolved: the member, the prefix's subtype, kind and first operand, its array selection (declaration, root, dynamic indices, offset, width) and target declaration. Also the shapes of VHDL values: a function result's (`function-result`: proved, returned or none, with width and range), a composed expression shape (its ranges and element constraint count), an initialized object's and a contextual one; the subtype an array-valued expression has (`array-valued`), a numeric projection's operand subtype (`numeric-projection`) and a callable formal's subtype taken from its binding (`formal-subtype`). |
| `artifact-bytes` | artifact | The bytes the process-table codec writes: the whole table, its templates, row count, the bytes of the rows' operations and sensitivity, and the template count. |
| `design-ir` | artifact | One reason the design IR projection of the runtime design was rejected (a count, id, path or identity that differs), with the values compared. |
| `elab-templates` | elaboration | Why a cached template is not used: a concurrent-statement template rejected (`lowering-reject: <reason> <path>`), a VHDL statement and why it is not iteration-invariant (`iteration-variant`, `iteration-statement`). |
| `elab-dpi-type` | elaboration | One DPI argument type reference mapped: depth, spelling, target, packed range and dimensions, and the C type letter and width or `none`. |
| `sv-coverage` | frontend | A covergroup variable, `new` assignment or instance resolved: owner, name, type, candidates, or an instance rejected by its cross inventory. |
| `sva` | frontend | An SVA directive: its monitor plan, or the reason it stays with the earlier evaluator. |
| `kernel-plan` | kernel planning (once per plan or member, never per event) | The collapse census (each refusal cause with direct and cascade counts, and detail lines), the return-target pruning of a member, and a member's body specialization result (reachable, out, reads, steps, blocks, accepted or rejected). Also, once per kernel, each wired formal (the signal, its source, and whether a wire of its resolver or its conversion member drives it; a resolver that is the kernel's host reads its original program), and where each driver source of a resolved or user-resolved slot starts: its host driver record (and whether that carries the default of the formal the driver drives, IEEE 1076-2019 14.7.2), the formal's default, or the drivers' initial value. |
| `sv-lookup` | after analysis (specialization, elaboration, lowering) | A retained SystemVerilog name (`sv::Name`) a reader asked about with no stored result it accepts (gate BD2 K3: analysis stores the declarations each name denotes, `Name::selected` and `Name::overloads`, and no reader looks the spelling up again; the reader gets not found): the reader (the calling site), the name, the use scope, and the reason (no stored selection, or a stored selection not of the kind the reader accepts). Also a scoped name (`X::t`) whose qualifier analysis did not store (`no stored qualifier at ...`; analysis stores what the qualifier denotes, `ScopeQualifier`: the type parameter X of a dependent name, the class of `C::t`): the reader (`systemverilog_class_scoped_typedef`, `systemverilog_dependent_type`), the name, and for a type its class scope and whether its target is resolved; the name selects nothing. And a name or call expression with no retained name a reader asked about (`no retained name at resolve_expression_name`: a marked call, an operator, a generated node), which denotes no declaration. A dependent name `X::t` whose type parameter X is bound to an actual that carries no stored class (`no stored class at systemverilog_class_scoped_typedef`: the name and the actual's spelling); it selects nothing. A named type whose target is not stored on the reference selects nothing and is not recorded (k3sv5 deleted its spelling lookup); a type parameter `T` analysis stored as the reference's qualifier is read from there. Also, in the linker (gate BD2 K3), each type slot of a retained SystemVerilog HIR record (a TypeId or optional TypeId field) whose stored target a library object projection drops because another object owns it: the holder (unit, declaration, type, expression, statement, process, class or instance, with its id and name), the slot position, the target, and whether an anchor keeps it (`kept by anchor <library>::<package>::<typedef>`: the typedef of a package or compilation-unit scope, IEEE 1800-2023 26.3, 3.12.1, that declares the type, or `(its written type)` that renames it, 6.18) or it is `dropped (<reason>)`; and at link each slot restored from its anchor (`restored from its anchor to type N`) or an anchor not restored (no holder record; no typedef of its identity in this link, the provider being linked later; several typedefs of its identity; its typedef names no type; anchors of the slot disagree). |
| `sv-names` | analysis (SystemVerilog name binding) | One census record per analysis pass of the SystemVerilog names the analysis binder (`LinkedEnvironment::bind_name`) resolves: the count of names, the count per name form (the node: name, call, system call, task statement, pattern; its marker; the spelling's shape: simple, dotted, `.member`, scoped, `$`), outcome (unique, ambiguous, class, not found, dependent through a type parameter, hidden by a genvar, skipped, or `form`: a name whose form decides it denotes no declaration and is looked up by nothing: a system task or function, `this`, `super`, a method selected on an operand, an operator) and whether the HIR builder had retained a selection, and the 40 most frequent spellings that denote nothing. |
| `sv-class-scope` | after analysis (specialization, elaboration, lowering) | A typedef `X::t` selected through a type parameter X bound to a class (IEEE 1800-2023 8.25.1): the unit it resolves in (the class unit the actuals derive, with the actuals, or the selecting unit when the class keeps its defaults), the type it denotes there and its member count. Also the width a lowering reader gives a structure or union type and the unit it read the members in, and each dependent member selection or method call a unit leaves unbound (`dependent select <expression> .<member> unbound in unit <unit>: <reason>`: the binder's reason, which FSIM-ELAB-SVSELECT-002 reports when no unit binds it; IEEE 1800-2023 7.2, 8.25), and each dependent task or function call statement (`dependent task <statement> .<method> unbound in unit <unit>: <reason>`; 8.13, 8.25). |
| `sv-class-spec` | after analysis (artifact load) | The class specializations derived from the compiled HIR when a `.fsimdesign` loads untrusted or the channel is on (IEEE 1800-2023 8.25): each specialization identity, each declaration with the specialization it maps to, and each derivation error. Also, when the specializations are derived, each parameterized class whose default specialization the design references by its bare name outside the class (`default referenced <class>`: a declaration's or a type parameter default's type, an expression's, IEEE 1800-2023 8.25); a class with no such reference has no default specialization. At lowering and specialization (any load): each class specialization demanded (`demand`: the class, its actual counts, the context and the specialization identity or `(failed)`) and the specialization a class member call runs in (`member call`); the specialization a static selection's class owner named through a class typedef denotes (`class-scope owner 'C::t' denotes <specialization>`, `C#(A)::t::f()`, IEEE 1800-2023 6.18, 8.25.1). |
| `sv-constant` | elaboration (constant evaluation) | The SystemVerilog constant evaluator (IEEE 1800-2023 11.2.1, 6.20): a structure array element read or missed, a `$bits` operand, a typed name, an element, a pattern member that failed, a class constant and its value; a typed pattern cast that does not take its aggregate type's layout; a constant function compiled to a program or refused. Also, at lowering, a SystemVerilog aggregate comparison folded to a constant: an operand the evaluator could not fold (`aggregate fold operand`, with its error) and the two images compared (`aggregate fold images`). |
| `elab-parameters` | elaboration (SystemVerilog instance parameters) | Each SystemVerilog parameter binding of an instance, `<instance>.<formal> = <value> (binding <identity>)` (23.10), and the evaluation error of a parameter value that did not fold to a constant. Also, at lowering, each hierarchical parameter read through an instance (`hierarchical parameter read`): the instance, the formal, the member path, and whether the whole value and a matching specialization with a source unit were found. |
| `hir-lower-failures` | lowering | Why a HIR construct was rejected and left unlowered. The channel gates the sites that print a rejection (`trace_lowering_failures()`); those sites still write `[fsim-hir-lower]` lines on stderr, not through `FSIM_TRACE_FILE`. Records written through the channel: why a VHDL aggregate was not lowered without a diagnostic (`vhdl aggregate <expression>: <reason>`) and both subtypes of an element rejected for its contextual subtype (`vhdl aggregate element`); why a SystemVerilog enumeration method has no enumeration profile (`sv enumeration method|declaration|type ...: <reason>`, with the type as written and as resolved); a VHDL type conversion to a STD.STANDARD type mark with a run-time-shaped operand (`vhdl shaped conversion <expression>: STANDARD target subtype ...`) whose STANDARD target subtype is constrained or has no effective subtype (F-K-V180); a VHDL type conversion rejected as not closely related (`vhdl conversion <expression>: not closely related; ...`, FSIM-ELAB-VHCONV-003) with whether each side's subtype is a predefined array, has a declared type mark, and whether it is a CHARACTER-array conversion; why a VHDL conversion to STRING of a non-STRING operand is no CHARACTER-array conversion (`vhdl string conversion <expression>: <reason>`, with whether shaped lowering is active), and why a run-time STRING operand of a conversion to another CHARACTER array was not taken or not lowered (`vhdl shaped conversion <expression>: STRING operand ...`); the container element type of a shaped declared CHARACTER array imaged as its characters (`vhdl shaped image <expression>: ...`). |
| `hir-sv-value-path` | lowering | A SystemVerilog structured value path (7.2, 7.4) rejected (the line of the rejecting check), a member step its root's type does not have (`member <m> not in {<members>} of root '<name>' declaration <id>`), an unknown step, the leaf shape of a path (members, object, dimensions, width), a write or nonblocking write rejected, and a container value for an assignment target that was not lowered. Also the two copy-out refusals of `lower_hir_packed_copy_out` (`copy-out piece=...`: a width that differs from the target's, or a target that is not a place). |
| `hir-sv-signed` | lowering | A SystemVerilog array reduction (`sum`, `product`, `and`, `or`, `xor`; IEEE 1800-2023 7.12.3), of an array named directly or of an object's container property (`h.q.sum()`), whose signedness is asked: `asked expression=<id> receiver=<id>` when the question is put, then `reduction ...` when the reduction rule reads the container type the receiver has (`element_kind`, `signed_elements`; `untyped` when none is known) with the operand count (a with clause has more). An `asked` record with no `reduction` record means an earlier rule answered. |
| `vhdl-operator-undecided` | typing (census, after each run over whole units); lowering | One VHDL operator node (a unary or binary node with an operator symbol, gate BD2 E7.0) that typing left with neither a predefined operation nor a declared function (IEEE 1076-2019 12.5; `applied_operator` reads it as undecided): the operator, its arity and the reason (an unmodeled operand, an operator a package without declarations supplies, an operator selected from a generic or undeclared prefix, an interpretation with a parameter of unknown type, a classified interface type context, no interpretation or an ambiguous one, a typed node with neither result, or a node no typed context reached). A run that met calls of subprogram instances not yet copied (IEEE 1076-2019 4.4) is followed by a run over the same units against the copies: it writes one `provisional run` record (no location) instead of its nodes, which the following run counts. The transitional fallback of E7.1 is deleted (E7.2): the lowering writes one `lowering:` record each time it meets an operator node typing left undecided (the operator and its arity); it takes no predefined operation for it. A node met by several lowering paths writes one record per path. |
| `sv-constraint-binding` | specialization (compile and every object load) | Each name of a class constraint bound in a specialization deriving its class (IEEE 1800-2023 18.5; owner Q-m45-25: the semantic class specializations bind them, the frontend specializer is retired): the class, the name, the binding's kind (property, parameter, foreach iterator, method, state variable), its specialization, canonical identity, constant value and solver type (form, built-in type, width, signedness, state count, nominal spelling, packed range). A name no specialization binds prints `unbound`. Each binding that differs from the one the compiled HIR held before the pass (`differs`: both lists).|

### Sites

Line numbers are those of the commit that added the channels; the function
names stay.

| Channel | Sites (file:line, function) |
| --- | --- |
| `vhdl-lookup` | src/semantic/compiled_design_vhdl_analysis.cpp:5068, 5081, 5089, 5095 (`resolve_ordinary`: not found, no member, not visible, found), record written by `trace_lookup` (:5120); src/semantic/compiled_design_resolver.cpp:3196 (`note_vhdl_lookup_fallback`, from `note_vhdl_unstored_reference` :3319 and `note_vhdl_unstored_name` :3332) |
| `vhdl-overload` | src/semantic/compiled_design_vhdl_typing.cpp:3555 (`select`: ambiguous, TYPE-002), :3597 (`select`: chosen among several); src/semantic/compiled_design_vhdl_analysis.cpp:2262 (`bind_subprogram`: an explicit actual, outcomes at :2365-2423) |
| `vhdl-typing` | src/semantic/compiled_design_vhdl_typing.cpp:3431 (`select`: left untyped), :3454 (no interpretation, TYPE-001), :3510 (`??` conversion), :3521 (none of the context type, TYPE-001), :3585 (not determined, TYPE-003); `bind_user_attribute` (a user-defined attribute name's value, or its rejection through `report_once`); `mark_foreign` (a foreign subprogram or architecture); src/elaboration/lowerer_hir_expression.cpp (`note_hir_vhdl_untyped`, from `lower_hir_vhdl_signal_attribute` and `hir_vhdl_path_attribute`; `hir_vhdl_stored_mark`, from the conversion lowering's element and CHARACTER marks); src/elaboration/lowerer_hir_capability.cpp (`note_hir_vhdl_untyped`, from `hir_vhdl_attribute_profile` and `hir_vhdl_signal_attribute_profile`) |
| `vhdl-box-default` | src/semantic/compiled_design_vhdl_analysis.cpp:2262 (`bind_subprogram`: a default actual; outcomes at :2365 ambiguous, :2372 chosen, :2389 nothing named, :2400 STANDARD, :2416 implicit, :2423 none), :3852 (`bind_retargeted_instance`) |
| `specialization` | src/semantic/compiled_design_specialization.cpp:20210 (`SpecializedHirUnit::SpecializedHirUnit`), :21259 (`with_parameter_bindings`: refusals via `refuse` at :21268, derived unit at :21389); `evaluate_vhdl_selected_value` (record element read), `infer_vhdl_type_actual` (`'SUBTYPE` actual refused); src/semantic/systemverilog_class_specialization.cpp (`ClassSpecializer::demand`: a type actual of the instance) |
| `elab-binding` | src/elaboration/hierarchy_resolution.cpp:3507 (`binding_for`), :3584 (`compiled_instance_target`: outcomes at :3596-3757); src/elaboration/hierarchy_packages.cpp (`vhdl_port_subtype_from_actual`: the formal and the actual; `materialize_compiled_vhdl_declaration`, `inherited_port_range`: a port range from its actual; `materialize_compiled_vhdl_generated_block`: a block port that does not match its actual, VHBLOCK-003; `compiled_vhdl_name_signal`, `materialize_compiled_vhdl_port_actual`, `instantiate_systemc_ports`, `materialize_compiled_vhdl_declaration` (alias target): a name with no stored declaration); src/elaboration/lowerer_hir_capability.cpp (`hir_runtime_binding`: a VHDL object with no signal bound to its declaration); src/elaboration/lowerer_hir_vhdl_vital_delay.cpp (`lower_hir_vhdl_vital_delay_call`: a VITAL delay actual) |
| `hir-parameter-units` | src/elaboration/lowerer_hir_capability.cpp (`hir_vhdl_parameter_unit`: memo, budget refusal, derive / native exemption / refused derivation, record written by `trace_key`); src/elaboration/lowerer_hir_callable.cpp (`hir_vhdl_call_parameter_unit`: generic call; `hir_vhdl_literal_actual_range`, `hir_vhdl_function_actual_shapes`: the actual shape records) |
| `hir-frames` | src/elaboration/lowerer_hir_callable.cpp (`lower_hir_function_call_value`, `lower_hir_string_function_call`, `lower_hir_vhdl_procedure_call`: frame new or reused); src/elaboration/lowerer_hir_callable_memo.cpp (`hir_callable_body_memo_key`, `record_hir_callable_body`: the memo refusals); src/elaboration/lowerer_hir_callable.cpp (`lower_pending_hir_callables`: `callable-body`) |
| `hir-vhdl-shape` | src/elaboration/lowerer_hir_capability.cpp (`hir_vhdl_member_selection`: a selected name's prefix; `hir_vhdl_array_valued`; `compute_hir_vhdl_expression_subtype`: numeric projection, formal subtype); src/elaboration/lowerer_hir_callable.cpp (`hir_vhdl_function_result_shape`); src/elaboration/lowerer_hir_vhdl_shape.cpp (`vhdl_shape_trace`: composed, initialized and contextual shapes) |
| `artifact-bytes` | src/app/application_design_artifact_codec_internal.hpp (`write_runtime_process_table`) |
| `design-ir` | src/app/application_design_ir.cpp (`valid_runtime_projection`: each rejection, written by `ProjectionTraceLine`) |
| `elab-templates` | src/elaboration/hierarchy_builder.cpp (the concurrent-statement template `why` lambda; `names_variant`, `declaration_invariant` and the statement summary of the iteration-invariance check) |
| `elab-dpi-type` | src/elaboration/dpi_c_type.cpp (`dpi_reference_c_type`) |
| `sv-coverage` | src/frontend/coverage_resolution.cpp (instance rejected by its cross inventory; `collect_sample_calls`: `new`; the variable scan of the resolution) |
| `sva` | src/frontend/verilog_parser_sva.cpp (`resolve_sva_monitor`: the reject lambda and the plan) |
| `kernel-plan` | src/runtime/simir_static_kernel_analysis.cpp (`prune_operations`; `decide_delta_collapse`: census); src/runtime/simir_static_kernel_specialize.cpp (`specialize_member`); src/runtime/simir_static_kernel.cpp (`StaticKernel::StaticKernel`: user and resolved slot driver sources; `plan_conversions_and_wires`: wired formals) |
| `sv-lookup` | src/semantic/compiled_design_resolver.cpp (`note_systemverilog_unstored_name`, from `resolve_systemverilog_name`; `resolve_expression_name`; `systemverilog_class_scoped_typedef`; `systemverilog_dependent_type`); src/semantic/compiled_design_linker.cpp (`project_systemverilog_type_targets`, `restore_systemverilog_type_targets`) |
| `sv-names` | src/app/application_compiled_environment_sv.cpp (`LinkedEnvironment::resolve`, `NameCensus::write`) |
| `sv-class-scope` | src/semantic/compiled_design_resolver.cpp (`trace_class_scoped_typedef`, from `systemverilog_type`); src/elaboration/lowerer_hir_capability.cpp (`hir_systemverilog_type_width`: an aggregate's width); src/semantic/compiled_design_specialization.cpp (`bound_dependent_select`: an unbound dependent selection or method call; `bound_dependent_task`: an unbound dependent call statement) |
| `sv-class-spec` | src/app/application_phase_design.cpp (`load_design_artifact`: the specializations derived at an artifact load); src/semantic/systemverilog_class_specialization.cpp (`ClassSpecializer::run`: `default referenced`; `ClassSpecializationIndex::specialize`: `demand`; `ClassSpecializer::run`: `class-scope owner`); src/elaboration/lowerer_hir_callable.cpp (`hir_class_member_specialization`) |
| `sv-constant` | src/elaboration/hierarchy_sv_constant_evaluator.cpp (`sv_const_printf`, the evaluator's steps; the typed pattern cast; the program compile and refusal); src/elaboration/lowerer_hir_expression.cpp (the aggregate comparison fold) |
| `elab-parameters` | src/elaboration/hierarchy_sv_parameters.cpp (`resolve_compiled_systemverilog_parameters`); src/elaboration/lowerer_hir_expression.cpp (the hierarchical parameter read) |
| `hir-lower-failures` | src/elaboration/elaborator_internal.hpp (`trace_lowering_failures`, the gate of the rejection prints in the lowerer); src/elaboration/lowerer_hir_expression.cpp (`lower_hir_vhdl_aggregate`: `trace_aggregate_rejection`, `trace_mismatch`); src/elaboration/lowerer_hir_container.cpp (`hir_systemverilog_enumeration_method`, `hir_systemverilog_enumeration_profile`, `hir_systemverilog_enumeration_type_profile`); src/elaboration/lowerer_hir_vhdl_shaped.cpp (`hir_vhdl_shaped_conversion`); src/elaboration/lowerer_hir_expression.cpp (the VHCONV-003 rejection of a type conversion) |
| `hir-sv-value-path` | src/elaboration/lowerer_hir_value_path.cpp (`sv_value_path_trace`: the path builder, the leaf shape, the write and nonblocking write); src/elaboration/lowerer_hir_statement.cpp (the assignment whose container value was not lowered); src/elaboration/lowerer_hir_expression.cpp (`lower_hir_packed_copy_out`: the copy-out refusals) |
| `hir-sv-signed` | src/elaboration/lowerer_hir_capability.cpp (`hir_expression_signed`: the reduction rule) |
| `vhdl-operator-undecided` | src/semantic/compiled_design_vhdl_typing.cpp (`operator_census`, from `run`; reasons noted by `note_undecided` in `operation` and `select`); src/elaboration/lowerer_hir_capability.cpp (`hir_vhdl_predefined_operator`: a lowering fold or predefined rule that met an undecided node, `lowering: <reader>: '<op>' (<n> operands) undecided`); src/elaboration/lowerer_hir_expression.cpp (`Lowerer::vhdl_operator_operation`: an undecided node, `lowering: '<op>' (unary|binary) undecided: typing stored no operation`) |
| `sv-constraint-binding` | src/app/application_analysis.cpp (`install_compiled_class_specializations`: each bound name and each difference); src/semantic/systemverilog_class_specialization.cpp (`ClassSpecializer::bind_constraints`) |

`compiled_instance_target` binds SystemVerilog instances and SystemVerilog
targets of VHDL instances. A VHDL instance is bound by
`instantiate_compiled_vhdl_unit_in_stack` in
src/elaboration/hierarchy_packages.cpp, which records only its port shapes
(above), not the binding itself; a VHDL instance a project binding names is
recorded by `binding_for`.

## Rules

- **Compiler phases only.** Channels record analysis, typing,
  specialization, elaboration and lowering decisions. No channel site is
  placed in generated kernel code, in the simulation runtime's per-event
  paths (scheduler, interpreter, static kernel execution), or anywhere a
  record would repeat per simulated event.
- **Decision points only.** A site records a decision once where it is
  taken (a name resolved, an interpretation chosen, a unit bound), never
  per token or per loop iteration of a scan.
- **Zero cost when off.** A site tests `fsim::support::trace_enabled`
  (inline: one relaxed load of the process mask and one bit test) before it
  formats anything. Sites never match HDL spellings to decide whether to
  record.
- **One table.** A channel is added in include/fsim/support/trace.hpp: its
  enumerator in `TraceChannel` and its row (name, one-line description) in
  `trace_channels`, and documented here.

```cpp
if (fsim::support::trace_enabled(fsim::support::TraceChannel::vhdl_overload)) {
    fsim::support::trace(fsim::support::TraceChannel::vhdl_overload,
        semantic::trace_location(model, expression.source),
        "'" + name + "' chose " + chosen + " among " + count + " interpretations");
}
```

`fsim::semantic::trace_location` (include/fsim/semantic/trace_location.hpp)
gives the location of a semantic source span.

## Ad-hoc trace variables to migrate

These environment variables predate the channels. Each prints to stderr (or
a file it names) when set. They are listed here to be migrated, each to the
channel named, by whoever owns the file; a migrated variable leaves the
table. Migrated or deleted so far (gate BD2 K5): `FSIM_VHDL_GENERIC_TRACE`
(now `specialization`), `FSIM_D6_LOOKUP_CENSUS` and
`FSIM_D6_LOOKUP_CENSUS_FRAMES` (now records on `vhdl-lookup`),
`FSIM_VHDL_RESOLVE_TRACE` (deleted with the resolver's choosing role:
typing stores the callee), `FSIM_VHDL_MEMBER_TRACE` (now `hir-vhdl-shape`). The trace migration (gate BD2) moved `FSIM_HIR_BODY_MEMO_TRACE` to `hir-frames`, `FSIM_SV_CONST_TRACE`, `FSIM_SV_CONST_CAST_TRACE` and `FSIM_SV_CONST_PROGRAM_TRACE` to `sv-constant`, `FSIM_SV_PARAM_TRACE` to `elab-parameters`, `FSIM_HIR_LOWER_TRACE_FAILURES` to `hir-lower-failures` (the gate only: the rejection prints in owned lowerer files still write stderr), deleted the statement-lowering site of `FSIM_HIR_TRACE_GENERATED_ASSIGNMENT` (a hard-coded line probe), and moved the `FSIM_SV_VALUE_PATH_TRACE` and `FSIM_SV_CLASS_SPEC_TRACE` sites outside the files other workers own. Its second round (E8) moved the lowerer's remaining sites: `FSIM_HIR_CALLABLE_BODY_STATS` to `hir-frames` (`FSIM_HIR_CALLABLE_KEY_TRACE` deleted: `hir-frames` records each new frame's key), `FSIM_VHDL_ACTUAL_SHAPE_TRACE` to `hir-parameter-units`, `FSIM_VHDL_SHAPE_TRACE` and `FSIM_VHDL_ARRAY_VALUED_TRACE` to `hir-vhdl-shape`, `FSIM_VHDL_AGGREGATE_TRACE` to `hir-lower-failures`, `FSIM_SV_VALUE_PATH_TRACE` to `hir-sv-value-path`, `FSIM_SV_AGGREGATE_FOLD_TRACE` to `sv-constant`, `FSIM_HIER_PARAM_TRACE` to `elab-parameters` and the compile-time `FSIM_SV_CLASS_SPEC_TRACE` sites to `sv-class-spec`, and deleted `FSIM_HIR_TRACE_GENERATED_ASSIGNMENT` (its expression-lowering site) and `FSIM_DEBUG_HIR_VHDL_BINDING` (it filtered on HDL spellings). Gate BD2 K5 also migrated
FSIM_VHDL_PORT_TRACE, FSIM_VHDL_PORT_RANGE_TRACE and FSIM_VHDL_BLOCK_TRACE to
`elab-binding` and deleted FSIM_SELECTED_NAME_TRACE with the elaboration
selected-name validator it traced. Variables
marked *stays* belong to the simulation runtime, kernel execution or a
dump/diff tool and are not channels under the rules above. Configuration
knobs (`FSIM_STATIC_KERNEL_*`, `FSIM_KERNEL_MT_*`, `FSIM_PROFILE_*`,
`FSIM_VERIFY_*`, ...) select behavior or profiling and are not listed.
The table holds 13 variables read at 20 sites (file:line where the
variable is read, as of the commit that added the channels).

| Variable | Sites (file:line) | What it prints | Channel |
| --- | --- | --- | --- |
| `FSIM_CLASS_HIR_TRACE` | src/app/application_class_hir_execution.cpp:9850 | class HIR execution: expressions that produced no value | stays (runtime class execution) |
| `FSIM_D4_TYPING_CENSUS` | src/semantic/compiled_design_vhdl_typing.cpp:5977 | (file) typing census of untyped expressions | vhdl-typing |
| `FSIM_KERNEL_DIFF_A` | src/runtime/simir_static_kernel_native_units.cpp:3825 | (name) first body of a kernel body diff | stays (diff tool) |
| `FSIM_KERNEL_DIFF_B` | src/runtime/simir_static_kernel_native_units.cpp:3826 | (name) second body of a kernel body diff | stays (diff tool) |
| `FSIM_KERNEL_DIFF_TEMPLATES` | src/runtime/simir_static_kernel_native_units.cpp:1721 | (index pair) difference of two kernel templates | stays (diff tool) |
| `FSIM_KERNEL_DUMP` | src/runtime/simir_static_kernel_compiled.cpp:631<br>src/runtime/simir_static_kernel.cpp:1242<br>src/runtime/simir_static_kernel_image.cpp:484 | static-kernel member bodies | stays (dump tool) |
| `FSIM_KERNEL_MT_TRACE` | src/runtime/simir_static_kernel_parallel.cpp:75 | multithreaded kernel pool scheduling | stays (runtime per-event) |
| `FSIM_KERNEL_TRACE` | src/runtime/simir_static_kernel.cpp:327 | static-kernel execution trace | stays (runtime per-event) |
| `FSIM_KERNEL_UNKNOWN_CENSUS` | src/runtime/simir_interpreter_profiles.cpp:692<br>src/runtime/simir_static_kernel.cpp:336<br>src/runtime/simir_static_kernel_image.cpp:119 | static-kernel unknown-value census per stride | stays (runtime per-event) |
| `FSIM_STATIC_KERNEL_DUMP_IR` | src/compiler/static_kernel_codegen.cpp:22626<br>src/compiler/static_kernel_codegen.cpp:22654<br>src/compiler/static_kernel_codegen.cpp:22973<br>src/compiler/static_kernel_codegen.cpp:23105 | (directory) LLVM IR of static-kernel modules | stays (dump tool) |
| `FSIM_SVA_TRACE` | src/runtime/simir_interpreter.cpp:6042 | interpreter: SVA monitor finish counts | stays (runtime per-event; the parser site is the `sva` channel) |
| `FSIM_SV_CLASS_SPEC_TRACE` | src/app/application_simulation_impl_core.cpp:2639 | class assignment at run time | stays (runtime) |
| `FSIM_TRACE_SCHEDULER` | src/runtime/scheduler_internal.hpp:1446 | scheduler event trace hook | stays (runtime per-event) |
