// fsim-expect: FSIM-ELAB-SVIFACE-015 top=top
// fsim-expect-text: reads a component through a virtual interface, which its implicit sensitivity list would hold
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 9.2.2.2.1: always_comb and always_latch are sensitive to
// what they and the functions they call read; 25.9: a component of the
// interface instance a virtual interface designates cannot be used in a
// sensitivity list. The always_comb reads one directly, the always_latch
// through a function (owner ruling 12-04, gate BE). Vivado xsim 2025.2.1
// runs both, recorded as X-BE-R5-VIALWAYS.
interface bus_if;
  logic [3:0] d;
endinterface
module top;
  bus_if b0();
  virtual bus_if vif = b0;
  logic en = 1;
  logic [3:0] x, y;
  function automatic logic [3:0] rd();
    return vif.d;
  endfunction
  always_comb x = vif.d;
  always_latch if (en) y = rd();
endmodule
