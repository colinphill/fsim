<!-- SPDX-License-Identifier: Apache-2.0 -->
# Synopsys package declarations for VHDL-1987

These files are the sources of fsim's precompiled standard library
artifacts for the VHDL standards 1987, 1993, 2000, 2002: fsim compiles them into library
`ieee` at fsim build time. The package bodies are not compiled; the
subprograms are implemented natively and bound to these declarations.

These files are NOT the Synopsys originals. Each one is the package
declaration of the matching file of `third_party/synopsys-ieee` (the
package body that follows it in that file is cut). A generated header
names the vendored file and its SHA-256. The Synopsys copyright statement
(Copyright (c) 1990, 1991, 1992 by Synopsys, Inc.  All rights reserved.)
follows the header unchanged in every file: the files may be used and
distributed without restriction provided that the statement is not
removed and that any derivative work contains it.
They are not covered by fsim's Apache-2.0 license.
`scripts/derive_ieee_packages.py` writes the files and the
`fsim.ieee-derived-*` checks reproduce them byte for byte.

Packages of library `ieee` (`ieee/`), in analysis order: std_logic_arith, std_logic_unsigned, std_logic_signed, std_logic_misc, std_logic_textio.

`SHA256SUMS` records every VHDL file of this directory.
