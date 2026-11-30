// fsim-expect: FSIM-SV-CLASS-SPEC-012 once
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 8.26.6: a class inherits an interface class through two
// paths only as one specialization: ConflictBase #(logic) and
// ConflictBase #(bit) are distinct.
// (Vivado xsim 2025.2.1 accepts the diamond; fsim keeps one specialization
// per inherited interface class.)
interface class ConflictBase #(type T = logic);
endclass
interface class FourStateBranch extends ConflictBase #(logic);
endclass
interface class TwoStateBranch extends ConflictBase #(bit);
endclass
interface class ConflictingDiamond
    extends FourStateBranch, TwoStateBranch;
endclass
module top;
endmodule
