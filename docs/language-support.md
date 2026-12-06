<!-- SPDX-License-Identifier: Apache-2.0 -->
# Language support

## Reading this document

fsim's default source profiles are VHDL-2008, Verilog-2005 and
SystemVerilog-2017. Older selectable profiles are VHDL-1987/1993/2000/2002,
Verilog-1995/2001/2001-noconfig and SystemVerilog-2005/2009/2012. The native
boundary uses official Accellera SystemC 3.0.2. “Parsed” below does not
necessarily mean complete legality checking or executable lowering.

Unsupported constructs must produce targeted diagnostics. They must never be
silently discarded.

## Current executable frontend slice

The boundary index and detailed v2 status sections below summarize the
executable current surface. The linked inventories are authoritative for each
revision, type, resource condition, diagnostic, and evidence owner. In
particular, the arbitrary-width status section governs SystemVerilog packed
constants, aggregates, callables, runtime services, and artifacts; a 64-bit
statement is a limit only when that section explicitly retains it for a
particular operation.

Batch 164 is authoritative for Verilog-2005 literals: bit strings, based
numbers, and derived packed values have no arbitrary language-width cap.
Signedness and `X`/`Z` state remain exact across both engines, VPI/public
values, traces, artifacts, relocation, and caches. The explicit VPI `uint32_t`
descriptor width and governed memory/work/trace budgets are physical host or
resource ceilings, not Verilog legality limits.

Batch 166 currently makes VHDL-87, VHDL-93, VHDL-2000 and VHDL-2002 explicit
selectable source profiles while retaining VHDL-2008 as the default. The
selected revision is preserved through source and analyzed logical-library
identity, and incompatible dependency use or reanalysis is rejected instead of
being silently interpreted under another revision. Revision-specific grammar
and predefined environments follow the selected typed revision.
Lexical selection is revision-correct: VHDL-93, VHDL-2000 and VHDL-2008
reserved-word additions remain identifiers before their introduction;
extended identifiers begin in VHDL-93; and VHDL-2008 delimited comments,
question-mark/external-name delimiters, explicit bit-string lengths, decimal
bases, signed/unsigned bases and non-numeric bit digits receive exact-span
migration diagnostics in older modes. Legacy B/O/X literals and arbitrary
bit-string widths remain exact. Declaration selection also enforces the
VHDL-93 introduction of shared variables, groups, alias signatures and modern
file opening, the VHDL-2000 introduction of protected types, and the VHDL-2008
introduction of type, subprogram and package interfaces plus unconstrained
array element subtypes. VHDL-87 `is in`/`is out` file objects normalize to the
same typed open-kind HIR as later declarations. Unavailable features use
`FSIM-FE-VHSTD-003`; malformed forms retain their parser diagnostics. Exact
array bounds, direction and arbitrary-width aggregate values are unchanged.
VHDL-1993 legacy unprotected shared variables execute as one bounded
scalar/packed shared identity with static initialization and deterministic
source-ordered process access. VHDL-2000 and later require a protected type
by default; the legacy form receives `FSIM-ELAB-VHPROTECTED-008`.
For existing RTL that needs legacy shared storage, select
`--vhdl-compatibility legacy-unprotected-shared-variable` when compiling its
VHDL source, or set
`fsim::config set compile.vhdl.compatibility legacy-unprotected-shared-variable`
in the workspace `fsim.tcl`. This option retains the selected language revision and
reuses the bounded legacy storage and scheduling behavior. It applies to
declarations in the opted-in unit, including its generated blocks, and is
recorded in compiled-unit, artifact, and cache identities. It adds no new
cross-process ordering guarantee. Other protected-type checks remain active.
Such a legacy unprotected shared variable also keeps the VHDL-1993 rule for
reads during elaboration (1076-1993 12.3 has no shared-variable restriction):
an expression of a declarative item may read it and gets its initial value.
A shared variable of a protected type, and any shared variable of a unit that
did not select the option, still receives `FSIM-VHDL-ELAB-001` when read there
(IEEE 1076-2008 14.4.1).
Protected private storage and public method calls
execute under both older protected-type revisions. Methods are atomic because
the bounded executable profile rejects suspension and reentry, and every fresh
simulation reconstructs private/shared initial state. Interpreter and LLVM
produce the same VHDL-1993/2000/2002 results without weakening multi-driver
checks for actual signals.
Expression selection is revision-correct as well: `xnor` and the six shift/
rotate operators begin in VHDL-93, while unary logical reductions, `??`,
matching equality, conditional/case expressions, external names and direct
selection/indexing of function results require VHDL-2008. Qualification,
conversion, named association, universal integer actuals and null array ranges
remain available in their older owning revisions. Expected result types
participate in deterministic overload selection; ambiguous package-style
profiles reject explicitly. Interpreter and LLVM execution retain exact
137-bit results, and zero-width null-array frames do not acquire host-word
storage.
Structural selection is revision-correct. VHDL-87 retains component
instantiation, positional/named port maps, explicit sensitivity lists,
packages and configuration declarations. Direct entity/configuration
instantiation, postponed concurrent statements and standalone `report` begin
in VHDL-93. Context declarations/references, `process(all)`, force/release,
sequential conditional/selected assignments, matching case/select, case
generate and if-generate alternatives require VHDL-2008 and receive an exact
migration diagnostic in older modes. Nonstatic input-port expressions require
VHDL-2008; older modes retain whole/selected signal names, historical
single-argument conversion interpretations and static values. A VHDL-93
component/direct-entity application executes an exact selected 137-bit port
actual without narrowing, while the same revision rejects a dynamic composed
port expression that VHDL-2008 elaborates.
Each VHDL unit owns a canonical `ieee-1076-standard:<year>:fsim-v3`
environment with its working library, implicit `std`/`work` and
`std.standard.all` visibility, exact standard declarations and operator
profiles, the `fs` through `hr` time-unit ladder with `fs` as the default, and
revision-correct attributes. File status types, `xnor`, shifts/rotates,
image/value and the signal/name attribute family begin in VHDL-93. Standard
Boolean/integer/real/time vector types, reductions, condition/minimum/maximum
operators and subtype/element attributes remain VHDL-2008-only. Compiler-owned
IEEE packages are parsed under the requesting source's revision, later package
families are rejected at their owning use clause, and one project cannot mix
incompatible revisions of the same intrinsic IEEE environment. Older modes do
not inherit VHDL-2008 string-conversion intrinsics such as `to_hstring`.
VHDL-2019 compilation additionally verifies and snapshots the governed
`std.standard`, `std.textio`, `std.env`, and `std.reflection` sources. Official
IEEE projection includes `numeric_bit_unsigned`, `numeric_std_unsigned`, and
`math_complex` with their revision-correct minimum profiles. Object, library,
and design provenance records each selected compiler-supplied package's VHDL
revision, predefined-environment identity, and complete declaration/body source
digest; stale or unavailable identities are rejected instead of being migrated.
VHDL-2019 conditional analysis accepts `if`, `elsif`, `else`, and either
`end` or `end if`, plus active-branch `warning` and `error` message directives.
Inactive branches remain lexically masked and cannot publish their diagnostic
directives. Protection envelopes are profile gated from VHDL-2008: plaintext
`begin`/`end` envelopes preserve source coordinates and compile their payload,
while `begin_protected`/`end_protected` payload bytes are masked before lexical
analysis and receive one stable unavailable-key-provider diagnostic. Nested,
mismatched, and unterminated protection controls are rejected without exposing
or reproducing protected payload text. VHDL-1993 and older profiles reject the
protection surface, and no compatibility reader or proprietary key provider is
implied.
Compiler-owned IEEE and Synopsys package projections are parsed under every
older selectable revision. The
historical `ieee.std_logic_signed`, `std_logic_unsigned`, `std_logic_arith` and
`std_logic_misc` profiles are explicitly non-standard Synopsys compatibility
dependencies; selecting an older VHDL revision alone does not make them
visible. An explicit use clause injects a clean-room declaration projection
with the historical package name, type/subtype names, conversion/reduction
functions and exact overload profiles. Each analyzed projection records the
package name, selected VHDL year and `synopsys-legacy-ieee:1990-1992` origin in
its compiler-owned revision identity. VHDL-1993 and later projections coexist
deterministically with `numeric_std`; redeclaration and incompatible projection
fail at the owning use/source boundary. The clean-room executable profile
implements the historical arithmetic, comparison, conversion, extension,
shift and reduction families without a host-word width cap. A visible
`std_logic_signed` or `std_logic_unsigned` package controls the interpretation
of ordinary `std_logic_vector` arithmetic and comparison in its owning design
unit, including ascending and descending constraints. `std_logic_arith`
conversions retain exact arbitrary-width results, `std_logic_misc` reductions
propagate standard-logic unknowns and use the historical identities on null
vectors, and zero-width built-in vector constraints remain concrete through
elaboration. Simultaneously importing signed and unsigned vector overloads is
not resolved by preference: the homograph declarations of the two packages
hide each other (IEEE 1076-2019 12.4), so an expression that needs one of them
fails at compile time with `FSIM-VHDL-TYPE-001`; use one package, select the
declaration by an expanded name, or convert to an explicit standard numeric
type.

The revision-indexed conformance corpus is published in
`tests/feature_matrix/vhdl_revision_corpus.tsv`: every VHDL-87, VHDL-93,
VHDL-2000 and VHDL-2002 row owns a legal older semantic witness and an exact
negative witness for a later construct. The companion
`vhdl_synopsys_package_corpus.tsv` assigns every compatibility package its
positive execution, negative diagnostic, arbitrary-width and revision-
provenance evidence. The registered inventory gate verifies every evidence
file and anchor so the published support table cannot drift from executable
coverage.

The serial `fsim.vhdl-standard-mode-closure-matrix` composes that corpus with
the frontend, all four revision/package environments, arbitrary-width numeric
execution, older-mode mixed SystemVerilog execution, artifacts, LLVM, public
C/C++/Tcl services and the MSVC/Windows/tool/resource contracts. It retains a
stage ledger and one verbose log per witness. Exact transcript tokens bind all
four years and packages, interpreter/LLVM O0/O2, 137-bit ascending/descending
operations, historical null reductions, ambiguity rejection, debugger/VHPI/
VCD provenance, caches, relocation, replay and checkpoints. Each owning
execution process applies the portable 6 GiB ceiling; delta-1000, VCD-64,
1,200-second stage and 7,200-second serial-matrix limits are resource ceilings,
not VHDL legality or width limits.

Batch 166 cache identity independently binds the selected canonical VHDL year
and the compiler-owned `fsim-synopsys-ieee-compat-v2` profile. `.fsimlib`
format 2, `.fsimobj` format 4 and `.fsimdesign` format 6 retain each selected
Synopsys package name, revision-specific predefined-environment identity and
exact clean-room source digest. `.fsimdesign` format 7 additionally indexes
that identity per semantic VHDL unit, so standalone debugger, VHPI, activity
and VCD provenance remains available after source/object removal and design
relocation. Object and design provenance digests cover the complete dependency
records. Reload regenerates the current compiler packages and rejects stale,
unavailable, omitted, unordered, unit-inconsistent or digest-mismatched
dependencies with `FSIM-ART-VHDEP-001`, `FSIM-ART-0011` or `FSIM-ART-0014`; it
never silently substitutes a newer implementation. Verilog and SystemVerilog
explicitly use the `none` compatibility profile. An identical VHDL profile
reuses the same native object, while changing the year, compatibility
implementation, package source or design provenance produces a deterministic
miss. Unsupported future object/design schemas retain the established
`FSIM-ART-0001` and `FSIM-ART-0010` diagnostics.

### Mixing VHDL standards in one design

VHDL units compiled with different `--standard` values elaborate together when
their standards lie in one IEEE package family:

| Family | Standards | Why |
| --- | --- | --- |
| Old | 1987, 1993, 2000, 2002 | `STD_LOGIC_VECTOR` is a distinct type |
| New | 2008, 2019 | `STD_LOGIC_VECTOR` is a subtype of `STD_ULOGIC_VECTOR` |

Units of different families (for example VHDL-1993 with VHDL-2008) are refused
with `FSIM-ART-VHDEP-001`: IEEE 1164 and `numeric_std` changed their type
relations between the two families, so one copy of the packages cannot serve
both. Recompile the units with standards from one family.

Within a family the design has one set of compiler-supplied STD and IEEE
packages, the set of the newest standard present, so a type such as
`std_logic_vector` is the same type in every unit and ports connect. Each unit
is still analyzed and lowered under its own standard: a VHDL-2008 unit does
not see VHDL-2019 declarations such as `range_direction`, and a VHDL-1987 unit
does not see `file_open_kind`. An architecture must still have its entity's standard and a package body its
declaration's (`FSIM-FE-VHORDER-011`), and a user-written STD package is still
refused (`FSIM-FE-VHSTD-004`).
Objects of one design must also share a compatibility profile.

INTEGER is one type per design. When any unit is VHDL-2019, STD.STANDARD
`INTEGER`, `NATURAL`, `POSITIVE` and every type derived from INTEGER's range
are 64 bits wide for all units, VHDL-2008 ones included (IEEE 1076-2019
5.2.3.1 requires the range to include +-2**63; IEEE 1076-2008 5.2.3.1 sets only
a minimum of +-(2**31-1), so 64 bits is legal there too). `integer'high`,
range and overflow checks, the kernel and interpreter widths, and the
`vhpiLongIntVal` format VHPI reports follow. A design without a VHDL-2019 unit
keeps the 32-bit INTEGER. A user subtype of a VHDL-2008 unit that spells
exactly the 32-bit range of its base (`subtype word is integer range
-2147483648 to 2147483647`) widens with it in such a design. Mapped `.fsimlib`
libraries still have to share one standard with each other.

Older-revision execution uses that retained identity end to end. VHDL-87,
VHDL-93, VHDL-2000 and VHDL-2002 component hierarchies execute on both the
interpreter and LLVM engines at O0 and O2 when either a SystemVerilog parent
drives a VHDL child or a VHDL parent drives a SystemVerilog child. The common
boundary retains all Logic9 planes during Logic9-to-Logic4 projection, while
the owning VHDL process retains ascending and descending 137-bit bounds and
the `std_logic_unsigned` overload selected by its source revision. The same
scheduler preserves time and delta ordering through the existing multiple-root
VHDL/SystemVerilog/SystemC boundary. Optimization and language conversion do
not select a different compatibility overload or reinterpret array direction.

Public VHDL introspection now retains that same identity. Each elaborated
VHDL scope exposes its canonical year, predefined-environment identity,
compatibility profile and selected compiler-package name/revision through the
bounded debugger snapshot and VHPI object metadata. Execution-point activity
inherits the year/profile from the owning process, and VCD output emits stable
scope/unit/source provenance comments. Exact 137-bit values remain mutable
through deposit/force/release without narrowing. Compiler package projections
remain dependencies rather than user hierarchy: neither their logical package
names nor their implementation sources are published as discoverable scopes.
Interpreter and LLVM O0/O2 runs produce the same public provenance for every
older selectable revision.

Batch 165 is authoritative for the governed SystemVerilog-2017 boundary. Its
30 supported clause/integration rows and 21 preserved width paths have zero
active residual rows; five explicitly deferred extensions keep their later
batch or post-v2 owners. The 6-GiB process, 1,000-delta, 64-trace-signal, and
time ceilings govern release evidence only. They are not SystemVerilog
legality or packed-width limits. Exact inventories and their digests are in the
[SystemVerilog release audit](v1-systemverilog-release-audit.md).

## Current boundary index

The detailed sections below and their checked inventories are authoritative. They
replace the former compact table, whose duplicated early-slice limitations could
drift after a later closure batch.

- VHDL-1987/1993/2000/2002/2008 revision behavior, VHDL-2008 digital
  execution, embedded PSL, VITAL, and VHPI are owned by the VHDL sections and
  the linked VHDL/PSL inventories.
- Verilog-1995/2001/2001-noconfig/2005 and
  SystemVerilog-2005/2009/2012/2017 behavior, compatibility switches, SVA,
  coverage, DPI, VPI, and UVM are owned by the corresponding v2 sections and
  revision corpora.
- SDF 2.1/3.0/4.0 parsing and effective Verilog/SystemVerilog/VHDL-VITAL
  timing, VCD/FST observation, and current-only artifact/cache semantics are
  current and linked from their dedicated guides.
- Official Accellera SystemC 3.0.2, TLM, and governed SCV 2.0.1 use the
  current bridge with deterministic randomization, introspection and
  transaction recording; the removed facade and custom kernel are not
  compatibility options.

Batch 162 UVM closure update: the exact unmodified UVM 1.2 and UVM 2020-3.1
package/macro entry points preprocess and analyze through the ordinary
SystemVerilog-2017 frontend under a governed external-source contract. The
executable foundation covers `uvm_object` and `uvm_component` construction,
identity/hierarchy, object utility registries, factory type/instance overrides,
typed resources and `uvm_config_db`, recognized command-line settings,
multiple simulation roots/contexts, and report objects, handler/server routing,
catchers, accounting, MCD/file sinks, and bounded formatting. Exact common,
runtime, and custom phase/domain graphs now execute function/task callbacks,
jumps, synchronization, process cancellation, objections, drains, ready-to-end
quiescence, and deterministic race/deadlock handling. Typed TLM1 ports/exports/
implementations, FIFOs, transport and analysis plus TLM2 sockets, generic
payloads, DMI, blocking/debug/nonblocking transport, activity/debug observers,
DPI/VPI snapshots, portable UVM checkpoints, sequence items/sequencers, every
arbitration mode, locks/responses, driver handshakes, virtual sequences,
agents/monitors/scoreboards, callbacks/transactions, and the register model are
executable. Register support includes value policies, memories, hierarchical
and multiple maps, all endian modes, byte enables, adapters/predictors,
frontdoor and VPI/VHPI backdoor access, standard sequences, callbacks, and
coverage. Object policies, packing/recording, synchronization, command-line,
test-runner, tracing, project core/flow/register environments, and portable
release/source provenance are also executable. The exact aggregate example
agrees through interpreter, LLVM O0/O2, and debug engines with VCD/FST,
cold/warm caches, portable object/design artifacts, relocation, and
deterministic transcripts. All services are simulation-owned and resource-
bounded. The locked supported boundary is executable through an 18-row
conformance inventory and a 21-row two-release closure matrix with zero
unresolved supported gaps; this remains a bounded support claim, not exhaustive
UVM conformance. See [`systemverilog-uvm.md`](systemverilog-uvm.md) for exact
support, [`uvm-tutorial.md`](uvm-tutorial.md) for producer-independent usage,
and [`uvm-closure-audit.md`](uvm-closure-audit.md) for evidence.

UDP status update: Verilog-2005/SystemVerilog combinational and sequential
user-defined primitives now retain ordered scalar terminals, exact level/edge
and state tables, optional initial output, static instance arrays, and
one/two/three-value propagation delays. They resolve as logical-library
candidates distinct from modules and built-in gates, execute through ordinary
four-state SimIR plus the common inertial scheduler, and preserve normalized
table identity through `.fsimobj`, `.fsimdesign`, mapped `.fsimlib`, LLVM
cache, debugger, callbacks, and VCD. UDP terminals are scalar and positional;
specify timing is implemented by the common module-path and timing-check model
described below. SDF parsing, normalization, resolution, portable persistence
and governed Verilog/SystemVerilog/VHDL/VITAL mixed timing application are
implemented by Batches 168-170.
Table and instance-array geometry use 256 MiB owning-storage budgets derived
from materialized records rather than IEEE language-count ceilings.

