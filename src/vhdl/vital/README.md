<!-- SPDX-License-Identifier: Apache-2.0 -->
# VITAL package declarations (IEEE Std 1076.4)

fsim's own declaration-only sources of the VITAL packages, compiled into the
precompiled `ieee` library of each VHDL edition at fsim build time:

- `1995/`: `VITAL_Timing` and `VITAL_Primitives` of IEEE Std 1076.4-1995, for
  the VHDL-1987 library;
- `2000/`: `VITAL_Timing`, `VITAL_Primitives` and `VITAL_Memory` of IEEE Std
  1076.4-2000, for the VHDL-1993, 2000, 2002, 2008 and 2019 libraries
  (owner rule 11-21).

The files are written by fsim (clean room, owner 11-21) from the interface
specification in the text of IEEE Std 1076.4-2000 (clause 13 and the prose
clauses) and IEEE Std 1076.4-1995 (prose; its packages were distributed on a
diskette, not printed). They hold the package declarations only: the same
types, subtypes, constants, attributes and subprogram interfaces (designators,
parameter classes, modes, names, order, defaults) as the standard, in fsim's
own layout and without the standard's comments. No other implementation's
VITAL sources were used.

fsim implements the subprograms natively, bound to these declarations by
identity (scripts/generate_vhdl_native_intrinsics.py); the deferred constants
`VitalDefDelay01` and `VitalDefDelay01Z` take the values the standard's
package body gives them. The standard's package bodies are the formal
definition of the semantics, against which the native implementation is
audited. `SHA256SUMS` records every file.