Specify timing status update: module-owned specify HIR retains declaration-
ordered scalar and mintypmax `specparam` values, `PATHPULSE` limits, parallel
and full paths, `if`/`ifnone`, source edges, polarity and destination-data
transforms, and all one/two/three/six/twelve transition-delay forms. The common
scheduler executes inertial path routing plus onevent/ondetect and cancelled-
pulse publication. All twelve Verilog timing checks retain event conditions,
signed compound windows, delayed reference/data signals, optional static
flags, notifier updates, and persistent per-instance history. The same
normalized state survives `.fsimobj`, `.fsimdesign`, mapped `.fsimlib`, native
cache, interpreter/LLVM O0/O2, debugger, callbacks, and VCD paths. Clean-room
SDF 2.1/3.0/4.0 parsing resolves against these stable paths and checks,
persists the immutable mapping and applies it through the shared runtime
timing services. See [Standard Delay Format support](sdf.md) for the programmatic and
portable-format boundary.

Batch 186 Change 16 tightens the exact SystemVerilog-2023 specify boundary.
Simple-path polarity is accepted only before `=>` or `*>`; parallel paths own
exactly one source and destination; and edge-sensitive paths require grouped
destination data while remaining unavailable to `ifnone`. Timing-event
descriptors resolve only module ports, and notifiers must be scalar variables
rather than nets. The exact 2023 mixed-language witness preserves these paths,
checks, reports, notifier transitions, VCD observations, runtime-state replay,
mapped-library relocation, and interpreter/LLVM O0/O2 cold/warm/edit cache
equivalence.

Batch 186 Change 17 tightens SystemVerilog-2023 SDF backannotation at the
elaboration boundary. An `IOPATH` now links only when its instance, packed
selection, source edge, destination, and unconditional, conditional, or
`CONDELSE` disposition identify one retained specify path. Timing checks use
the exact instance prefix, reference/data roles, selections, and transition
qualifiers. Endpoint order is no longer trusted when an SDF edge wrapper
reorders serialized atoms; roles are rebound from the unique elaborated
owner. Multiple exact owners produce `FSIM-SDF-ENDPOINT-006` and reject the
entire mapping transaction. The exact-2023 application witness retains the
shared interpreter/LLVM drive and timing behavior.

Batch 186 Change 18 closes the revised configuration and protected-envelope
boundary. Nested `use ... : config` selections retain their controlling
configuration at the selected instance, compose through logical-library
boundaries, and diagnose an unavailable referenced configuration at the exact
instance. Protected-envelope payload bytes are opaque: lexer fallout and
payload text cannot escape through tokens or diagnostics, visible source on
either side remains available, and a missing `end_protected` produces a stable
opening-site diagnostic. The preprocessor cache identity rejects stale
pre-opaque results. Independently authored exact-2023 tests cover nested
interpreter/LLVM O0/O2 selection and malformed encrypted envelopes without
requiring a decryption provider.

Batch 186 Change 19 freezes cross-engine behavior for the entire revised
verification, hierarchy, and timing surface. The serial SystemVerilog closure
matrix now runs 26 witnesses covering frontend and elaboration, assertions and
checkers, constrained randomization, functional coverage, files and utilities,
directives, programs, hierarchy/configuration, interfaces/packages/generate,
gates/UDPs, specify timing, exact SDF, interpreter/LLVM, artifacts, VPI, UVM,
and shared runtime behavior. Ordinary full CTest runs use fixture ownership so
the same witnesses execute once rather than recursively; direct closure runs
retain per-witness logs and a 1,200-second stage timeout.

Batch 187 Change 11 makes the compiler-owned SystemVerilog `std` package an
explicit source-profile dependency. SystemVerilog-2005/2009/2012/2017 expose
the established `mailbox`, `process`, `semaphore`, and `randomize`
declarations; SystemVerilog-2023 additionally exposes parameterized
`weak_reference` and records the revised `process` class contract. Qualified
and implicit package spellings share the same declarations, while unknown or
profile-ineligible members and any source declaration of `package std` are
rejected. Each parsed unit records the exact package revision and declaration
identity; both identities survive portable libraries and participate in
whole-design and specialization-cache keys.

Batch 187 Change 13 makes the SystemVerilog-2023 annex policy explicit at the
source boundary. The 2017 and 2023 keyword selectors have distinct identities
but intentionally reserve the same words; a legacy `keyword-profile` region
changes only identifier reservation and cannot restore removed syntax. The
clocking-event argument to `$sampled`, the `ended` sequence endpoint, general
`always` procedures in checkers, and operator-overload bind declarations are
rejected with one stable diagnostic. `defparam` and procedural
`assign/deassign` remain accepted as required, with source-located warnings
that recommend the ordinary replacement forms. The legacy TF/ACC, old data-
read, linked-list, packed-array compatibility, and renamed VPI entry points are
classified as compatibility surfaces rather than current source-language
features; their separately versioned ABI support does not widen the 2023
grammar.

Batch 187 Change 14 keeps legacy IEEE TF/ACC available in the exact
SystemVerilog-2023 profile without treating those APIs as current source
grammar. A direct-v3 native plug-in registration resolves and executes through
the TF scheduler coordinator under the 2023 profile. During the same TF call,
the ACC view, standardized DPI context, and VPI object registry share one
simulation-owned module identity, scope, caller location, time, values, and
generation lifetime. Leaving either foreign context removes its borrowed
state, and the retained VHDL profiles still reject the TF namespace.

Batch 187 Change 15 closes the coverage composition boundary for supported
SystemVerilog-2023 additions. A 2023-only tolerance expression owns the same
stable statement point and per-instance score across the interpreter, Debug,
and LLVM O0-O3 paths; declarations create no synthetic code points. Exact-2023
real coverpoints and tolerance bins retain distinct declaration, instance, and
bin identities and score both bins after matching samples. Checker assertions
publish their elaborated instance path and semantic source-span identity with
every counter and event, and preserve those identities and pass/fail totals
through interpreter and cold/warm LLVM execution. These are separate code,
assertion, and functional-coverage namespaces rather than a synthetic combined
score.

Batch 187 Change 16 closes foreign-callback scheduler composition. DPI exports
and immediate VPI lifecycle notifications now have direct evidence in every
governed scheduler region: active, inactive, update, observed, reactive,
re-inactive, re-update, and postponed. Nested DPI callbacks retain the current
region, install their own hierarchy scope, restore the caller scope, and stop
cleanly at the 64-frame foreign-context ceiling. A VPI notification cannot
recursively redispatch the same callback kind while it is active; the nested
request returns `ReentrantDispatch`, while different callback kinds and later
notifications remain available. Callback time, user data, simulation identity,
registration order, and one-shot status remain deterministic.

Batch 187 Change 17 proves that the complete exact-2023 conformance design is
durable after its original source and object are unavailable. The object and
design retain the 2023 profile through relocation; interpreter, cold/warm LLVM
O2, and Debug execution produce the same value and stable specialization keys.
Each engine also produces byte-identical versioned checkpoint state. Debug can
observe the completed SystemVerilog signal directly, and a compiled artifact-
only CLI run emits a filtered VCD containing the exact value plus the
`systemverilog-2023` provenance comment. Native-cache misses/stores on the cold
run and exact hits on the warm and relocated runs remain independently checked.

Batch 187 Change 18 gives the independent C11 and C++20 VPI reference
applications a dedicated cross-platform test identity. Both applications use
only the installed v3 ABI, exercise every typed host service, and retain the
same operation/text/ordering contract through interpreter, LLVM O0, and LLVM
O2 host identities. Relocated images behave identically; startup failures,
malformed results, stale post-unload calls, and double shutdown are contained
without partial publication. The same executable, shared-library targets, and
CTest selection are owned by Linux and Windows configurations; the authorized
hosted Windows execution remains part of the v3.0 release qualification.

Batch 187 Change 19 closes the independently worded SystemVerilog-2023 delta
inventory: all 56 rows are preserved and none remain active. The governed
closure matrix re-executes the semantic, frontend, elaboration, library,
runtime, LLVM, VPI, artifact, class, assertion, random, coverage, hierarchy,
interface, timing, SDF, typed-boundary, UVM, and mixed-language witnesses. This
closure records supported behavior and known profile boundaries; it does not
import text from privately supplied standards.

Batch 187 Change 20 completes clean Clang Release and Debug qualification of
the full SystemVerilog-2023 surface. Both configurations pass all 408 tests
after reconciling exact repository audit evidence and recognizing the
standardized VPI exports in the combined legacy-plugin link surface. The
closed 56-row inventory, independently authored foreign applications, artifact
round trips, and interpreter/LLVM/Debug equivalence now form the frozen v3.0
SystemVerilog-2023 implementation baseline.

Verilog-2005 strength execution covers explicit zero/one drive pairs, pull and
supply sources, implicit `tri0`/`tri1` pulls, strength-qualified gates and UDP
outputs, MOS/resistive-MOS devices, passive `tran`/`rtran` and conditional
transmission networks, and `trireg` charge retention/decay. Resolution is
four-state and per bit; connected-net traversal is cycle safe and vector
controls select conductance per lane. Strength, topology, charge, and decay
metadata survive portable/object/design/library artifacts and interpreter/LLVM
O0/O2 cold/warm/edit cache paths.

Batch 186 Change 15 closes the SystemVerilog-2023 gate, switch, and UDP
revision slice. `buf` and `not` now drive every declared output terminal;
n-input logic gates accept the one-input boundary; and named switch arrays
materialize one independently indexed primitive per declared range element,
with scalar broadcast and packed-direction mapping. Programs reject built-in
and user-defined primitive instances. UDP execution units retain the exact
Verilog/SystemVerilog revision and compatibility profile, while restored
cross-language metadata is rejected before elaboration. Independently authored
2023 evidence agrees across interpreter and LLVM O0/O2 cold/warm execution and
portable object inspection.

Batch 163 Change 2 closes the IEEE 1076-2008 lexical and design-unit
surface. Basic identifiers canonicalize case while rejecting leading,
adjacent, and trailing underscores; extended identifiers retain case and
decode doubled backslashes. Character and doubled-quote string literals, all
simple/compound/matching/box/external-name delimiters, line comments, and
nested delimited comments are retained with line-oriented recovery. Bit-string
literals accept B/O/X/D, UB/UO/UX, and SB/SO/SX spellings, zero or positive
host-addressable widths, underscores between value characters, nine-state
replication, null values, arbitrary-precision decimal conversion, and only
lossless unsigned or signed adjustment. Unsized values preserve their complete
source-determined expansion; sized values retain exactly the requested suffix
while checking every discarded character, so literal legality is independent
of host-word width. Comment nesting above 64 produces one cataloged resource
diagnostic. Library, use, and context clauses require their exact selected-name
shape; trailing clauses cannot disappear at end of file. Primary-unit and
architecture/package-body secondary identities are library-scoped,
deterministically ordered, and diagnosed independently of the legacy generic
duplicate-unit error. Source compilation retains the selected VHDL standard
in library metadata; unsupported revisions are diagnosed instead of silently
reinterpreted.

Batch 163 Change 3 declaration work is complete. An incomplete type may
precede an access type that designates it and is replaced by its full declaration
in the same declarative region; duplicate and never-completed markers fail
exactly. Record declarations admit integer members and recursively named access/
composite members without pretending every record is already a flat packed
value. User-defined attribute declarations/specifications and group templates/
instances are retained as typed, source-spanned, source-ordered frontend
metadata with canonical target/class/value and template/entry ownership.
Deferred package constants may use arbitrary constrained subtypes, require a
structurally conforming full declaration in the package body, and merge that
initializer into the effective declaration. Attributes and groups propagate
through function, procedure, process, block, and generate declarative regions
and publish explicit semantic-HIR profiles. Portable artifacts retain deferred/
completion provenance at owning-unit schema 15, with exact diagnostics for
missing, mismatched, and illegal completions.

Batch 163 Change 5 sequential closure is complete. Sequential VHDL-2008
signal assignments accept effective-value force and release in default or
explicit `in` mode for whole packed signals, static slices, and supported
indices. Force overrides intervening ordinary driver updates until release and
then reveals the current driven value; interpreter and compiled O0/O2 execution
agree. Driving-value `out` mode targets only the current process driver with a
per-driver force mask before resolution, so other drivers continue to
participate; interpreter and native cold/warm compiled execution agree on the
resolved `0` to `X` to `0` transition across force, competing drive, and
release.

Batch 163 Change 6 concurrent/process closure is complete. Sensitized and
all-sensitive processes retain the existing direct/transitive wait legality;
ordinary and postponed processes, concurrent assertions, and concurrent
procedure calls now carry distinct phase ownership through frontend, semantic
HIR, SimIR, interpreter, and compiled execution. Postponed work observes the
settled value after active/update publication. Boolean-guarded blocks retain
one stable driver owner per guarded simple, conditional, or selected assignment.
Disconnection specifications in architecture, block, and generate declarative
regions select explicit signals, all matching signals, or matching `others`
not explicitly named elsewhere; their type mark and independent delay remain
owned and diagnosed. A false guard schedules resolution-neutral disconnection
after that specification delay, reactivation cancels the pending transaction,
and a later false transition restarts it. Multiple drivers resolve before and
after disconnection, interpreter destruction drops pending work without
cross-instance leakage, and a configured delta-cycle ceiling bounds a
nonconverging concurrent assignment. Guarded disconnection remains restricted
to the supported nine-state resolved target family; arbitrary user-defined
resolution-function invocation is outside this bounded execution slice.
This status supersedes the compact table's older statement that disconnection
specifications themselves were unimplemented.

Batch 163 Change 8 access/file/protected status is complete. Each VHDL access
type uses a process-owned associative live-object heap and a separate
append-only issued-identity ledger. Allocation returns a nonzero 32-bit handle
that is never reused during the simulation; deallocation removes the live
designated value and nulls the owning variable, and deallocating null is a
no-op. Null, stale, or foreign-owner dereference and assignment reject before
accessing storage. Live-object and lifetime counts are bounded by explicit
representation-derived container ceilings rather than an arbitrary language
width limit.

VHDL direct and TextIO file operations share the workspace file-service SimIR file
service. Read/write/append modes, lookahead `endfile`, direct integer and line
read/write, status opens, close, file-formal aliasing, and early-return or
simulation finalization agree across interpreter and compiled engines. File
handles are process-owned, never reused after close, and have a documented
4,096-open lifetime ceiling; null, unknown, stale, closed, cross-owner, and
wrong-mode use rejects deterministically.

Shared variables remain restricted to protected types. A protected method is a
wait-free source-ordered scheduler segment, so two processes cannot interleave
private-member updates. Active recursion/reentry, nested protected procedure
calls, and waits reject explicitly instead of blocking. An ordinary pure VHDL
function cannot call an impure protected function. Protected private members
accept every positive width representable in the container metadata; focused
execution covers a 137-bit member, deterministic two-process updates, and fresh
simulation defaults. Protected methods still use the bounded scalar callable
profile documented below; supporting suspending or recursively reentrant
protected execution would require a different scheduler contract and remains
outside this profile.

Batch 163 Change 9 establishes the embedded PSL source and ownership boundary.
In VHDL-2008 mode, case-insensitive `-- psl` comments retain an explicit lexical
marker while ordinary comments remain trivia. Native or comment-embedded
`vunit`, `vprop`, and `vmode` library units preserve their VHDL target, source
context, and unit kind. Entity, architecture, package, and verification-unit
declarative regions own default-clock, Boolean, sequence, property, and endpoint
declarations with ordered formal profiles and body tokens; entity/architecture
statement regions and verification units own labeled `assert`, `assume`,
`restrict`, and `cover` directives. The project analyzer publishes those records
in the owning VHDL semantic HIR without reparsing source text. Duplicate clocks,
declarations, formals, or labels; malformed bodies/targets/delimiters; illegal
placement; and unsupported verification-unit items receive the cataloged
`FSIM-VHDL-PSL-001` through `009` diagnostics. Temporal typing, clock inference,
execution, outcomes, and coverage remain Changes 10 through 12 rather than being
implied by this parse-level support.

Batch 163 Change 10 completes PSL temporal analysis. Visible scalar VHDL
Boolean/bit/logic objects are sampled through the owning or targeted entity and
architecture. Local, inherited, referenced, and explicit clocks are retained
with canonical edge identity; equivalent `rising_edge(clk)` and
`clk'event and clk = '1'` spellings agree, incompatible clocks reject, unknown
clock values produce no edge, and sampled unknowns use an explicit false policy.
Boolean, sequence, property, endpoint, and static-integer-formal classes are
distinct. Sequence concatenation/fusion and consecutive/nonconsecutive/goto
repetition, overlapped/nonoverlapped suffix implication, next/prev/eventually/
always, until/before/within, endpoints, and static ranges retain typed semantic
HIR. Literal bounds normalize numerically; typed integer formals retain symbolic
identity and any static default for later specialization. `FSIM-VHDL-PSL-010`
through `019` cover missing/invalid clocks, invalid sampled objects, temporal
type errors, nonstatic/malformed ranges, cross-clock references, endpoint and
name failures, malformed overrides, and reference cycles.

Batch 163 Change 11 executes that temporal HIR at the stable post-update sampling
boundary. Boolean default clocks and canonical rising/falling forms share clocked
history; unknown clock values create no edge. Source-ordered overlapping attempts
execute concatenation/fusion, consecutive/nonconsecutive/goto repetition,
declaration actual/default specialization, `within`, suffix implication,
`next`/`next_a`/`next_e`, `prev`, bounded or unbounded `eventually`, `always`,
`until`, `before`, strong/weak completion, and synchronous/asynchronous aborts.
The `[=]` form admits its trailing non-match span while `[->]` ends on the selected
occurrence. Interpreter, debug, LLVM O0/O2, and cold/warm cache paths retain exact
attempt identity and pass/failure/vacuous/aborted outcomes. Monitor, shared-
history, active/lifetime-attempt, evaluation, inner temporal-step, nesting, and
conservatively accounted 512-MiB owned-storage ceilings prevent unbounded runtime
growth.

Batch 163 Change 12 publishes every assert, assume, restrict, and cover attempt
with its directive kind, unit/instance identity, semantic source-span identity,
source-order slot, clock/sample/time/delta coordinates, and pass/failure/vacuous/
aborted outcome. Public trace and per-directive coverage views remain stable
across interpreter, debug, LLVM O0/O2, and cold/warm cache. Dedicated PSL and
common assertion callbacks run in deterministic completion order and contain
observer exceptions after coverage commit. Assert/assume failures use error
report routing, restrict failures use warning routing, and cover failures remain
coverage-only. The bounded attempt trace is retained directly rather than copied
into a second unbounded event history.

Batch 163 Change 13 integrates this execution with the existing IEEE and VITAL
profiles. Resolved `std_logic` clocks/predicates sample through the common packed
runtime value, while arbitrary-width `numeric_std`/fixed vectors, file objects,
protected objects, and physical values keep their normal VHDL semantics and are
not implicitly coerced into PSL Booleans. Signals produced by existing
`VitalPathDelay` calls are visible at the same stable sampling boundary. Portable
schema-27 library units preserve parsed PSL clocks, declarations, formals,
defaults, properties, directives, tokens, and source spans without source
reparse. SDF parsing/resolution/persistence and VHDL/VITAL mixed timing
application are complete through Batch 170.

Batch 163 Change 14 makes PSL execution occurrence-aware across multiple and
mixed-language roots. Explicit `entity(architecture)` targets retain the named
architecture in `DesignIR`; configured root order controls deterministic monitor
and callback order; and clock/sample lookup is qualified by the exact VHDL
occurrence path. Duplicate VHDL roots and adjacent SystemVerilog or SystemC
roots may therefore reuse local signal names without ambiguity. A governed
SV-to-VHDL-to-SystemC graph proves converted port values, resolved SystemC
updates, and PSL sampling at the common stable-delta boundary across interpreter,
debug, LLVM O0/O2, cold/warm cache, and source edits. Simultaneous root clocks
share one immutable retained value snapshot, keeping history storage linear
under the existing explicit resource ceilings.

Batch 163 Change 15 exposes the resulting VHDL state through a bounded public
snapshot, generation-checked simulation-owned VHPI handles, and the debugger's
`vhdl summary|scopes|objects|processes|psl|all` views. Ordered occurrence scopes,
file/access/protected/physical declarations, aliases and external-name-derived
signals, live values, driver counts, active/postponed processes, source spans,
PSL attempts, named outcomes, and coverage counters remain stable across
interpreter, debug, LLVM O0/O2, and cold/warm cache. Existing VCD signal tracing
uses the same occurrence paths. Snapshot record/payload/text ceilings reject
transactionally, and foreign, released, or generation-stale VHPI handles cannot
be reused across simulations.

Batch 163 Change 16 makes that state durable. A versioned `FSIMVHIR` design
payload preserves the complete owning VHDL declaration/type/expression/process
HIR plus analyzed PSL clocks, declarations, operators, directives, and source
identity. The loader admits it only after schema, checksum, trailing-byte,
enum, unique-ID, semantic-ID-range, DesignIR, and runtime-projection checks all
succeed. Owning-unit schema 27 carries the frontend form through `.fsimobj` and
relocated `.fsimlib`; relocated `.fsimdesign` restores the semantic HIR without
the producer source. The IEEE standard-library identity advances to
`ieee-1076-2019-16a01232-vhdl-psl-wide-v2` and participates in whole-design and
per-specialization native keys. Direct, mapped-library, and design-artifact
execution reproduce the same PSL attempts, coverage, debugger snapshot, and
VCD across interpreter and LLVM O2 cold/warm runs. Portable VHPI checkpoint
restore verifies the artifact/cache identity and remaps stable object names to
fresh generation-qualified handles rather than serializing host addresses.

Batch 184 Change 15 extends the internal VHPI information model for
VHDL-2019 without renumbering the retained object identities. Capability
discovery reports the exact supported object, relationship, property, index,
and package-provenance bounds. Checked typed properties expose names, parent,
kind, source coordinates, hierarchy counts, and standard/package provenance;
the parent relationship has deterministic zero-or-one snapshot semantics.
Elaborated view ports retain a distinct port object with recursively published
view-element children, including entity interfaces selected through an
architecture.

Batch 184 Change 16 advances the append-only VHPI host to ABI v3 while
retaining the complete v1/v2 prefixes. The v3 table provides directly checked
capability, scalar value, and tool-execution callbacks and extends the generic
service range with property, tool, and capability families. C-compatible
records carry explicit sizes, fixed-width values, bounded text, and reserved
fields; the loader rejects every truncated table or missing callback before
opening an image. Tool actions also publish a deterministic object-free VHPI
callback with copied action data.

Batch 184 Change 17 integrates VHDL-2019 sequential blocks with the v3 code
and PSL coverage model. Statement discovery includes executable statements in
recursively nested block-local functions and procedures as well as the block
body, with lexical ordering and bounded traversal. Their point identities use
the same canonical source identity as retained VHDL profiles and therefore
survive checkout relocation. PSL database bins resolve transient semantic
source numbers through authenticated source bindings before identity hashing;
renumbering a semantic span cannot change a bin, while changing the bound
source identity must. Standardized PSL API coverage records agree across the
interpreter, Debug engine, LLVM O0, and LLVM O2 cold/warm paths.

Batch 184 Change 18 qualifies the VHDL-2019 execution surface in both direct
mixed projects and standalone artifacts. The direct matrix places a
VHDL-2019 component between a SystemVerilog top and native SystemC leaf and
compares 137-bit nine-state values, PSL observations, debugger output, VCD,
provenance, and cache identities across interpreter, Debug, LLVM O0/O2, cold
and warm cache states, and reordered roots. The artifact matrix elaborates its
mixed design from a VHDL-2019 object, retains the 2019 standard-library
environment in the design artifact, and reproduces execution and portable
checkpoint results after producer removal and artifact relocation.

Batch 184 Change 19 closes all 37 independently worded VHDL-2019 inventory
rows. The complete profile-selection, language, runtime/API, coverage, VHPI,
artifact, mixed-language, and deliberate-boundary guidance is published in
[`vhdl-2019.md`](vhdl-2019.md). VHDL-AMS, PSL beyond the governed digital
surface, and vendor-only extensions remain separate from that claim.

Batch 163 Changes 17-18 close and govern that boundary. The clause inventory
contains 29 supported VHDL-2008/embedded-PSL rows, zero unresolved active rows,
and four exact deferrals, with 87 positive/negative/execution witnesses. The
44-row release matrix requires 17 direct/interpreter/LLVM/cache/debug/trace/
artifact/relocation/replay/root/mixed stages and consolidates malformed, race,
cancellation, nonconvergence, resource, platform, installed-public, provenance,
and reviewed-complexity evidence. The runner has a 6 GiB process address-space
ceiling and completed at 195,272 KiB peak RSS. See the public
[`vhdl-psl.md`](vhdl-psl.md) support boundary,
[`vhdl-psl-tutorial.md`](vhdl-psl-tutorial.md) usage flow, and
[`vhdl-psl-closure-audit.md`](vhdl-psl-closure-audit.md) exact evidence.

Batch 118 type status update: VHDL-2008 access declarations resolve one
concrete bounded designated subtype and use opaque 32-bit nullable handles,
process-owned allocation storage, checked dereferences, and same-nominal
equality/copy/callable transfer. Protected declarations and bodies require
exact public-profile conformance; architecture shared objects construct source-
ordered private members. Bounded physical types use a
signed 32-bit primary-unit representation with positive declaration-ordered
secondary scales, static literal folding, checked arithmetic/comparison,
explicit conversion, range and overflow failures, and same-nominal legality.
The three families retain hierarchy, debugger, specialization, and cache
metadata and agree across interpreter and LLVM O0/O2. Access-to-protected or
nine-state designated objects, suspending or recursively reentrant protected
methods, broader protected method profiles, and physical values outside signed
32-bit ticks remain outside this bounded slice. The Change 8 status above
supersedes this historical paragraph's former deallocation/lifetime limits.

Batch 116 layout status update: VHDL array declarations retain
every ordered `integer`/`natural`/`positive` index subtype and constraint,
including mixed constrained/unconstrained dimensions, plus the complete direct
or named composite element type. Named subtype indications preserve all
multidimensional constraints on objects and ports. Nested aggregates,
multi-index names, subarray-slice operands, and array-typed function/procedure
boundaries remain source-spanned in typed HIR. Elaboration now folds every
dimension into an exact source-direction range, preserves null dimensions,
retains the complete nominal element subtype, and computes rightmost-fastest
packed-bit strides plus a deterministic total width for scalar, vector,
record, and nested concrete array elements. Rank mismatches receive
`FSIM-ELAB-VHARRAY-008`; noninteger index subtypes remain outside the retained
subset. Aggregate, selection, and general execution claims remain limited to
the completed one-dimensional scalar-element path until the later Batch 116
tasks close them.

Batch 116 aggregate status update: contextual aggregates now recurse across
concrete multidimensional subarrays, nested named arrays, and nominal record
elements. Each source dimension accepts positional, locally static discrete or
directed-range, choice-list, and final `others` associations with exact
direction-aware coverage and overlap checks. The same lowering path is used in
concurrent assignments, conditional alternatives, and process-local
initializers, with interpreter and LLVM O0/O2 parity. General multidimensional
selection and target syntax remains deferred to the next Batch 116 task.

Batch 114 generated-type status update: the VHDL unit row's earlier
generate-local subtype and generated-type exclusions are superseded. Selected
`if`/`else`, iterative, and labeled `case` alternatives retain bounded array,
enumeration, record, and subtype declarations before `begin`. Physical-source
ordering rejects forward type visibility; selected constraints fold prior local
constants and the concrete loop index. Realized declarations and their object
types retain exact source provenance plus branch- or iteration-qualified
nominal identity. Generated declarative parts also retain bounded VHDL function
and procedure declarations/bodies, local overloads, and value-generic
subprogram templates plus `is new` instances. Calls execute under scoped
identity with declaration-order visibility, exact generic bindings, and
cold/warm/edit cache provenance. Generated local-package instances are
materialized after branch selection, including iteration-dependent maps,
selected constants/types/callables, nested scopes, and exact package/cache
identity. Generated declarations also retain explicit typed signal aliases;
variable, file, attribute, use, group, and disconnect items remain targeted
unsupported forms. Architecture, process, ordinary-subprogram, and instantiated
generic-subprogram regions now retain bounded constants, types/subtypes,
signals or variables, explicit typed object aliases, local generic-package
instances, and nested non-suspending callables. Local constants and types use
declaration-order specialization, generic-template locals defer until their own
actuals bind, and nested callable capture is bounded to locally static outer
constants plus qualified local packages. Runtime outer-variable capture,
implicit-subtype aliases, file objects, attributes, use clauses, and groups
remain outside this local-region slice and receive deterministic diagnostics.
Selection-generate elaboration now also resolves locally static integer and
retained enumeration selectors across identifier and character literals,
static constants, grouped choices, ascending/descending and null ranges, and
`others`. Alternative labels remain canonical hierarchy segments, and
overlapping intervals, duplicate defaults, unknown literals, and nominally
mismatched enumeration choices receive deterministic generate diagnostics.

Batch 107 SystemVerilog unit-status update: the Verilog/SV unit row's earlier
interface and package-export exclusions are superseded. Bounded parameterized
interfaces now retain packed members, processes, continuous assignments,
functions, tasks, and one-dimensional static instance arrays. Explicit
interface/modport ports accept whole-interface or statically indexed actuals
through named, positional, nested, and generated hierarchy. Modports retain
checked input/output/inout/ref members plus function/task import/export
entries; input views are read-only, writable views use path-aware driver
ownership, and imported callables execute through specialized dotted views.
Package `export` supports selective, `package::*`, and `*::*` re-export of
explicitly imported constants, packed types, functions, and tasks with
transitive visibility, collision checks, cycle rejection, and source/cache
provenance. Dynamic interface arrays and general interface-type expressions
remain outside this bounded slice. Batch 153 supersedes the earlier exclusions
for clocking-block modport entries, bounded static interface arrays, interface
classes, and virtual interfaces.

Batch 108 preprocessing/generate status update: the Verilog/SV unit row's
earlier exclusions for genvar-dependent typed constants and generated type
declarations are superseded. Full directive-argument include expansion,
`` `undefineall``, checked macro redefinition, include-local conditional
frames, deterministic unlabeled `genblkN` names, and declaration-ordered
generated localparams now specialize packed ranges, local typedefs, objects,
function/task profiles, delays, instance overrides, and connections. Exact
physical/logical source ancestry and include snapshots participate in
preprocessor-v7 and native-schema-60 identity. Implementation-defined pragma
payload semantics, dynamic generate selection, and aggregate or
multidimensional generated types remain outside this bounded slice.

Batch 186 Change 9 adds the SystemVerilog-2023 conditional-compilation
expression form. Macro-definedness operands use ordinary logical precedence;
logical implication and equivalence bind right-to-left. The form is rejected
under every earlier profile. The `begin_keywords` selector accepts
`"1800-2023"` only when the selected source revision is 2023, nested keyword
regions restore their prior set, and preprocessing state crosses ordered roots
only for an explicit source-set compilation unit. Preprocessor-v7 prevents
reuse of caches produced with the earlier directive evaluator.

Batch 186 Change 10 makes module hierarchy selection revision-correct.
SystemVerilog modules with a parameter-port list retain directly declared body
parameters as local parameters, including an empty parameter-port list;
Verilog retains the older nonempty-list rule. Pre-2023 type-wide binds preserve
name-based application across configured logical-library instances and apply
ordinary configuration rules to their generated instances. Under the 2023
profile, the controlling configuration selects both the bind target scope and
the bound module instance through cell and default-library mappings, while a
target-instance mapping for the generated bound instance is ignored.
Independently authored application tests cover interpreter and LLVM O0/O2
cold/warm execution, exact specialization libraries, hierarchy results, and
137-bit values.

Batch 186 Change 11 retains anonymous-program tasks, functions, and ordinary
classes in established SystemVerilog profiles and adds anonymous-program
interface classes only in the 2023 profile. A named 2023 program may place
`$info`, `$warning`, `$error`, or `$fatal` directly or in generate constructs.
After generate selection, fsim evaluates each selected item once during
hierarchy elaboration using the bounded constant formatter. Notes and warnings
remain ordered build messages; errors and fatal reports reject the design; no
runtime process or repeated reactive execution remains. Existing program
reactive scheduling is unchanged.

Batch 109 aggregate/multidimensional status update: the Verilog/SV unit and
expression rows' earlier exclusions for nested aggregates, nominal legality,
and all multidimensional unpacked arrays are superseded. Named packed structs,
unions, and enums retain recursive members, enum literals, declaration order,
layout, state domain, source provenance, and nominal identity through aliases
and type parameters. Bounded unpacked structs accept scalar, enum, and nested
packed or unpacked-struct members. Recursive positional, member/integral-keyed,
and default patterns initialize aggregates and ranked arrays atomically;
packed-union patterns select exactly one member. Visible named or bounded
builtin casts preserve the target type, and distinct nominal aggregate
assignments or equality comparisons require a matching explicit cast where
supported.

Static unpacked arrays retain any declaration-ordered count of locally constant
dimensions and
materialize within a 256 MiB per-container owning-storage budget. Full-rank
constant or runtime signed-32 indices
use direction-aware row-major flattening with per-dimension checks. Dimension,
bound, size, increment, and bit queries, whole-value copies, generated
declarations, same-language exact-rank ports, automatic function/task
boundaries, debugger reads, callbacks, VCD, interpreter, and LLVM O0/O2 are
covered. Native schema 61 and container semantic revision 25 preserve ordered
dimensions and nominal identities. Packed structs, equal-width ordinary
packed unions, unequal-payload tagged unions, recursive aggregate members and
arbitrary-width packed values retain exact layouts. Multidimensional subarray
slices, cross-language aggregate/container boundaries, and general aggregate
streaming remain unsupported.

SystemVerilog expression-sizing status update: packed values retain
source-spanned resolved width, signedness, self- versus context-determined
sizing, and two-/four-state domain metadata without a language-level 64-bit
cap. Sized,
unsized, unbased-unsized, unary, arithmetic, bitwise, comparison, shift,
power, conditional, concatenation, and replication values apply the supported
SystemVerilog extension/truncation rules at assignments, arguments, returns,
conditions, and read selections. Runtime `&&`, `||`, and `?:` use explicit
branch-directed evaluation: definite controlling values skip unneeded
time-free function calls, while an X/Z conditional evaluates both alternatives
once and performs the required bit merge. Bounded functions may therefore
write nonlocal variables for observable time-free side effects; input-formal,
nonblocking, and timed writes remain rejected. Constant conditionals likewise
evaluate only the selected alternative while retaining the common alternative
profile, so an unselected invalid operation cannot perturb the result.

Runtime-base packed `base +: width` and `base -: width` reads now support a
positive locally constant width, exact ascending/descending declared-range
mapping, per-bit X filling for partial four-state out-of-range selections,
zero filling for two-state values, and all-X/zero results for an unknown base.
Dynamic procedural part-select targets share the same captured selection for
blocking, delayed, event-controlled, and nonblocking updates. Fixed-width
packed integral streaming concatenation supports `{<<{...}}`,
`{>>{...}}`, positive constant slice sizes, nested ordinary concatenations,
constant folding, exact final partial chunks, and arbitrary packed result
widths. Dynamic stream sizes and aggregate/container streams remain deferred
to their container closure. This update supersedes the compact
table's older statements that all dynamic part-selects, streaming
concatenations, vector conditional truth, observable expression side effects,
and supported scalar context sizing were pending.

SystemVerilog procedural-lvalue status update: whole signals and locals,
packed members, static bit/part selections, chained static packed selections,
runtime bit selections, and runtime-base indexed part selections now share one
checked target capture. Compound assignments accept the supported delay and
event controls; expression-form and standalone prefix/postfix `++`/`--`
preserve new/old result ordering. Runtime-base writes update only representable
bits, perform no write for unknown or wholly out-of-range bases, and preserve
their captured target through delay, event, and NBA scheduling. Procedural
force/release supports whole packed signals, packed members, and static
bit/part selections with per-bit masks while underlying drivers continue.
Force/release of automatic locals or runtime-selected targets, a further
selection after a runtime target, and non-integral container targets remain
unsupported. Packed lvalues preserve every word within the explicit SimIR
offset/width representation. This update supersedes
the compact table and expression-sizing note where they defer dynamic
procedural part targets, chained packed targets, timed compound assignments,
expression updates, or all procedural force.

SystemVerilog constant-expression status update: supported integral parameter
expressions use an arbitrary-width typed semantic value rather than host-C++
promotion rules. It retains every packed word, signedness, X/Z masks, unsized status, and
source span for sized, unsized decimal, unsized based, and unbased unsized
literals. The bounded operator set covers unary/reduction operators,
arithmetic, bitwise/logical operators, equality and case equality, relations,
shifts, power, conditional expressions, concatenation, replication,
`$signed`, `$unsigned`, `$isunknown`, `$clog2`, and nominal-aware `$typename`.
Defaults, localparams,
named/positional overrides, non-iterative generated constants, packed ranges,
and conditional/case generate choices share this evaluator. Four-state
values remain legal in four-state parameter types and are rejected when a
two-state conversion would lose information. The canonical `svconst-v1`
identity prevents equal display strings with different widths or signedness
from sharing native objects. Checked integer-only consumers diagnose values
outside their explicit host representation; the constant evaluator itself is
limited only by the governed work and storage policy.

SystemVerilog time-format status update: `$timeformat` installs one mutable
simulation-global units, decimal precision, suffix, and minimum-field-width
profile. Terminal, file, monitor, and mutable-string `%t` conversions use the
same exact integer scaler, including project resolutions whose magnitude is
not a power of ten. A bare `%t` uses the profile width; `%0t` suppresses that
padding, and an explicit field width replaces it. Precision and suffix growth
are bounded by the common output-string storage policy rather than by an HDL
time or bit-width restriction.

`$printtimescale` uses the elaborated DesignIR occurrence and retained
SystemVerilog compilation context to report the current or explicitly selected
instance's exact time unit and precision. Relative and `$root` hierarchy names
resolve against stable instance paths, and interpreter plus compiled execution
share the same application service rather than embedding hierarchy pointers in
SimIR.

Interactive scope status update: `$scope(hierarchical_name)`, `$showscopes
[(n)]` and `$showvars [(list)]` (IEEE 1800-2023 D.11-D.13, 1364-2005
C.10-C.12) run on the interpreter and the compiled kernel through the same
application service as `$printtimescale`. `$scope` sets the one interactive
scope of the simulation, the setting `vpi_control(vpiSetInteractiveScope)`,
`acc_set_interactive_scope` and the debugger `scope` command also move, and it
fires the same scope-change announcement (VPI `cbInteractiveScopeChange`,
PLI `reason_scope`, VHPI); the scope before any change is the first top-level
module. The name must denote a module instance, task, function or named block
(a generate block is not a scope); a literal or other expression is an
elaboration error (`FSIM-ELAB-SVSCOPE-001`), and a name that matches no scope,
a generate block or a variable stops the run (`FSIM-RUN-0002`). A relative
name resolves from the task or named block that holds the call outward, then
from the instance outward (23.8). Annex D gives no output
format, so fsim prints these lines, to stdout and the log like `$display`:
`$showscopes` prints `$showscopes: scopes at <scope>` (with a nonzero argument
`scopes in or below <scope>`), then one line `  <module|interface|program|task|
function|named block> <hierarchical name>` per scope,
sorted by name (with a nonzero argument, instances inside generate blocks are
included), or `  (none)`. `$showvars` prints `$showvars: variables in
<scope>` (`$showvars: listed variables` with a list), then one line per
object: `  <kind> [left:right] <hierarchical name> = <value>`, where kind is the
net type (`wire`, `tri`, ...) or the variable type (`reg`, `logic`, `bit`,
`int`, `integer`, `real`, `time`, `string`), the range appears for vectors,
and the value is `<width>'b<bits>` (reals in decimal, strings quoted). A net
adds ` strength0=<s> strength1=<s>`, its strongest active zero and one drive
strengths. Without arguments it lists the nets and variables of the
interactive scope by name; with a list, the listed objects in order, where a
bit-select or part-select names the whole vector. Names in the list resolve
from the calling task, block or instance outward, then from the interactive
scope. `$list` (D.6)
is not supported and stops elaboration (`FSIM-ELAB-SVSCOPE-002`). A run
without a foreign interface builds its VPI design on the first of these tasks,
so a design that does not use them pays nothing.

`$time`, `$stime` and `$realtime` accept both bare and empty-parentheses
forms. Each query carries the executing specialization's retained time unit
and precision through portable SimIR, then converts the common scheduler tick
with the same checked scalar-time service in interpreter and compiled modes.

`$get_coverage()` returns a real percentage from 0 through 100 using the live,
goal-adjusted coverage of every materialized covergroup type and each type's
`type_option.weight`; empty or zero-weight types are excluded from the
denominator. A covergroup's `get_coverage()` and `get_inst_coverage()` methods
give the coverage of its type and of its instance (IEEE 1800-2023 19.8). The
routines `$simtime`, `$srandom` and `$get_inst_coverage`, which IEEE 1800-2023
does not define, are unknown system routines. Every query uses one typed
portable SimIR service, so
runtime-state round trips and interpreter or LLVM O0/O2 execution share the
same simulation-owned coverage state.

`$set_coverage_db_name(filename)` selects a project-root-confined database
written when simulation finishes. `$load_coverage_db(filename)` reads the
current fsim coverage schema and transactionally accumulates matching bin and
cross counts by stable declaration, instance, and bin identity. A different
model, malformed/current-schema mismatch, absolute path, or escaping path is
rejected without partially changing live coverage. Sampling progress,
callbacks, and trace history remain run-local rather than being imported.

SystemVerilog membership-expression status update: packed integral
`lhs inside {value, [low:high], ...}` expressions preserve one source-spanned
left operand and an ordered nonempty value/range list. Operands use the common
SystemVerilog comparison width and signedness. The left operand is evaluated once; exact values
and inclusive ascending closed ranges are tested in source order, reversed
known ranges are empty, and a definite match skips all remaining members. X/Z
bits in a value member act as wildcards. An unmasked unknown left bit or an
unknown range comparison propagates X unless a later member definitely
matches. Constant folding and interpreter/LLVM O0/O2 execution use the same
arbitrary-width semantics. Variable-array sets, open ranges, and type/class
membership remain unsupported; case-inside statements are described below.

SystemVerilog case-inside status update: bounded scalar integral
`case (selector) inside` statements accept ordered alternatives containing
exact values, inclusive ascending `[low:high]` ranges, mixed comma-separated
choices, and one final `default`. Selector, values, and bounds require exact
common comparison sizing and signedness. The selector executes once; X/Z bits in a value choice
are wildcards, unknown comparisons fall through, a later definite match may
select its alternative, and otherwise default executes. Known reversed ranges
are empty, the first definite match skips all later choices and alternatives,
and constant-function plus interpreter/LLVM O0/O2 selection agree. Variable-
array/open/type/class sets remain unsupported.

SystemVerilog case-pattern status update: packed integral
`case (selector) matches` statements accept one constant, `.*`, `.binding`,
tagged-union, or positional/named packed-structure pattern per nondefault item,
with recursive nested patterns and optional `&&&` guards. Constant patterns
use common comparison sizing; bindings are visible only to the matching guard
and body. Guards execute only after their pattern matches. Tagged patterns
check the retained tag and selected payload, while structured positional
patterns cover every member and named patterns may select a subset without
mixing forms. The selector executes once, the first matching body or final
default executes in source order, and `unique`, `unique0`, and `priority`
retain their established alternative-level warning rules. Constant-function
scalar bindings, interpreter, LLVM O0/O2, reports, and cold/warm cache behavior
agree. Type/class patterns and comma-list patterns remain outside this slice.

SystemVerilog case-qualifier status update: `unique`, `unique0`, and `priority`
may qualify exact, `casez`, `casex`, bounded `case inside`, and bounded
`case matches` statements.
Matching is counted per alternative rather than per comma-separated choice.
`unique` warns for multiple matching alternatives and for no match without a
default; `unique0` warns only for multiple matches; `priority` warns only for
no match without a default. Unknown comparison results are nonmatches for
these checks. All alternatives are checked before the first matching body or
default executes, preserving ordinary source-ordered selection. Warnings use
source-aware common report callbacks and agree across constant-function
selection, interpreter, LLVM O0/O2, CLI rendering, cold/warm cache reuse, and
source edits. Qualifiers outside SystemVerilog, repeated qualifiers, and a
qualifier not followed by a case statement receive targeted diagnostics.

SystemVerilog type-parameter status update: module and package parameter
regions accept `parameter type` and `localparam type` declarations without a
host-word width limit.
Defaults and named/positional actuals may resolve supported integral builtins,
local typedefs, wildcard-imported types, and directly package-selected marks.
Identifier actuals remain tentative until matched to a type formal, while
unambiguous builtin data types retain explicit typed HIR. Per-specialization
aliases flow into dependent packed ports, signals, typedefs, value parameters,
localparams, and value-dependent default ranges; nested same-language
forwarding preserves declaration order and source provenance. Versioned
`sv-type-v3` identities include scalar family, enum values, packed dimensions,
recursive container elements, virtual-interface identity and class actuals in
native-object cache keys. Unpacked/interface/class/anonymous composite actuals,
generated type declarations, and mixed-language type-parameter transfer remain
unsupported.

SystemVerilog string-parameter status update: module and package parameter
regions accept immutable `parameter string` and `localparam string` values.
Source literals retain parser-decoded bytes, including embedded zero bytes;
bounded identifiers, concatenation, equality/inequality, and
integral-selected conditional expressions fold during specialization.
Defaults, named/positional overrides, package constants, non-iterative
generated constants, and nested same-language forwarding share the typed
string evaluator. Constant strings may select conditional/exact-case
generate alternatives and substitute into the supported `$display`, `$write`,
`$strobe`, severity-report, and immediate-assertion message positions.
Versioned `svstring-v1` identities retain exact byte length/content in
specialization and native-cache keys.

SystemVerilog runtime-string status update: bounded module variables,
automatic block/function/task locals, string function results and formals,
and task input/output/inout copy semantics execute through the reference
interpreter and native LLVM O0/O2. One strict UTF-8 service owns literals,
empty initialization, blocking value-copy assignment, concatenation,
equality/inequality, Unicode-scalar indexing/replacement/slicing, `len()`,
iteration, the standard comparison/case/substring and integer/real conversion
methods, and `%s` output. String locals survive suspending automatic tasks and
remain visible at debugger safe points; module strings support escaped `show`
and bounded `deposit`, while `force` is rejected. Values are resource-bounded,
and invalid UTF-8/scalars/indices or expanding operations that exceed a budget
leave the prior value unchanged. String operation/layout/provenance semantics
participate in versioned native-cache identity. Cross-language string
boundaries and string associative indices remain unsupported.

SystemVerilog container status update: one-dimensional integral dynamic arrays
`[]`, unbounded queues `[$]`, bounded queues `[$:N]`, integral-key
associative arrays, and locally constant static unpacked arrays `[left:right]`
execute as distinct module objects and automatic block/function/task values.
The bounded subset supports whole-value copy, element reads and writes, and
`size()`; dynamic, queue, and associative containers initialize empty and
support `delete()`, while fixed arrays materialize their declared range in
index order with bit-zero or four-state-X defaults.
Dynamic arrays add `new[size]`; queues add `push_front`, `push_back`,
`pop_front`, and `pop_back`; associative arrays add `exists(index)`,
`delete(index)`, and `first`/`last`/`next`/`prev` traversal. Values preserve
exact element width, signedness, and two-/four-state domain. Associative keys
add the same exact type metadata, require known values, and remain in canonical
numeric order; a missing-key read returns the element type's zero default
without inserting. A full bounded queue discards its back element after
insertion. Containers have no 4,096-element language cap. Materialized owning
storage is guarded at 256 MiB per container using the actual `PackedLogic4`
representation; associative arrays account for both keys and values. A
source-declared bounded queue retains its independent declared capacity.
Direct supported container objects also admit `$left`, `$right`, `$low`,
`$high`, `$increment`, `$size`, `$bits`, `$dimensions`, and
`$unpacked_dimensions`. Static-array bounds, direction, size, and bit count
fold from the specialized type. Dynamic arrays and queues derive bounds,
size, and bit count from their current value; an empty object has right/high
`-1`. Associative arrays support entry-count `$size`, entry-width `$bits`, and
dimension counts but reject finite-bound queries. The optional dimension is
limited to the locally constant unpacked dimension `1`; type-only, indirect,
and multidimensional container forms remain outside this bounded subset.
Direct whole-container blocking assignments also accept apostrophe-brace
patterns. Static arrays accept either an exact positional count mapped from
the declared left bound toward the right bound, or exactly one
`default: value` plus zero or more locally constant integral `index: value`
members. Static keys convert to the signed 32-bit declared-index profile,
must remain in range and unique after conversion, and map correctly for
ascending or descending ranges. Unmentioned indices receive the converted
default value before explicit keys replace their slots. Dynamic arrays resize
to the positional count; queues append in source order and enforce their
optional bound. Associative patterns use locally constant unique integral keys
converted to the exact index profile. Construction occurs in a temporary typed
container before one whole-value copy, so empty patterns clear every
non-static kind and no destination is partially replaced. Positional mixing
with keyed/default members, defaults outside this static subset, type-keyed or
nested patterns, indirect targets, and nonintegral elements remain
unsupported.
Direct one-dimensional integral static arrays also support blocking
`[left:right]` slice assignment when both locally constant known bounds form
an in-range subrange in the array's declared direction. A slice retains its
selected declared range and exact element profile in a process-local typed
value. Slice-to-whole, whole-to-slice, and slice-to-slice assignment require
equal element counts and identical width, signedness, and two-/four-state
domains; they map elements by ordinal left-to-right position even when source
and destination indices or directions differ. The complete RHS is
snapshotted before a selected destination is merged into one whole-array
replacement, so overlapping self-assignment and object/port writeback are
atomic and preserve X/Z state. Module objects, writable same-language static
ports through nested/generated hierarchy, automatic function values, and
inout task values across suspension execute in interpreter and LLVM O0/O2.
The same direct slices are read-only receivers for `$left`, `$right`, `$low`,
`$high`, `$increment`, `$size`, `$bits`, `$dimensions`,
`$unpacked_dimensions`, and `.size()`. They also support all five reductions
with implicit or named transformations, all four extrema/uniqueness locators,
and all six predicate locators. Methods consume a selected typed snapshot;
iterator `.index` values and index-valued results use the selected signed
declared indices. Module objects, input and writable static ports, hierarchy,
automatic functions, and suspended tasks agree in interpreter and LLVM O0/O2.
Direct compatible slices may also be passed by value to fixed static-array
function inputs and task input/output/inout formals. Copy-in adapts equal-count
ranges ordinally into the formal's declared range. Task output and inout
copy-out occurs atomically only after normal or valueless-early return,
including after suspension, while every output formal begins each call with
its exact typed default. Exact width, signedness, state domain, and X/Z bits
remain unchanged through module objects, writable ports, and nested/generated
hierarchy.
Direct writable slices also accept `reverse()`, `sort()`, and `rsort()`, with
the same optional implicit or named `with` keys as whole-container ordering.
Only the selected ordinal range is reordered. Keys see the selected signed
declared `.index`, are computed once from the selected snapshot, and retain
equal-key order. The finished selected value is merged into one whole-array
replacement, leaving surrounding elements unchanged and preserving exact X/Z
state through module objects, writable ports, generated hierarchy, and tasks
after suspension.
Direct static-array selections may use locally constant `[left:right]`,
`base +: width`, or `base -: width` syntax. Indexed selections require a known
signed-32 base and positive width; their checked numeric interval is oriented
to the receiver's declared direction. Both indexed operators therefore work
with ascending or descending receivers when the computed interval is in
range. The normalized selected type supports the same assignment, query,
reduction, locator, ordering, fixed function/task actual, interpreter/LLVM,
debugger, and VCD behavior as the equivalent colon slice.
Direct named or positional same-language static-array module-port actuals may
use any of those locally constant slice forms. A child input sees a read-only
formal-typed ordinal view; output and inout writes merge one complete formal
value into one copied parent value and commit only the selected range.
Equal-count ranges may use different indices and directions, while width,
signedness, state domain, and X/Z bits remain exact. Recursive aliasing carries
the view through nested/generated hierarchy, and disjoint selected writers
coexist while overlaps retain deterministic rejection. Fixed and nonstatic
container-returning calls may be consumed directly by supported queries,
indexing, reductions, extrema, uniqueness, and predicate locators. Exactly
compatible fixed, dynamic, and queue results may also be conditional
alternatives. Known conditions copy one isolated result; X/Z conditions merge
equal-shape four-state elements bitwise, coerce unknown bits to zero for
two-state elements, and reset unequal nonstatic shapes to the empty value.
Exactly compatible fixed, dynamic, queue, and integral-key associative values
also support whole-container `==`, `!=`, `===`, and `!==`. Logical equality
returns false for a known size, key, or element mismatch and otherwise
propagates an unknown four-state result; two-state element profiles produce a
two-state result. Case equality compares X/Z planes exactly and always returns
a known bit. Each function-result or conditional operand is evaluated once in
lexical order. Associative conditional values and mutating methods on temporary
results remain unsupported. Schema 50 and container semantic revision 24 cover
result kinds, ranges/bounds, element/index profiles, consumer, conditional, and
comparison operations, specialization, and transitive source provenance;
normalized equivalent values share native cache identity without a public ABI
change.
Variable or unknown bounds or indexed widths, nonpositive widths, indirect
slice receivers, general expression port actuals, unrestricted
container-valued expressions, multidimensional and nonstatic-container slices, element
conversion, and cross-language slices remain unsupported.
Direct writable static arrays, dynamic arrays, queues, and bounded queues also
accept no-argument `reverse()` plus `sort()` and `rsort()` method statements
with an optional parenthesized `with` key.
Static values use declared left-to-right order and dynamic/queue values use
current index order. Sorting is stable for exact duplicates. Unsigned values
compare most-significant bit first with `0 < 1 < X < Z`; signed values use
`1 < 0 < X < Z` at the sign bit and the unsigned rank elsewhere, giving
ordinary two's-complement order for known values and a deterministic total
order for four-state values. A key binds implicit `item` or one named
iterator, exposes the original signed declared/current `.index`, and admits
the same bounded pure element/index comparisons, logical composition, local
constants, and one element-typed conditional selection as transformed
reductions. Every key is computed once before stable ascending/descending
sorting, so equal keys retain original order. Ordering supports writable
module objects, output/inout port aliases, and automatic task values across
suspension. No-argument `shuffle()` uses a deterministic per-process random
stream and the same interpreter/compiled Fisher-Yates implementation. Arbitrary
value arguments, keys on `reverse` or `shuffle`, associative arrays, indirect
or read-only receivers, arithmetic/calls/side effects in keys, and expression-
result use remain unsupported.
Direct nonassociative static arrays, dynamic arrays, queues, and bounded
queues also support `min()`, `max()`, `unique()`, and `unique_index()` with
an optional parenthesized `with` transformation when their result is assigned
to a compatible queue.
Value results preserve the exact element profile; index results use signed
two-state 32-bit elements. Empty sources produce empty results, extrema return
one first-occurring value, uniqueness preserves first occurrences by
four-state identity, and unique indices use signed declared static indices or
current dynamic/queue indices. Results remain bounded to the source-derived
owning-storage budget or destination queue capacity, and aliased queue
assignment evaluates the source
before replacement. A transformation binds implicit `item` or one named
iterator, exposes its original signed declared/current `.index`, and reuses
the bounded pure element/index graph: local constants, comparisons, logical
composition, and one exact element-typed conditional key selection. Keys are
computed once before selection. Extrema compare keys but return the first
original extremal element; uniqueness returns the first original element or
original signed index for each exact four-state key. Arithmetic or calls,
side effects, nonconstant operands, indirect index selection, mixed profiles,
multiple conditionals, associative locators, indirect receivers, and results
outside a compatible whole-queue assignment remain unsupported.
The same direct nonassociative containers support `find()`, `find_index()`,
`find_first()`, `find_first_index()`, `find_last()`, and
`find_last_index()` with one required `with` predicate. The bounded predicate
subset binds one integral `item` iterator and admits element-convertible
locally constant operands, equality/inequality, signedness-aware relations,
and logical `&&`, `||`, and `!`. Only an exact scalar one selects an element;
X/Z predicate results are false. Value methods return exact-element queues,
index methods return signed two-state 32-bit declared static or current
dynamic/queue indices, and first/last forms return at most one entry. The
common empty, destination-capacity, owning-storage, object/port/callable,
alias-safe, interpreter, and native-cache policies apply. Iterator indexing,
function calls, side effects, nonconstant external operands, case/wildcard
equality, arithmetic involving the iterator, associative receivers, and
general expression-result contexts remain unsupported. One optional named
predicate iterator and its direct signed 32-bit `.index` leaf are supported;
static arrays expose declared signed indices and dynamic arrays/queues expose
current zero-based indices.
The five exact-element reductions also accept one optional parenthesized
`with` transformation on nonassociative containers. The pure bounded form
binds implicit `item` or one named iterator and its direct signed 32-bit
`.index`, admits locally constant element alternatives, comparisons and
logical composition, and one conditional element selection for masking. The
binder is scoped to its transformation and does not affect semantic cache
identity. The graph is evaluated once per element in declared/current order
before the reduction; empty identities, four-state conditional merging,
receiver nonmutation, object/port/callable coherence, and interpreter/native
parity are preserved. Associative receivers, arithmetic or function calls
involving the iterator, side effects, multiple/nested conditionals, and
non-element transformation roots remain unsupported.
`$readmemb` and `$readmemh` load fixed arrays through the workspace file-root
service with optional start/finish indices, line/block comments, hexadecimal
`@` addresses, a 1 MiB input bound, and exact X/Z digit preservation.
Unaddressed data defaults to numerically increasing indices; explicit
start/finish magnitudes select ascending or descending progression.
Automatic values copy through nonrecursive calls, preserve copy isolation and
ordered task copy-out, survive suspended tasks, remain debugger-readable, and
execute identically through the interpreter and native LLVM O0/O2 callback
boundary. Wildcard/string/composite keys, multidimensional unpacked arrays,
dynamic static-array bounds, nonintegral/aggregate/string elements,
mixed-language transfer, and unrestricted allocation remain unsupported.

Batch 110 string/file/container/memory audit update: mutable byte strings now
cover deterministic standard methods, integer conversions, `$swrite`,
`$sformat`, and `$sformatf`; direct same-language input/output/inout string
ports alias one object through hierarchy with read-only input and writer
ownership checks. Manifest-confined files additionally cover character
pushback, formatted scans, binary `$fread`, positioned access, explicit/all-
file flush, and binary mode aliases. `$writememb` and `$writememh` provide the
checked inverse of the supported memory-load path.

The earlier integral-element-only container limits are superseded for bounded
named packed aggregate elements. Exact
arbitrary-width packed struct, union, and enum identity now follows static,
dynamic, queue, associative, and one-through-four-dimensional static
containers through nested patterns, element mutation, initialized dynamic
allocation, indexed queue insertion/deletion, full-rank indexing, generated
same-language ports, type parameters, automatic callables, debugger reads,
callbacks, and VCD-observed results. Distinct nominal element types remain
incompatible even when their layouts match. One-dimensional fixed arrays of
those packed words support `$fread`, `$readmemb`/`$readmemh`, and
`$writememb`/`$writememh`; multidimensional memory-file operands and string or
unpacked-aggregate elements remain checked exclusions. Native schema 75 and
container semantic revision 29 retain exact aggregate identity and the
representation-derived owning-storage policy,
construction/mutation operands, string-port aliases, dimensions, source, and
debug provenance. Unicode and real string conversions are now executable;
standard descriptor aliases, string-element associative indices, and
multidimensional memory-file operands remain explicitly deferred by the v1
matrix rather than silently accepted.

VHDL array-aggregate status update: constrained scalar-, vector-, record-,
enumeration-, and nested-array element types now accept contextually typed
positional, locally-static discrete/range/choice-list, and final `others`
associations at each bounded dimension. Choices follow each declared ascending
or descending ordinal range and may fold visible package constants or prior
generics. Nested aggregates preserve exact contextual shape and nominal record
identity. Qualified aggregate expressions and dynamically chosen associations
remain unsupported.

VHDL array-attribute status update: concrete user-array objects and visible
type/subtype marks support `left`, `right`, `low`, `high`, `length`, and
`ascending`, with optional dimension `1`. Sequential loops accept `range` and
`reverse_range` as complete discrete ranges and preserve declared direction,
including bounded `next` and `exit` behavior. These static scalar attributes
also participate in array indices, slice bounds, and aggregate choices.
Unconstrained marks, dimensions other than `1`, and scalar use of a range
attribute are diagnosed.

Batch 117 nested-composite status update supersedes the older coarse-table
limitations that describe records as non-nested or qualified/nested aggregate
expressions as unlowered. Bounded packed records now recurse through named
record, array, enumeration, vector, Boolean, bit, and logic members with exact
nominal identity, defaults, constraints, offsets, and checked acyclic width.
Qualified expressions and supported subtype conversions preserve exact
integer or nominal-composite contracts. Contextual record/array aggregates
accept element-name and discrete/range choice lists, qualification, and final
`others`; scalar/enumeration and multidimensional array attributes execute and
fold over exact declared subtypes and dimensions. Same-base composite
comparison, matching bit/logic equality, contextual concatenation,
assignment, conditional/case values, and conversions execute with recursive
profile checks. Bounded names may interleave record selections and array
indices/slices for reads and local/signal targets. Those nested composites
cross same-language hierarchy, generic-dependent, and callable boundaries
with recursive cache identity, exact aliases/copies, driver ownership,
sensitivity, scheduling, debugger/VCD, and provenance behavior. Integer,
access, protected, dynamically sized, and implicit cross-language composite
values remain outside this bounded contract.

VHDL interface-type-generic status update: entity generic clauses accept the
VHDL-2008 unclassified `type T` form mixed with existing value generics.
Named or positional actual subtype indications retain their type mark,
constraint direction, bound expressions, and source span. They resolve
builtin types, parent-local types/subtypes, direct package-selected types, and
a constrained actual passed through another type-generic hierarchy level.
Supported scalar, packed-vector, portable integer-range, bounded record,
nominal enumeration-range, and one-dimensional scalar-element array actuals
specialize dependent ports and internal signals per occurrence. Bounds may
use parent value generics, including nominally typed enumeration generics. A
packed formal constraint may also use a later value generic after the actual
base type is known. Null, out-of-base, re-constrained, wrong-kind, invisible,
value/type-mismatched, and unconstrained-object cases are diagnosed. Type
identity participates in native-cache keys, and interface type actuals cannot
cross a VHDL/SystemVerilog/SystemC boundary implicitly.
Bounded VHDL-2008 interface function generics now retain pure scalar
integer/Boolean/bit or visible scalar-subtype profiles, required, named, and
`<>` defaults, and named/positional function actuals. Unique conforming pure
local functions and directly visible package functions with matching bounded
package bodies bind per specialization, fold in constant/default expressions,
execute in concurrent and sequential expressions, and forward through a
nested generic entity. Function identity and declaration/body source
dependencies participate in specialization and native-cache keys.
Bounded VHDL-2008 interface procedure generics retain constant- or
variable-class scalar profiles with `in`, `out`, and `inout` modes, required,
named, and `<>` defaults, and named/positional procedure actuals and calls.
Unique conforming local or directly visible package procedures bind per
specialization, forward through nested entities, and execute with deterministic
input copy-in and ordered output/inout copy-out to signal or variable actuals.
Procedure frames retain debugger call points and live formals/locals, while
profile, body source, and package-body dependencies enter specialization and
native-cache identity.
Bounded VHDL-2008 interface package generics select same-language
entity/architecture-local package instances of a named generic package
template. Templates and instances may use the existing scalar value, type,
function, and procedure generic families with explicit maps, individual
`<>` defaults, or a whole `<>` map. Specialization materializes selected
constants, types, functions, and procedures beneath the formal prefix,
supports exact forwarding through a nested entity, and retains canonical
template/map identity plus transitive package-body source dependencies for
native-cache invalidation. General or nested generic package units,
generated/scoped package instances, overload sets, and mixed-language package
actuals remain unsupported.
Bounded VHDL-2008 generic function and procedure templates may appear in
package, entity, or architecture declarative regions and use the existing
scalar value, type, function, and procedure generic families. Directly visible
local or package templates instantiate in declaration order through explicit,
individual-`<>`, omitted-default, or whole-`<>` maps. Matching package
declarations and bodies specialize to independent callable functions or
time-free procedures; those instances may bind and forward as same-language
interface-subprogram actuals. The canonical instance identity retains the
template, map, callable profile, declaration/body sources, bound helper
subprograms, and transitive package provenance for selective native-cache
invalidation.
Bounded VHDL-2008 configuration declarations may be selected as a project top
and retain recursive configurations for existing labeled blocks and
statically selected one-dimensional for/if/case-generate occurrences.
Architecture declarative configuration specifications use the same binding
model. Explicit label lists, `all`, and `others` select only component-style
instances; direct entity instances and explicit internal bindings remain
independent. `use entity library.entity(architecture)` and same-language
`use configuration library.name` bindings may compose named generic and port
maps through normalized component actuals. `use open` explicitly defers to the
bounded same-library default binding. The nearest matching nested rule
wins with enclosing-rule fallback, and a referenced configuration governs only
its child subtree. Version-2 recursive selection/reference identity, maps,
selected targets, and transitive physical sources participate in specialization
and native-cache provenance. Incremental configurations, dynamic or multi-index
generate specifications, general block-specification ranges, positional
binding-indication maps, complete default-binding rules, and mixed-language
configuration references remain unsupported. This update supersedes the
compact table's blanket statement that configurations are unavailable.
Failed recursive children are removed transactionally from dense runtime state,
name/path indexes, configuration/interface ownership, and boundary-driver
tracking before later siblings elaborate; the checkpoint stores sizes and
mutation identities rather than cloning the complete design.
Bounded VHDL-2008 component declarations retain their architecture, entity,
package, block, or selected-generate owner, lexical scope, declaration order,
optional end name, value/type/function/procedure/package generic profiles and
defaults, and scalar/vector, enumeration, named-subtype, non-nested record, or
one-dimensional scalar-element array port types, modes, and default metadata.
Component-style instances first select the nearest lexically visible
declarations, then directly visible package declarations. Component input
defaults and explicit `open` port actuals remain distinct HIR states until
that selection is complete.
Equally visible overloads are filtered by association shape, modes, types, and
specialization-dependent widths plus nominal composite identity, subtype
constraints, index direction, and specialized non-value generic profiles
without leaking declarations into sibling regions. Direct and selected package
type marks resolve in the declaration's own visibility context; a package
`use` does not re-export imported types.
Named and positional generic/port associations are normalized against the
selected declaration and mapped by formal position into a compatible
same-library entity; absent an explicit configuration, the latest analyzed
compatible architecture is selected. Architecture specifications and recursive
configuration rules retain precedence and apply to that selected profile.
Explicit, omitted-default, and box actuals are normalized across the existing
bounded interface type, pure scalar function, time-free procedure, and generic
package families. Omitted component generics materialize the component
declaration's default independently of the entity default. Dependent ports are
specialized before overload and target-profile matching, and configuration
maps compose through renamed non-value formals. Omitted or explicitly open
inputs materialize a statically foldable component default; omitted or open
output-family formals receive an owned disconnected child port and create no
parent alias or boundary driver. Supported defaults cover the existing scalar,
packed-vector, enumeration, named-subtype, non-nested-record, and one-
dimensional scalar-element-array types, including positional/named/`others`
aggregate forms and declaration-visible package or prior-generic constants.
Version-5 component profile/binding identity retains declaration region/scope/
order, owner and package sources, resolved nominal/subtype provenance,
canonical selected actual identities, normalized default/open states, mapped
target formals, configuration identity, profile, and target, so a callable/
package/type/default or visible-profile edit invalidates component consumers
without invalidating unrelated direct-entity children. Whole-signal composite
ports execute through the existing same-language nominal boundary model.
Bounded VHDL input expressions materialize an owned formal signal and, when the
actual is not static, a reactive child-local driver over aliased parent inputs.
A locally static one-dimensional array-element output actual materializes an
owned formal and a scheduler-visible slice bridge; separate children may drive
the same resolved element while disjoint elements retain independent driver
regions. Dynamic output indices and selected output slices remain unsupported.
New generic families, nested package/template forms, nested or otherwise
unsupported composite interfaces, general aggregate port actuals,
dynamic or mixed-language defaults, entity-port defaults, incremental
configurations, complete library analysis-order semantics, and general
overload resolution remain unsupported. Required unassociated direct-entity
inputs are rejected; component defaults never implicitly become entity
defaults.
Operator-symbol designators, unconstrained/composite parameters or results,
generated or nested generic subprogram templates/instances, general overload
sets, suspending generic procedures, interface-package formals nested inside a
generic subprogram, and mixed-language subprogram actuals remain unsupported.
Type-generic-dependent record/array
element declarations and unconstrained object actuals without a concrete
formal constraint also remain unsupported. VHDL-2019 classified interface type
syntax and default-like type declarations are rejected in VHDL-2008 mode.
This update supersedes the compact table's blanket statement that general
generic types are unavailable.

SystemVerilog time status update: compilation-unit and leading module-local
`timeunit`/`timeprecision` declarations, including the combined
`timeunit value / value` form, now override inherited `` `timescale`` context.
Decimal/scientific delays retain exact bounded rational HIR, and explicit
`fs`/`ps`/`ns`/`us`/`ms`/`s` suffixes override the module unit. Delays round
to timeprecision before exact global-tick conversion, with half steps rounded
upward; `auto` considers declarations and explicit units. Delay triplets and
explicit-unit values in each branch execute under deterministic `min`, `typ`,
or `max` project/CLI selection, with `typ` as the default. Selection precedes
precision rounding and automatic global-resolution choice. Continuous
assignments retain one, two, or three selected values for rise, fall, and
turnoff; supported gates retain one or two. One value applies to every
transition and omitted turnoff uses the smaller selected rise/fall delay.
Whole and constant packed-slice continuous writes use inertial cancellation;
packed mixed transitions take the shortest applicable delay. Procedural
delayed NBA remains transport. Parameterized or otherwise nonconstant delay
expressions remain incomplete. This update supersedes the compact table's
older fractional-delay, delay-triplet, transition-delay, and
declaration-based time limitations.

Procedural assignment status update: blocking and nonblocking
intra-assignment controls accept exact constant `#delay`, selected
`min:typ:max`, unparenthesized any-change events, scalar
`posedge`/`negedge` events, comma/`or` event lists, and wildcard RHS
dependencies. Blocking delay controls capture the RHS before suspending and
write after the delay; delayed NBAs capture immediately, do not suspend, and
publish with transport semantics in the destination update phase. Event
controls suspend before evaluating the RHS. Whole, constant packed-slice, and
blocking local targets use the same rules. Same-slot, stable cross-process,
overlapping whole/slice, `#0`, and equal-deadline NBA ordering is
deterministic, with the last staged assignment winning. Repeated
`repeat (N) @event` controls are executable and evaluate their count once
before waiting. General event expressions and parameterized/nonconstant
controls remain deferred.

Named-event status update: Verilog-2005/SystemVerilog module-level `event`
declarations, comma groups, immediate `->` triggers, static `@event`, dynamic
`@(event)`, and repeated wakeups now execute. SystemVerilog `->>` publishes
through the common update phase and `->> #delay` publishes at a future
timestamp. Same-delta source ordering deterministically distinguishes a missed
blocking trigger before its waiter, a caught waiter before a blocking trigger,
and nonblocking or zero-delay nonblocking triggers after waiters arm. Event
variables retain synchronization-object identity across blocking procedural
assignment and declaration initialization, including chained aliases and
`null`; rebinding one variable does not rebind prior copies. Triggering a null
event is a no-op. `event.triggered` remains true for the complete simulation
time step, and `wait_order` supports repeated event variables plus its ordered
success/early-failure actions. Event arguments and general event expressions
remain deferred. This update
supersedes the older broad “named events” limitation in the compact table.

SystemVerilog fork/process status update: named or anonymous bounded
`fork` blocks may contain leading packed declarations and ordered procedural
branches terminated by `join`, `join_any`, or `join_none`; matching closing
labels, `wait fork`, and `disable fork` are retained. Children start in stable
source order with independent PCs and one shared lexical frame. `join` waits
for every child, `join_any` resumes on first completion while the others
continue, `join_none` continues immediately, `wait fork` waits for live
immediate children, and `disable fork` recursively cancels all live
descendants even through a completed intermediate child. Dynamic child safe
points retain a distinct runtime ID and the static design-process identity for
bounds-safe debugger names and local schemas. Interpreter and LLVM O0/O2 share
the same frame/lifecycle behavior, callback order, VCD, and cache identity.
One live activation per lexical fork site is admitted; fork inside callables,
re-entry of a site with live children, and broader automatic per-activation
fork storage remain explicitly diagnosed bounded exclusions. This update
supersedes the compact table's blanket `fork` limitation.

SystemVerilog NBA/postponed status update: dynamic fork children stage
same-slot NBAs in stable source order, with the last staged assignment winning.
Active blocking writes, inactive `#0` work, update/NBA publication, and
postponed observation retain their exact region order. `$strobe` samples
supported direct packed-signal operands in the postponed region after NBA
publication rather than retaining an active-region formatted snapshot.
Compound or otherwise computed `$strobe` operands remain deferred with a
checked diagnostic.

SystemVerilog file-strobe status update: `$fstrobe`, `$fstrobeb`, `$fstrobeh`,
and `$fstrobeo` accept a validated process-owned descriptor plus bounded direct
packed-signal operands. The descriptor is captured when the task executes;
signal values are sampled after same-slot NBA publication in the postponed
phase and rendered with the selected default radix. Runtime-state replay,
stop/resume, interpreter, and LLVM O0/O2 cold/warm execution share the same
workspace file-service file service. Compound file-strobe operands remain a checked
diagnostic. `$fmonitor`, `$fmonitorb`, `$fmonitorh`, and `$fmonitoro` use the
same global registration and control semantics with a process-owned file
descriptor.

SystemVerilog function status update: module, package, and selected generated
functions with automatic, static, or implicit lifetime, bounded integral, byte-string, supported
container, or one-dimensional locally constant static-array value types,
ANSI or classic arguments, including named/default input values and bounded
packed writable/reference formals, now execute.
Functions may also declare one integral fixed or dynamic unpacked-array,
queue/bounded-queue, or integral-key associative-array result. Whole
function-name assignment and explicit value `return` accept exactly compatible
nonstatic whole values; fixed results additionally accept direct locally
constant colon/indexed slices and adapt equal-count ranges ordinally. Every
activation restores the exact fixed X or empty nonstatic default and isolates
the returned copy across nested nonrecursive calls. Compatible results assign
to whole module objects or automatic container locals and may flow directly
into bounded function or task input actuals.
Function bodies support nonsuspending blocks, blocking local assignments,
conditionals, exact case, canonical bounded loops, break/continue,
expressions, package imports, and directly selected package calls. Eligible
functions also fold in parameters/localparams, packed ranges, result bounds,
and generate conditions. Runtime calls use checked persistent SimIR
call/return state and produce identical interpreter/LLVM O0/O2 values,
debugger metadata, VCD witnesses, and cache behavior. Compatible direct
static-array slices copy ordinally into fixed input formals without exposing
the caller's whole array. Static and implicit lifetimes preserve bounded
packed body-scope locals across sequential calls. ANSI and classic body
declarations, named/default input actuals, packed output/inout formals,
bounded direct-local automatic `ref`, and selected generated functions now
execute. Nested or nonintegral static locals, nonlocal reference actuals,
nonintegral writable formals, multidimensional results, widths above 64 bits,
recursion, timing/event/task statements, non-byte-string types, nonstatic
slicing, general container-valued return expressions, DPI, and broader
generated visibility remain deferred.

SystemVerilog task status update: module, package, and selected generated tasks
with automatic or bounded nonsuspending static/implicit lifetime, integral,
byte-string, supported container, or
one-dimensional locally constant static-array input/output/inout formals,
ANSI or classic arguments with named/default input actuals now execute. Calls resolve
lexically, through wildcard/selected imports, or as direct `package::task`
names. Each invocation deterministically copies input/inout values into its
activation frame and copies output/inout values back only after normal or
valueless early return, including after suspension. Blocks, blocking
assignments, conditionals, exact case, canonical bounded loops, expressions,
function calls, and nested nonrecursive task calls share the common SimIR
path. Task bodies may suspend on statement-level delays, named-event
controls, and condition waits, and may schedule named-event triggers. Their
return continuations, formals, locals, and deferred copy-out survive each
wait. Compatible direct static-array colon or locally constant indexed-slice actuals use formal-typed ordinal
copy-in and atomic selected output/inout copy-out; output formals reset to
their exact default on every call. Calls are supported from `initial`,
event-controlled `always`, and
other suspending tasks; transitive suspending calls from `final`,
`always_comb`, and `always_latch` are diagnosed. Interpreter and LLVM O0/O2
agree on final state, timing/update observations, safe points, live debugger
locals across stop/resume, cold/warm reuse, and edited-task invalidation.
Static and implicit nonsuspending tasks now preserve bounded packed body-scope
locals; ANSI/classic declarations, named/default input actuals, bounded
direct-local automatic nonsuspending `ref`, and selected generated tasks
execute. Nested or nonintegral static locals, suspending static/ref tasks,
nonlocal reference actuals, widths above 64 bits, recursion, non-byte-string
types, fork/join and general event expressions, runtime-variable or
dynamic-container module-port actuals, DPI, broader generated visibility, and
cross-language calls remain deferred. Nonblocking
and intra-assignment
assignments, `$stop`, and `$finish` remain rejected inside bounded tasks.

Display-task status update: Verilog-2005/SystemVerilog literal
`$display("text")`, `$display()`, and `$display` execute synchronously and
append a newline through the CLI or Tcl-owned output stream; literal/empty
`$write` uses the same path without appending a newline, while literal/empty
`$strobe` appends a newline in the current timestamp's postponed phase.
Interpreter, LLVM O0, and LLVM O2 preserve process/time/delta ordering. Format
substitutions, additional arguments, and value-sensitive `$monitor` behavior
remain deferred. This update supersedes the compact table's broader
display-task limitation.
Output string literals decode `\n`, `\t`, `\"`, `\\`, and one-to-three-digit
octal byte escapes. Unsupported or out-of-range escapes are diagnosed instead
of being silently rewritten.

VHDL report status update: literal `report "text";` statements at all four
standard severities execute through a severity/source-aware hook, including
VHDL doubled-quote decoding, native API callback delivery, and
interpreter/LLVM O0/O2 equivalence. Note, warning, and error continue;
failure publishes once and then terminates before any following statement.
General string expressions and a configurable stop threshold remain deferred.

Literal `$monitor("text")` and empty `$monitor` forms publish once in the
postponed phase. Bounded direct packed-signal values, formatting substitutions,
monitor-list replacement, `$monitoron`, and `$monitoroff` execute through one
global runtime registration. Compound monitor operands remain diagnosed.

A sole constant unsigned decimal, binary, octal, or hexadecimal output
argument is width-truncated and emitted in default decimal form. A based
literal marked signed is interpreted as two's-complement at its declared
width. Unknown-state literals, unformatted dynamic operands, and additional
operands remain deferred.

Dynamic output status update: `$display` and `$write` accept one `%b`, `%h`,
`%o`, `%d`, `%c`, or `%s`
conversion with one packed runtime expression, literal prefix/suffix text,
and `%%`. Binary output preserves full declared width and four-state bits;
hex output retains `ceil(width/4)` lowercase digits, preserving uniform X/Z
nibbles and mapping mixed known/unknown nibbles to `x`; octal uses the same
policy over `ceil(width/3)` digits. Decimal output handles
arbitrary packed widths, respects typed signedness through two's-complement,
and renders a value containing X/Z as `x`. Character output uses the
least-significant eight bits and renders an unknown byte as `x`.
Packed-string output emits bytes most-significant first, omits leading zero
padding, and renders an X/Z-containing byte as `x`. Additional arguments,
other conversions, general width/precision modifiers, and dynamic
`$monitor` remain targeted. `$strobe` accepts ordered bounded conversions over
direct packed signals and samples their final committed values in the
postponed phase.
The `%0b`, `%0h`, and `%0o` forms suppress leading known-zero digits while
retaining at least one digit.

Literal `$info`, `$warning`, `$error`, and `$fatal` messages use the same
Verilog/SystemVerilog escape decoding as output tasks. They are valid as
standalone statements and immediate-assertion actions. Note, warning, and
error report once and continue; failure reports once and terminates.

The VHDL expression slice also executes one-dimensional packed-object
`'left`, `'right`, `'low`, `'high`, `'length`, and `'ascending` attributes.
An optional dimension must be the constant `1`; declared `to`/`downto`
direction is preserved. A visible signal may use the dynamic `'event`
attribute; its Boolean result is true only in the delta cycle containing that
signal's committed effective-value change. The same signal may use
`'last_value` to read its packed effective value immediately before the latest
value-changing event. `'last_event` returns elapsed global-resolution ticks
since that event, or `TIME'HIGH` if the signal has never changed.
`'last_active` applies the same elapsed-time contract to all transactions,
including redundant assignments. The zero-duration form of `'stable` is false
in the signal's event delta and true otherwise; a static nonnegative duration
creates one hierarchy-local implicit Boolean signal that becomes false on an
event and true after the exact quiet window. `'quiet(T)` uses the same model
for every transaction. `'active` is true for any committed signal transaction
in the current delta, including a same-value transaction for which `'event`
remains false. `'transaction` is an interned implicit Boolean signal that
toggles on every transaction, and `'delayed(T)` is an interned typed signal
whose effective-value history is transported by the exact static duration.
Implicit attributes are legal in ordinary expressions, process sensitivity
lists, and wait sensitivities. Within a process, `'driving` reports whether
that process owns a driver for the prefix and `'driving_value` reads its exact
two-, four-, or nine-state contribution; using `'driving_value` without such a
driver is diagnosed during elaboration.

VHDL identifiers are canonicalized case-insensitively. Verilog and
SystemVerilog identifiers remain case-sensitive. VHDL nine-state scalar and
vector literals retain `U`, `X`, `0`, `1`, `Z`, `W`, `L`, `H`, and `-`
through common signals, locals, structural operations, projected transactions,
signal last-value state, standard logical operators, equality, and
`std_logic` resolution in both the reference engine and generated LLVM O0/O2
code for supported values up to 64 elements. Generated code uses appended
pointer-based four-plane callbacks and explicit Logic9/Logic4 conversions;
wide-value runtime kernels remain incomplete.

For the bounded hierarchy slice, child ports alias parent signal IDs after
unique target resolution and then width, signedness, and lossy-2-state checks.
Unqualified names search VHDL, Verilog/SystemVerilog, and exported SystemC
factories across the parent logical library plus ordered
`--search-library` options, without a same-language or parent-library
preference. Workspace catalogs provide the named units;
complete-scope collisions are ambiguous, unavailable configured libraries fail
only when queried, and explicit targets override inference. Automated runtime
evidence
covers both hierarchy directions: an SV top driving a VHDL counter and an SV
child, plus a VHDL top driving an SV combinational child. Bounded scalar
generic/parameter actuals cross inferred or explicit VHDL/SV boundaries before
boundary-width checks; positional actuals map by ordinal, and VHDL-associated
names use case-insensitive target matching. Selected conditional-generate
labels are retained in binding paths, so a generated child may cross into
VHDL, SystemVerilog, or SystemC under the same resolution rules. Loop-generated
children use deterministic, language-neutral `label[index]` path components;
case-generated children use their declared alternative label. Complete VHDL
generic and SystemVerilog parameter typing and sizing, general vector-direction
conversion, aggregates/interfaces, and wider wired-net behavior remain
incomplete. Exact nine-state `std_logic` and four-state `sv_wire` resolution
use process-owned driver slots across mixed boundaries. At a VHDL/SV boundary
the owning signal domain is retained and the reader/writer view applies the
documented ordinal per-element conversion in either hierarchy direction.
SystemC factories elaborate as peer hierarchy nodes under their exported
public names. HDL remains the owner of any HDL child hierarchy around those
factory instances.

Workspace elaboration accepts one or more independently resolved tops.
`fsim elaborate work.device vendor.glbl` retains root order and infers aliases
from their names. Use `ALIAS=TOP` when aliases would collide. Roots share one
scheduler, time resolution, compiled library/package/configuration state,
SystemC lifecycle, trace namespace, debugger session, and callback stream.
SystemVerilog root-level hierarchical references to another selected root's
packed signals are executable independent of root order, including the
conventional separate `glbl` module. Descendant shortcuts outside the source
language's rules are rejected. The ordered root set participates in snapshot
and native-cache identity.

The current working directory is the workspace. Its `.fsim` directory owns
local libraries at `.fsim/libraries/<name>`, snapshots, and caches. Use
`library map NAME DIRECTORY` to select an external library directory before
compiling into it. `.fsim/libraries.toml` stores mappings, while each library's
`library.sqlite3` catalog stores named-unit, artifact, source, and dependency
identities. Compiled packages and contexts are available to later compilation
without reparsing their old sources. Provider changes make affected consumers
stale until they are recompiled.

`fsim compile --library NAME FILE...` generates one artifact per primary named
HDL unit where practical; associated classes and supporting definitions remain
with their owner. A successful recompile replaces prior source ownership and
removes stale definitions; failures preserve the previous catalog. Elaboration
looks up top names in the catalogs and replaces a default or named snapshot.
`fsim simulate` consumes `default`, or `--snapshot NAME` chooses another.
Snapshots retain source/debug locations, mixed-language hierarchy, runtime
state, callbacks, and VCD/FST identity after source or library deletion.

`fsim systemc compile --library NAME FILE...` produces one managed object per
C++20 translation unit. `fsim systemc link --library NAME` combines the current
library objects and registers the plugin's factories and parameter schemas.
Elaboration copies selected plugin payloads into its snapshot. Simulation
validates checksums and the compatible host, compiler, runtime, and SystemC
ABI, then reconstructs and reconnects the native hierarchy.

`library objects [NAME]` enumerates managed IDs and definitions.
`library delete-object NAME OBJECT_ID` removes one object; `library delete NAME`
removes managed library state and its mapping while preserving unrelated files
in mapped directories. Existing snapshots remain usable. Public project files,
`build`/`run`, `--project`, and explicit artifact filename options are removed.
See the [workspace guide](workspace-mode.md),
[precompiled-library tutorial](../examples/precompiled_library/README.md), and
[workspace phase tutorial](../examples/non_project_phases/README.md).

Batch 119 frontend closure now retains nested waits rather than rejecting a
successfully parsed statement tree; general assertion/report and severity
expressions; nominal file types, file objects, open-kind and logical-name
expressions across package, architecture, process, and block regions; file
subprogram-interface classes; ordinary `file_open`, `file_close`, `readline`,
`writeline`, `read`/`write`, and `endfile` call HIR; and expression-valued
physical time on waits, rejection limits, and ordered inertial/transport
waveforms. Literal report/severity and integer-unit time forms still mirror
their compact execution metadata. Nested suspension through loops,
conditionals, and exact overload-resolved procedure chains now executes with
interpreter/LLVM O0/O2 parity and rejects sensitized-process or function call
closures. General assertion/report expressions now evaluate runtime string
concatenation and `severity_level` values only on the failing path, retain
source provenance, continue through `error`, and distinguish standalone
failure publication from assertion termination in both engines. File/TextIO
HIR now lowers bounded process, procedure, and block-local file objects to
workspace file-service opaque handles. Declaration and status/nonstatus opens,
static modes, exact status ordinals, close/lifetime, file-formal state aliasing,
lookahead `endfile`, and direct signed-integer element I/O agree across the
interpreter and LLVM O0/O2. Bounded `std.textio` adds 4,096-byte `line`
buffers, newline-stripping `readline`, clearing `writeline`, whitespace- and
cursor-aware integer/Boolean/bit reads with optional `good`, and appended
integer/Boolean/bit/string writes with static side and field formatting.
The predefined nonnegative 64-bit `time` type now folds exact `fs`, `ps`, `ns`,
`us`, `ms`, `sec`, `min`, and `hr` literals, qualifications, arithmetic, and
comparisons into simulation ticks. Expression-valued waits and timeouts share the
same interpreter/LLVM schedule, expression units contribute to `auto`
resolution, and nonstatic, overflowing, or inexact values fail with targeted
diagnostics. Dynamic time-valued objects remain outside the bounded Batch 119
physical-time slice.
Time generics now cross same-language VHDL hierarchy as exact 64-bit
specialization values. The supported child/callable suspension path retains
source-scoped debug points and matches the interpreter, compiled O0/O2, and
forced-O0 debug engine; its parent-visible values and timestamps serialize to
the same VCD. Report and file/TextIO paths retain exact provenance across
cold/warm native-cache reuse, and projected transactions retain identical
normalized VCD and resolved-driver behavior.

Batch 120 retains the official IEEE-P1076 `1076-2019` package snapshot at
commit `16a012320947d378611cc7457f64ed76cb52bac4`. Its `ieee` and `std` VHDL
sources, Apache-2.0 license, and authorship file are byte-for-byte upstream
copies covered by checked SHA-256 values and a dependency-ordered review
inventory. An explicit `use ieee.std_logic_1164.all` now loads the pinned
declaration and body as compiler-supplied sources after verifying their exact
checksums. The supported bounded profile retains fsim's exact nine-state
`std_ulogic`/`std_logic` scalar and vector identity, complete elementwise logic
tables, standard resolution, edge predicates, and same-domain vector type
conversions. The upstream files participate in design and specialization
provenance without appearing as user source inputs. Project
redeclaration of a compiler-supplied package is rejected. Bundled floating
packages remain inactive until their following Batch 120 stage gains positive,
negative, elaboration, and runtime evidence; retention of an upstream
declaration name alone is not a claim that its profile is executable.

The reviewed logic-utility stage additionally covers scalar/vector
`to_bit`/`to_bitvector`, bit-to-standard-logic promotion, `to_01`, `to_x01`,
`to_x01z`, `to_ux01`, and `is_x`, including static xmap selection and all nine
input states. Static packed inputs up to 64 bits support exact binary, octal,
and hexadecimal string conversion. Dynamic string conversion and unknown
octal/hex digits remain outside the bounded profile and receive a targeted
diagnostic. Explicit `ieee.std_logic_textio` use loads its pinned alias
declaration after `std_logic_1164`; the existing bounded TextIO engine remains
the execution path for supported read/write profiles.

Explicit `ieee.numeric_std` and `ieee.numeric_bit` use clauses likewise load
their checksum-pinned declarations and bodies; `numeric_std` loads
`std_logic_1164` first. The profiles cover every positive SimIR-representable
constrained signed and unsigned vector width, with `numeric_bit` selecting a two-state element
domain and `numeric_std` retaining nine-state values. Equal-width arithmetic,
comparison, absolute value, shifts and rotates share the common packed
execution kernels. `to_signed`, `to_unsigned`, `resize`, and `to_integer`
accept arbitrary representable constrained vector widths. `to_integer` checks
the complete operand for unknown states and value fit in the predefined integer
range rather than rejecting by operand width. Direct equal-width signed/
unsigned type conversions and packed value generics preserve arbitrary-width
bits. Null arrays, unbounded result sizes, arbitrary overload profiles, and the
remaining package utilities are outside this reviewed stage.

Explicit `ieee.fixed_pkg` or `ieee.fixed_generic_pkg` use activates the pinned
`std_logic_1164`, `numeric_std`, `math_real`, `fixed_float_types`, and fixed
package sources in dependency order. The default package profile supports every
positive SimIR-representable descending constrained `ufixed`/`sfixed` width.
Locally static integer conversion aligns to an arbitrary declared binary point
and saturates without host-word masks; equal-range addition, subtraction,
comparison, and slices retain exact packed semantics. `resize` supports
arbitrary-width scale-preserving signed/unsigned resizing and nearest-rounded
unsigned fractional narrowing. Ascending fixed ranges, dynamic integer conversion, signed
fractional rounding, custom generic package profiles, wrap overflow, and the
remaining fixed arithmetic/utilities are outside this reviewed slice and
receive targeted diagnostics.

Explicit `ieee.float_pkg` or `ieee.float_generic_pkg` use extends that chain
through the checksum-pinned floating declaration/body and default package
instance. The bounded default profile is `float(8 downto -23)`/binary32.
Locally static integer conversion, default binary32 rounding, named add,
subtract, multiply, divide, square-root, comparison, integer/raw-vector
conversion, finite/NaN/unordered/sign classification, and exact signed-zero,
infinity, and NaN constructors execute through constant SimIR values in both
engines. Dynamic floating objects as operation operands, binary64/binary128 or
custom generic widths, real conversion, nondefault rounding/denormal policies,
and the remaining package utilities are outside this reviewed profile.

All reviewed packages may be collected in a reusable project context. Direct
and context-expanded `use` clauses activate the complete standard dependency
chain before user units, and fully qualified intrinsic calls retain their
package provenance through specialization and overload dispatch. Simultaneous
qualified `numeric_bit` and `numeric_std` types remain independently two- and
nine-state; fixed and floating default generic-package instances coexist with
their transitive logic, numeric, math, and utility dependencies. No host VHDL
package installation participates in analysis.

The VITAL dependency baseline includes transaction-aware
`'last_active`/`'quiet`/`'transaction`, time-qualified `'stable`, typed
`'delayed`, and per-driver `'driving`/`'driving_value`. Explicit or
context-expanded `ieee.vital_timing`/`ieee.vital_primitives` use now activates
clean-room compiler-supplied interfaces and exact transition, TIME-delay, map,
fixed-vector, and truth-table metadata. Zero/default constants and constrained
composite generics retain full values and cache identity.
`VitalExtendToFillDelay`, `VitalCalcDelay`, maps, BUF/INV/IDENT, tri-state
gates, arbitrary-width reductions, fixed 2/3/4 gates, MUX/MUX2/4/8,
DECODER/2/4/8, and both static `VitalTruthTable` result profiles execute in
the interpreter and LLVM O0/O2, including wide/null vectors, weak/unknown
states, pessimistic selection, artifact phases, callbacks, debugging, and VCD.
Dynamic truth/state tables are rejected. All scalar/vector setup/hold,
recovery/removal, period/pulse, in-phase skew, and out-of-phase skew profiles
execute with persistent check state, exact edge symbols, delayed sampling,
direction enables, Trigger deadlines, deterministic violation/report controls,
and cataloged static-profile diagnostics. All four `VitalStateTable` procedures
execute with first-row priority, previous-input transitions, present/next state,
unknown/no-match and retention behavior, scalar/vector results, zero state
count, null input expressions, and ascending/descending vectors. The public
path-record/array families, scalar signal delay, scalar/01/01Z wire delays, and
single/01/01Z path delays now execute with static choices and null ranges,
shortest remaining-path selection, custom output maps, default-delay controls,
fast/negative preemption, and distinct `OnEvent`, `OnDetect`, `VitalInertial`,
and `VitalTransport` pulse behavior. Per-call glitch state, X/report/severity
controls, interpreter/LLVM O0/O2/debug execution, cold/warm cache reuse,
relocatable artifacts, callbacks, and VCD use the common scheduler. VITAL
memory declarations, arbitrary-depth sparse storage, text/binary initialization,
word/subword action tables, port contention, violations, vector timing checks,
and scalar/vector memory path initialization/selection/scheduling now share the
same interpreter/LLVM state model. Cross, parallel, and subword arcs cover all
single/01/01Z/01ZX delay shapes, retain corruption, output maps, conditions,
port gating, and checked time arithmetic. Static load contents survive runtime
state, object/design artifacts, and relocation independently of the source
file. Representative configured vendor-style cell and memory models accept
VITAL_LEVEL metadata, timing generics, extended identifiers, pragmas, and null
path idioms without proprietary-name handling. SDF parsing, resolution and
portable persistence and governed VHDL/VITAL timing application are current.

### SystemVerilog arbitrary-width packed values in v2

Batch 151 replaces the former general 64-bit SystemVerilog constant/value
ceiling with a governed `PackedLogic4` representation. Parameters,
localparams, generated constants, enum values, packed structs and unions,
signals, variables, ports, interface/modport paths, supported multiple roots,
and signed mixed-language vector adapters retain every declared bit. Constant
arithmetic, logical and bitwise operators, comparisons, shifts, streaming,
reductions, selectors, patterns, casts, and type/object queries use checked
width and work budgets; materialized widths above 16,777,216 bits reject before
allocation.

Nested anonymous packed structs, unequal-width packed unions, tagged packed
unions, anonymous/default-base enums, recursive member initializers, and
nominal assignment/parameter/port/callable/equality/cast rules share one exact
layout and type identity. Supported functions, tasks, methods, recursion,
automatic/static locals, ref/inout/output copy-out, delayed suspension, class
properties, and process/object lifetime preserve arbitrary-width values.

Debugger show/deposit/force/release, callbacks, owning snapshots, VCD/class
traces, the public C API, binary `$fread`, and packed memory-file operations
retain exact wide values. Owning `.fsimobj`, standalone `.fsimdesign`, mapped
and relocated `.fsimlib`, class/constraint HIR, and native-cache identities
retain arbitrary-width enum values and aggregate profiles. The 137-bit binary
file fixture is a fully compiled one-process LLVM O0/O2 service-boundary test
with cold/warm cache evidence; other unsupported native value operations use
the documented per-process interpreter fallback under the same scheduler.

Limits that remain operation-specific are intentional: formatted input scan
targets and runtime-selected part widths remain 1 through 64 bits, runtime
streaming requires a locally constant slice/result within its documented
compiled representation, and nonintegral or unmaterialized container forms
remain deferred. Width/work/storage, malformed profile, lossy conversion,
stale schema, corrupt artifact, and oversized input failures are cataloged and
transactional.

This is prerequisite value/type infrastructure for UVM, not UVM completion.
Concurrent assertions and functional coverage are closed by Batches 154-155;
the bounded DPI-C boundary is closed by Batch 156 and the governed
[VPI boundary](systemverilog-vpi.md) by Batch 157. UVM library/runtime work
retains its locked later-batch ownership.
Program, clocking, and interface closure is complete in Batch 153.

### SystemVerilog concurrent assertions in v2

The v2 frontend owns `sequence`, `property`, and `checker` declarations with
formal arguments, leading local variables, declaration clocks, `disable iff`,
resolved source references, and exact token/span provenance. Typed sequence
ownership includes delays and ranges, fusion, repetition, `intersect`,
`throughout`, `within`, `first_match`, and `.matched`/`.triggered`; typed
property ownership includes implication, delays, until/nexttime families,
recurrence, strength wrappers, and synchronous/asynchronous accept/reject
aborts. Concurrent assert, assume, cover, and restrict directives retain region
policy, stable names, action blocks, controls, semantic observer descriptors,
and deterministic coverage slots.

The executable slice accepts inline packed predicates and named property or
sequence value profiles with positional, named, and default actuals. Integral
property/sequence locals are exact attempt-owned storage: initializers run once
per forked attempt, and `first_match` match items execute ordered blocking,
compound, increment/decrement, or subroutine-call actions only when the scalar
or governed fixed/ranged two-element sequence completes. One direct
design-unit clock object may carry an optional edge. The resulting ordinary
source-spanned assertion processes share the existing debugger and report path.
Public per-instance coverage and pass/failure/disabled sample events feed
callbacks and trace backends identically across interpreter, LLVM O0/O2,
multiple roots, standalone artifacts, relocation, and warm native caches.
Assertion on/off/kill, pass/failure action, vacuity, and constant
`$assertcontrol` policies execute through the same engine-neutral path.

Invalid assertion value profiles, nonintegral local types or initializers,
match-item targets outside attempt locals, predicates outside the executable
packed-expression subset, and compound clock events reject with stable
diagnostics. Directive and local packed widths have no language-count or
host-word ceiling; governed work/storage boundaries remain explicit resource
policy. Richer temporal forms outside the executable subset remain exact
source-owned semantic HIR and are diagnosed rather than silently omitted.

### SystemVerilog functional coverage in v2

Design units and classes own SystemVerilog-2017 covergroups with constructor
formals, event or `with function sample` profiles, instance/type options,
coverpoints, crosses, exact source provenance, and stable specialization and
runtime identities. The bounded executable slice supports scalar, inclusive
range, wildcard, sized/unsized array, automatic, default, ignored, illegal, and
transition bins; deterministic guards and overlap handling; automatic cross
products; and explicit cross bins using `binsof`, complement, Boolean
composition, scalar/ranged `intersect` selections, and `with` predicates with
optional `matches(n)` or `matches($)` cardinality over governed exact candidate
domains. Coverpoint-bin `with` filters are applied before array-bin
distribution and retain arbitrary-width signed value and X/Z planes.

Weights, goals, `at_least`, `per_instance`, and `merge_instances` use exact
basis-point percentages with instance-over-type precedence. Explicit,
event-driven, and procedural sampling share one transactional scheduler and
ordered pre-sample, hit/illegal/cross, and post-sample callbacks. Structured
and deterministic text reports expose type, instance, coverpoint, cross, bin,
hit, exclusion, illegal, threshold, goal, percentage, and source state.
Debugger snapshots and traces add multiple roots, canonical aliases,
VCD-compatible values, and exact time/delta coordinates.

Coverage declarations and live hit/progress/report/observation state survive
`.fsimobj`, standalone `.fsimdesign`, mapped-library relocation, multiple
roots, and cold/warm LLVM O0/O2 reuse. Static declaration, aggregate-bin,
cross-product, and transition-work limits plus transactional input and
persistent-state limits reject before partial mutation. The supported formal
and sampled value model is bounded integral data; real/string/chandle/event/
void formals and unrestricted coverage-driven randomization remain outside
this slice.

### SystemVerilog class foundation in v2

The current v2 slice owns and resolves compilation-unit, package, module,
interface, and nested class declarations. It supports forward typedefs,
value/type parameters, parameterized bases, properties with visibility and
static/const/random qualifiers, constructors, functions, tasks, extern and
pure-virtual prototypes, out-of-block definitions, executable constraints in
canonical typed HIR, single inheritance, interface implementation, hiding, checked overrides,
covariant class-handle returns, and stable virtual dispatch slots.

Executable support includes opaque nullable/generation-safe handles,
base-to-derived construction, property access, assignment/equality and checked
casts, instance/static methods, automatic frames, recursion guards, task
suspension, one static store across multiple roots and import aliases, and
bounded handle elements in fixed/dynamic arrays, queues, associative arrays,
unpacked aggregates, and class properties. Packed properties participate in
callbacks and debugger reads, and class state/provenance survives portable
objects, standalone designs, mapped libraries, relocation, and native-cache
reuse. Resource rejection is based on caller budgets and checked materialized
storage, not an arbitrary class/container element limit.

Source-executable class expressions include `new`, `null`, assignment,
equality, `$cast`, instance and static property selection, constructors,
ordinary/static/nonvirtual/explicit-base/virtual functions, and suspending
tasks. Instance and static class functions preserve packed and mutable-string
input, output and inout actuals through the same ordered copy-in/copy-out
contract; source-evaluated automatic and static string locals retain exact
bytes without a fixed string-value width. Class handles pass through module
functions/tasks, generated recursive
hierarchy, multiple roots, and typed fixed/dynamic/queue/associative
containers. Interpreter, LLVM O0/O2 service boundaries, debugger inspection,
packed callbacks/VCD snapshots, portable artifacts, relocation, and cold/warm
native caches share the same canonical identities and behavior.

The implemented randomization slice includes `rand` and `randc`, per-object
property `rand_mode` and block `constraint_mode`, object `randomize` with an
optional property list, scope `std::randomize`, pre/post callbacks, inheritance
and constraint-block override composition, exact public/protected/local
access, deterministic per-root/object/property/call streams, and transactional
failure. Source `randomize with { ... }` blocks retain portable expression
templates rather than being discarded; class and scope calls bind their names
to exact solver variables at execution and preserve arbitrary-width constants,
solve ordering, implication, distributions, `inside`, soft preferences, and
structured conditionals through design artifacts and native-cache identity.
The standard 32-bit random-distribution functions `$dist_uniform`,
`$dist_normal`, `$dist_exponential`, `$dist_poisson`, `$dist_chi_square`,
`$dist_t`, and `$dist_erlang` are also executable. Their first argument is a
writable packed integer seed of at least 32 bits; each call writes back the
standard updated seed and returns the standard signed 32-bit result. The
floating sampler constructs its fraction from the low 23 bits of the updated
seed, so equal starting seeds reproduce the same sequence across interpreter
and LLVM execution. Invalid positive-parameter requirements return zero,
preserve the seed, and emit a source-located warning; X/Z arguments do the
same. Uniform calls with equal or reversed bounds return the first bound
without consuming the seed. A distribution call may consume at most one
million underlying draws; exceeding that work ceiling returns zero, restores
the input seed, and warns without publishing a partial transaction.
The standard `$system` service accepts zero or one command string and can be
used as either a task or a function. It executes as a serialized host boundary;
function use receives the raw signed 32-bit return from C `system()`, task use
discards that value, and the no-argument form preserves `system(NULL)` rather
than substituting an empty command. `Simulation` installs the native C executor
by default and exposes an overridable hook so an embedding can intercept or
disable process invocation without changing HDL or compiled semantics.
The legacy stochastic-analysis family `$q_initialize`, `$q_add`, `$q_remove`,
`$q_full`, and `$q_exam` is also executable. Queue IDs name simulation-owned
FIFO or LIFO state, capacity and duplicate checks return the standard status
codes, and length/interarrival/occupancy/wait statistics use deterministic
simulation ticks. All arguments and results retain the standard signed 32-bit
integer profile across interpreter, LLVM, and runtime artifacts. Queue-object
and stored-entry allocation shares the explicit simulation-owned container
storage budget; exhaustion reports standard status 7 rather than imposing a
language-level queue length limit.
All sixteen programmable-logic-array tasks are executable: synchronous and
asynchronous AND, NAND, OR, and NOR over both array and plane personality
formats. The personality is an ascending one-dimensional fixed packed memory
whose element width matches the input terms and whose depth matches the output
terms. Packed inputs, outputs, and words are dynamically sized, including
widths above 64 bits. Asynchronous forms update without delay whenever an input
term or any personality word changes; synchronous forms update only when
called. Interpreter and LLVM use the same evaluator and four-state rules.
The IEEE four-state VCD control family is executable from Verilog-2005 and
SystemVerilog: `$dumpfile`, `$dumpvars`, `$dumpoff`, `$dumpon`, `$dumpall`,
`$dumplimit`, and `$dumpflush`. `$dumpvars` supports whole-design dumping or a
level plus module/variable selection list, starts at the end of its simulation
time unit, and requires all invocations to share that time. Suspension and
resumption emit standard unknown/current checkpoints; `$dumpall` emits an
unconditional current-value checkpoint, the default path is `dump.vcd`, and a
byte limit terminates dumping with a VCD comment. Paths remain sandboxed below
the project file root and packed values retain their complete declared width.
Each Verilog and SystemVerilog object, in a `$dumpvars` file and a `--trace`
VCD file alike, is declared with its var_type (IEEE 1800-2023 21.7.2.1): a net
with its net type (`wire`, `tri`, `wand`, `supply0`, ...; a `uwire` as
`wire`), an input or inout port as a net, a `time`, `real`, `shortreal` or
`realtime` variable as `time`, `real` or `realtime`, an `integer`, `int`,
`shortint`, `longint` or `byte` variable as `integer`, and any other variable
as `reg`. A `--trace` FST file declares each object with the FST var type of
the same kind; VHDL objects stay `wire` in both formats (IEEE 1076-2019 gives
no VCD mapping).
The companion extended-VCD family is also executable: `$dumpports`,
`$dumpportsoff`, `$dumpportson`, `$dumpportsall`, `$dumpportslimit`, and
`$dumpportsflush`. Each `$dumpports` call owns one unique file and one or more
unique module scopes, includes only ports declared directly by those scopes,
and begins at the end of the common invocation time. Extended node declarations
preserve packed indices; value records preserve complete arbitrary-width port
states, input/output direction codes, and resolved zero/one strengths. Optional
filenames address one file or all files as specified by the standard, and every
closed file records its exact final simulation time with `$vcdclose`.
The finite-domain solver supports integral, packed four-state, enum,
handle, and materialized container-element variables; equality, relational,
arithmetic, bitwise, logical, unary, and conditional expressions; `soft`,
`inside`, `dist :=`, `dist :/`, implication, structured blocks, `foreach`, and
solve-before ordering. Width/sign conversion and unknown predicate behavior
are explicit. Exact-domain `randc` cycles, modes, seeds, revisions, solver
provenance, callbacks, debugger/trace state, portable objects, standalone
designs, relocated mapped libraries, and native-cache identities share one
checked representation.

Randomization is intentionally resource-governed: callers supply
variable, aggregate-domain, search-step, elapsed-work, heap, and cycle-storage
budgets. Packed values and constraint constants have no host-word language
limit; the public SimIR width field remains the explicit physical
representation boundary, and finite exact-domain expansion may report governed
resource exhaustion independently of declared width. Nonintegral random
variables, unmaterialized/unbounded containers, arbitrary user-defined solver
functions, and coverage-driven solving remain outside this slice. Scope
randomization executes through the common validated solver service while its
full portable operation participates in artifacts and native-cache identity.
This is executable class randomization, not full UVM
closure; UVM library/runtime behavior remains for subsequent v2 batches.
Batches 156-158 close the governed DPI-C, VPI, and VHPI boundaries. Batch 155
closes the bounded covergroup surface described above.

### SystemVerilog scalar, Unicode string, and foreign-handle closure in v2

The executable scalar family now distinguishes `shortreal`, `real`,
`realtime`, `time`, and `chandle` in declarations, typedefs, parameters,
package constants, nets/variables, ports, interface and module callables,
class members, aggregates, and supported containers. Canonical decimal/time
literals retain enough payload to perform deterministic contextual conversion.
Dependent constants, imports, overrides, generated declarations, static and
automatic callable locals, copy-in/copy-out, recursive composite profiles, and
independently specialized roots preserve exact scalar kind and payload.

Binary32/binary64 arithmetic, exact time ticks, comparisons, casts,
classification, explicit rounding, locale-independent formatting/scanning,
typed scheduling, and `$time`/`$stime`/`$realtime` execute through common
checked services. Interpreter and LLVM O0/O2 agree on canonical payloads,
signal transport, callbacks, debugger show/deposit/force/release, snapshots,
and VCD real versus exact-vector declarations. A `real`, `shortreal` or
`realtime` holds every IEEE 754 value, infinities and NaN included, and a real
converts to `shortreal` as IEEE 754 converts it, a finite value beyond its
range becoming an infinity (IEEE 1800-2023 6.12). Overflow, nonfinite
conversion to `time`, unsupported operators, and resource failures are
transactional.

`chandle` supports null and simulation-owned opaque identities, equality and
inequality, exact same-kind transport, debugger inspection/mutation, callbacks,
and tracing. Generation checks reject stale or foreign handles, cleanup is
one-shot, and registry state never serializes a host pointer. Non-null text or
binary input and numeric/arithmetic uses remain checked errors. DPI-C, VPI,
and VHPI connect standardized external ownership in Batches 156-158.

Mutable strings index Unicode scalar values through strict UTF-8. The standard
length, iteration, indexing, slicing, replacement, case, comparison,
substring, integer-conversion, and real-conversion methods share bounded,
transactional storage. Scalar text and binary file I/O covers the supported
real/time/string/null-chandle values with descriptor and partial-conversion
rollback. Cross-language strings, unrestricted host paths, standard descriptor
aliases remain deferred. Batch 152 adds strict-
UTF-8 string associative indices and process-owned multichannel descriptor bits
for the supported bounded operations.

Owning-unit schema 8, portable-library schema 5, design-state artifacts,
relocated mapped libraries, and native-cache identities preserve these types
and values. Malformed scalar enumerations, schema/checksum damage, producer-
absolute provenance, and partial payloads are rejected before publication.
This scalar closure is prerequisite infrastructure, not UVM completion:
arbitrary-width packed values and residual aggregate/procedural work close in
Batches 151-152, SVA/coverage close in Batches 154-155, foreign interfaces are
owned by Batches 156-158, and UVM 1.2/UVM 2020-3.1 by Batches 159-162.

### SystemVerilog unpacked data, file, and procedural closure in v2

Batch 152 makes remaining-rank multidimensional prefix selections, range and
indexed slices, overlapping snapshot copies, compatible callable returns and
copy-out, recursive unpacked struct/union values, nested assignment patterns,
string-element containers, and canonical string-index associative arrays
executable. Supported recursive fixed profiles cross VHDL/SystemVerilog ports
with explicit direction and shape checks. Multichannel output and bounded
multidimensional, string, and recursively packable aggregate memory-file I/O
stage complete results before publication.

Runtime packed, `time`, `real`, `shortreal`, and `realtime` delay values are
normalized and rounded at execution. Edge-qualified packed expressions may be
mixed with direct signals in event lists, and runtime-selected force/release
bit targets preserve underlying drivers. Nonlocal and selected ref actuals are
captured once across suspension; nested packed/string/container static locals
initialize once, and static tasks may suspend sequentially. Re-entered fork
sites own simultaneous children and generation-safe `process` handles with
checked self/status/completed/await/kill/suspend/resume,
`get_randstate`/`set_randstate`, and `srandom` operations.

Contextual typed mailboxes and counting semaphores provide bounded FIFO
blocking/nonblocking operations and fair wakeup. Named-event waiters retain
stable process order, and no-argument container `shuffle()` consumes the
deterministic process random stream identically in interpreter and compiled
execution. Cancelable scheduler work is owner-checked, invalidates on every
terminal path, and remains resumable after a propagating callback failure.
Runtime-state schema 16, native-object schema 87, portable objects/designs,
relocated mapped libraries, debugger/callback/VCD surfaces, and cold/warm LLVM
O0/O2 cache execution preserve this completed substrate.

This is governed procedural infrastructure, not complete SystemVerilog/UVM.
Batch 153 supersedes this slice's program, clocking-block, and interface
exclusions, and Batches 154-155 close their bounded SVA/coverage surfaces.
Foreign interfaces and UVM retain their locked later-batch ownership;
unrestricted allocation, standard descriptor aliases, and ordering `with`
clauses on `shuffle()` remain outside this slice.

### SystemVerilog program, clocking, and interface closure in v2

Batch 153 makes `program` a distinct design-unit kind throughout parsing,
semantic HIR, root selection, specialization, hierarchy, artifacts, and debug
identity. Program processes execute in the reactive scheduler region after
active/inactive/update and observed work and before re-inactive, re-update,
and postponed observation. Initial, timed, event, sensitivity, delta, and fork
resumes retain that ownership. A program `#0` resume uses re-inactive in the
same time slot and program nonblocking updates use re-update; module and
program final blocks execute exactly once in deterministic active/reactive
order.

Clocking blocks retain their event, default and per-signal input/output skews,
edge qualifiers, `#1step`, time delays, aliases, and declared directions on
modules, interfaces, and programs. Input members sample into owned storage in
the observed region after ordinary updates; output members project checked
delayed requests to their driven signals. A declared default clock lowers
procedural `##` controls to repeated clock-event occurrences in the owning
process region. Modports may expose the clocking block while
preserving its event and sampled/driven member views through recursive module
boundaries.

Virtual-interface variables and class properties retain the concrete
interface type, parameter actuals, and optional modport restriction. Static
interface-array elements and recursively forwarded generic or restricted
ports preserve a deterministic nonzero pointer-free identity. Repeated views
of one specialization compare equal, distinct elements or specializations
compare unequal, and a restricted actual cannot widen through a generic port
or rebind to another modport.

Batch 186 Change 12 makes the source side of virtual-interface assignment
explicit across retained and 2023 profiles. Declaration initialization and
procedural blocking assignment accept null, a same-specialization virtual
interface, or a scalar/statically selected same-specialization interface
instance. An unrestricted source may narrow to a selected modport; a selected
source cannot widen or select another view. Default, positional, and named
parameter spellings are compared through their canonical elaborated values,
and direct instance sources lower to ordinary pointer-free 64-bit constants
without adding a scheduler or native-code boundary.

Batch 186 Change 13 completes design-unit package-header imports and makes
wildcard visibility reference-sensitive. Header imports are available before
parameter and port declarations; an import without either following surface
is rejected. A wildcard name remains only potentially visible until a later
reference needs it, so an unused collision is harmless and a direct local
declaration takes precedence. Explicit imports remain immediately visible and
conflict with a same-scope declaration. Transitive selective, package-wide,
and all-import re-exports preserve their originating declaration identity, so
the same declaration may legally arrive through more than one package path.
Constants, types, lets, functions, tasks, ordinary classes, and interface
classes share the completed export validation and dependency closure.

Batch 186 Change 14 makes generate naming and selected declaration ownership
scope-correct. One ordinal is consumed per construct, alternatives share an
implicit `genblk` name, direct nested conditional generates do not add a
synthetic hierarchy level, nested scopes restart numbering, and declaration or
future-label collisions are avoided deterministically. Generated ordinary and
SystemVerilog-2023 interface classes are retained, but only a selected branch
is resolved and specialized; invalid classes in inactive branches remain
inert. Selected classes cross the elaboration boundary into the existing class
runtime, HIR, VPI, artifact, and cache surfaces. Repeated genvar cycles are
rejected even when the iteration changes on its first step.

Interpreter and cold/warm LLVM O0/O2 execution agree on program scheduling,
clock samples, direct and forwarded virtual handles, callbacks, debugger
identity, and VCD. Owning `.fsimobj`, standalone `.fsimdesign`, relocated
artifacts, and native-cache reuse preserve the same state. Owning-unit schema
10, portable-library schema 7, runtime-state schema 17, semantic-state schema
2, DesignIR-state schema 2, and class-state schema 7 reject future or corrupt
payloads before publication.

### Older Verilog and SystemVerilog service profiles in v2

Explicit Verilog-1995, Verilog-2001, Verilog-2001-noconfig and
SystemVerilog-2005/2009/2012 selections retain their own predefined system
task/function environment. Verilog-1995 keeps legacy display, monitoring,
single-argument `$fopen`, memory-read, random and time services. Verilog-2001
adds the bounded descriptor-input/positioning, plusarg, memory-write,
format-to-variable and signed-conversion families, including the
two-argument `$fopen` signature; Verilog-2005 adds `$clog2` and the supported
mathematical family. SystemVerilog-2005 adds severity, sampled-value,
coverage, packed/array introspection, string formatting, host-command and
unsigned-random services. Global-clock sampled functions and extended
assertion controls begin in SystemVerilog-2009.

The parser records exact 32/64-bit integer, one-bit predicate, real, time and
string result profiles before elaboration. Display/write operations remain in
the active region while strobe/monitor operations retain postponed scheduling;
severity and assertion-control identities lower unchanged. A later-only
service or signature produces `FSIM-SV-PARSE-350` at the owning system name.
Compatibility switches do not widen this service set or authorize a later
signature.

### Older DPI and VPI profiles in v2

DPI import/export declarations begin in SystemVerilog-2005. Each declaration
retains the selected standard revision; a Verilog selection rejects the DPI
surface with `FSIM-SV-PARSE-351` even when `import` or `export` is otherwise an
ordinary identifier in that keyword profile.

Published VPI objects retain the exact Verilog-1995, Verilog-2001,
Verilog-2001-noconfig, Verilog-2005, SystemVerilog-2005, SystemVerilog-2009,
SystemVerilog-2012 or SystemVerilog-2017 identity of their owning unit.
SystemVerilog-only packages, interfaces, programs, classes, class properties,
assertions and descriptors cannot be registered under a Verilog identity.
The original numeric identities for Verilog-2005 and SystemVerilog-2017 remain
zero and one, respectively, so the expanded profile enum is append-only for
existing ABI consumers. Exact packed widths, four-state values, hierarchy
ownership, traversal order and callback behavior are unchanged. Compatibility
switches do not manufacture a later DPI or VPI surface.

### Older-mode compatibility defaults in v2

The seven explicit Verilog/SystemVerilog compatibility switches are an
independent, canonical dimension of the selected standard. Input aliases and
order reduce to the fixed `keyword-profile`, `implicit-net`, `port-connection`,
`sizing`, `lifetime`, `scheduler-assertion`, `configuration` order; `none`
remains distinct. The exact profile enters preprocessing, parsing,
analyzed-unit provenance and every project, semantic-dependency, specialization
and native-cache identity.

`keyword-profile` selects only the documented legacy keyword environment:
Verilog-2005 uses the Verilog-2001 set, and SystemVerilog-2009/2012/2017 use the
SystemVerilog-2005 set. `configuration` restores the optional Verilog-2001
configuration keywords only for the explicit Verilog-2001-noconfig revision.
The remaining switches name the established implicit-wire, omitted-port,
parameter/expression-sizing, static-lifetime and active/postponed assertion
scheduler compatibility defaults. They are provenance-bearing semantic choices
and do not change the selected grammar or system-service revision.

Compatibility switches compose by the fixed canonical order. A preprocessed
token stream retains the same selected revision and exact profile at parser
entry; a 257-bit declaration remains exact. Unknown switches and cross-family
standards are rejected: on the command line with `FSIM-CLI-0001`, and in a
`compile.*` configuration key with `FSIM-TCL-CFG-001` when the script runs. Even the complete
profile cannot admit a later `nettype` declaration, DPI surface, system service
or VPI object. The selected revision remains the upper language boundary.

Analyzed libraries and portable artifacts retain that boundary per source and
owning unit rather than inferring it from a language-wide default. Library
format 3 and portable schema 10 index the exact standard and compatibility
profile beside each source checksum and unit payload; owning-unit schema 27
retains the same identity inside modules, UDPs, classes, nested classes and
methods. Object format 5 binds the ordered source/include digests and unit
profiles into its compilation digest. Design format 8 adds an ordered,
duplicate-free Verilog/SystemVerilog semantic-unit profile table matched to its
object provenance. Loading rejects omitted, stale, reordered, duplicated or
profile-incompatible records before publishing the restored semantic design.
Mapped libraries reconstruct distinct source settings for every retained
standard/profile pair, including source-hidden portable units, so consumer
cache identity cannot collapse two analyzed profiles.

The same exact identities survive execution boundaries. Each of the six older
Verilog/SystemVerilog modes runs the complete canonical seven-switch profile
through interpreter and LLVM O0/O2 while crossing VHDL-2008 and native SystemC
instances. A separate SystemVerilog-2017 `none`-profile root executes in the
same design without inheriting the older root's revision or switches. Exact
137-bit four-state values, including X and Z planes, survive both language
crossings and a Verilog specify path; VHDL PSL observation, one-nanosecond
scheduling, debugger values and VCD changes remain identical between engines.
Revision-distinct specialization keys prevent native-cache sharing across the
six profiles. Existing mixed-conversion and hierarchy/configuration evidence
continues to cover signed and unsigned extension, two-/four-state conversion,
Boolean/integer adapters, configuration and bind selection.

Public Batch 167 provenance joins every elaborated Verilog/SystemVerilog scope
to its owning semantic unit and source, canonical revision and compatibility
profile. The C++ simulation API, append-only C object and safe-point records,
Tcl `fsim::get_provenance`, debugger `provenance`, VPI type metadata and VCD
comments expose the same identity. Descendant objects inherit their owning
scope identity; cache keys, compiler objects and other implementation details
remain absent from hierarchy discovery. Partial VPI provenance is rejected.

That public identity remains stable across the durable Batch 167 boundaries.
Direct object builds, standalone design reload, interpreter and LLVM execution,
cold/warm native caches, checkpoint serialization/replay and relocation report
the same semantic unit/source IDs, canonical revision and compatibility
profile after the original source and producer object paths are unavailable.
The six-mode artifact matrix covers Verilog-1995, Verilog-2001,
Verilog-2001-noconfig and SystemVerilog-2005/2009/2012 with an explicit
`sizing` profile; a separate exact-width path retains 137-bit X/Z and signed
values through the same boundaries and filtered VCD comments. Omitted, partial
or object-inconsistent unit provenance rejects before a restored design is
published.

The authoritative Batch 167 corpora are published beside the inventories.
`verilog_systemverilog_revision_corpus.tsv` assigns every older revision one
positive parse witness, one negative witness with an exact diagnostic code and
coordinate, and anchored execution, arbitrary-width, include provenance and
artifact-mismatch evidence. The companion
`verilog_systemverilog_compatibility_corpus.tsv` assigns the same evidence
classes to each of the seven explicit switches. Its frontend witness exercises
every switch independently: each retains its exact canonical profile and a
257-bit declaration while rejecting later `nettype` grammar at
`FSIM-SV-PARSE-346` 1:31. The registered inventory gate validates row order,
diagnostic triples and every file/anchor pair so documentation-only claims
cannot replace executable evidence.

The serial `fsim.verilog-systemverilog-standard-mode-closure-matrix` composes
those corpora with frontend and application conformance, six-mode mixed
interpreter/LLVM O0/O2 execution, cold/warm caches, standalone artifacts,
relocation/checkpoint replay, public C/C++/Tcl/VPI surfaces, runtime, and the
MSVC/Windows/tool/resource contracts. It retains a stage ledger plus one
verbose log for each of 16 witnesses. Exact transcript tokens bind all six
revisions, the complete explicit profile, 137-bit X/Z values, mixed VHDL and
SystemC, hidden artifact producers, cache reuse and the governed 6-GiB,
delta-1000 and VCD-64 ceilings. A passing child exit without those transcript
tokens cannot satisfy the matrix.

### Mixed Verilog and SystemVerilog standards

Verilog and SystemVerilog units compiled under different standards mix in one
design: a Verilog-2005 module under a SystemVerilog-2023 top, a 2017 package
imported (`import p::*;`) or referenced (`p::name`) by a 2023 unit, a class
in a 2009 package extended by a 2012 class. Every unit keeps the standard it
was compiled under. A package's own members (typedefs, parameters, functions,
tasks, classes, covergroups, nettypes, `let` and DPI imports) are analyzed and
lowered under the package's standard, never the importer's, so a
SystemVerilog-2023 package function behaves as 2023 when a 2017 module calls
it. Only a differing compatibility profile (`--compatibility` switches) is
refused, with `FSIM-FE-STANDARD-003`; one source file consumed under two
standards (`FSIM-FE-STANDARD-001`) and one design-unit name analyzed under two
standards (`FSIM-FE-STANDARD-002`) remain errors. The `fsim.mixed-standard.*`
tests cover both engines.

### Verilog and SystemVerilog SDF timing application in v2

Batch 169 applies the exact SDF 2.1/3.0/4.0 representation to every selectable
Verilog/SystemVerilog frontend profile: Verilog-1995, Verilog-2001,
Verilog-2001-noconfig, Verilog-2005 and SystemVerilog-2005/2009/2012/2017.
Profile selection does not reinterpret SDF values or widen timing objects.

The supported boundary includes absolute/increment `IOPATH`, `INTERCONNECT`,
`PORT`, `MIPD`, `DEVICE`, governed transition lists, all twelve existing
specify timing-check kinds, edge/condition/notifier/negative-check behavior,
`PATHPULSE` and `RETAIN`. Effective timing has common interpreter/LLVM,
optimized/debug, project/non-project, artifact/cache/checkpoint and public-
observation evidence. CLI, Tcl, native C and source C++ controls publish one
transactional request model.

Batch 170 adds governed VHDL/VITAL backannotation and both directions of
VHDL-Verilog, VHDL-SystemVerilog and VHDL-SystemC timing paths. Structural
model governance, not proprietary naming, bounds this support. The exact
supported surface and evidence are recorded in
[`sdf.md`](sdf.md) and the
[`sdf_application_inventory.tsv`](../tests/feature_matrix/sdf_application_inventory.tsv)
ledger.

### VHDL/VITAL and mixed-language SDF application in v2

SDF 2.1/3.0/4.0 applies to VHDL 87/93/2000/2002/2008 standard cells,
primitives, state tables, memory paths and explicitly governed wrappers. Exact
Logic9 values, widths, directions, resolved drivers, time/delta/region order,
pending transactions and timing-check history survive both directions of every
VHDL-Verilog/SystemVerilog/SystemC boundary. Project, CLI, Tcl, C, C++ and
non-project controls report equivalent immutable summaries and failures.

Effective state survives object/design/mapped-library/native-cache/checkpoint
forms, source hiding and relocation. VHPI/VPI, debugger, callback, internal
trace and VCD expose bounded stable timing objects without scheduler side
effects. The exact 2,700-case owned corpus and retained-log closure are linked
from the [Batch 170 audit](v2-sdf-vital-release-audit.md).

## VCD and FST tracing in v2

Batch 171 closes deterministic FST output for the complete existing
format-neutral trace model without replacing VCD. VCD remains the default;
`.fst` extension inference or an explicit `fst` format selects the clean-room
writer. Verilog, SystemVerilog, VHDL, and SystemC roots retain canonical
hierarchy, logical library, source provenance, aliases, values, and exact
time/delta/region/sequence order through both formats.

FST supports arbitrary-width bit/logic/reg/time/chandle values, real,
shortreal, realtime, embedded-byte strings, enums, VHDL physical/time and all
nine Logic9 states. Resolved strength plus aggregate, class, container,
coverage, and assertion observations use explicit typed leaves so shape,
owner, width, and state are not lost. Project, CLI, Tcl, debugger, native C,
C++, and non-project compile/elaborate/simulate controls share one
transactional selection/lifecycle contract. Trace identity survives object,
design, mapped-library, native-cache, and checkpoint forms plus source hiding
and relocation.

The bounded reader and negative corpus cover every prefix truncation,
container/block/checksum/schema/identity/order/value failure, filesystem I/O,
and every configured resource limit. The [tracing guide](tracing.md),
[public API guide](api.md), and [Batch 171 audit](v2-fst-release-audit.md)
define the exact supported surface and evidence.

## Current v2 standards and deliberate exclusions

| Family | Selectable current profiles | Default |
|---|---|---|
| VHDL | 1987, 1993, 2000, 2002, 2008 | 2008 |
| Verilog | 1995, 2001, 2001-noconfig, 2005 | 2005 |
| SystemVerilog | 2005, 2009, 2012, 2017 | 2017 |
| UVM source set | none, UVM 1.2, IEEE 1800.2-2020-3.1 | none |
| SDF | 2.1, 3.0, 4.0 input with profile-owned timing application | file revision |
| Native model | Accellera SystemC 3.0.2 and governed SCV 2.0.1 | fixed releases |

The selected HDL revision is a semantic identity, not a parser hint. It enters
preprocessing and predefined environments, checked units, mapped libraries,
portable artifacts, native-cache keys, debugger/VPI/VHPI provenance, and trace
metadata. A later construct in an older mode receives a migration diagnostic;
compatibility switches never silently advance the selected standard.

The UVM selections admit only the governed upstream UVM 1.2 or IEEE
1800.2-2020-3.1 trees in a SystemVerilog source set. Release identity,
provenance, API surface, objects/designs, checkpoints, relocation, and cache
keys stay exact; a project cannot mix the two releases.

Current-only artifact semantics apply to every profile. A current producer may
write `.fsimobj`, `.fsimdesign`, `.fsimlib`, `.fsimscobj`, `.fsimscplugin`,
checkpoint, cache, and trace state. Unsupported older or future format/schema,
runtime ABI, language profile, UVM release, native producer, checksum, or
dependency identities reject before partial publication. Regenerate from
source instead of editing metadata or relying on a development-era reader.

Deliberate exclusions include VHDL-AMS and post-2008/VHDL-2019 language
features, Verilog revisions after 2005, SystemVerilog revisions after 2017,
legacy TF/ACC and proprietary simulator extensions, UVM releases outside the
two governed trees, and SDF/vendor behavior outside the inventories linked
above. The bounded embedded PSL, SVA, coverage, DPI, VPI, VHPI, VITAL, UVM,
SystemC/TLM/SCV, and artifact surfaces documented here are current features,
not deferred v1 goals. Unsupported forms remain cataloged failures.

The old fsim SystemC facade, custom kernel, coroutine backend and proxy-based
HDL composition are removed. Current native models use official Accellera
3.0.2, the ABI-4 bridge, and the sole stable `fsim_plugin_init_v1` entry point.
See [the SystemC guide](systemc-subset.md) and
[SCV closure audit](v2-scv-release-audit.md).

## Release evidence

The feature matrices map supported boundaries to positive, negative,
elaboration, execution, artifact, cache, debug, trace, resource, and platform
owners. Local Linux Debug/Release and sanitizer evidence is complete. Pinned
Windows LLVM-MinGW execution remains a platform-specific post-push gate; no
Windows threshold or compatibility result may be inferred from Linux evidence.
The frozen
[`v2-support-matrix.tsv`](../packaging/v2-support-matrix.tsv),
[`v2_qualification_inventory.tsv`](../tests/feature_matrix/v2_qualification_inventory.tsv)
and [`v2-release-record.txt`](../packaging/v2-release-record.txt) are the
machine-checked release dispositions.
