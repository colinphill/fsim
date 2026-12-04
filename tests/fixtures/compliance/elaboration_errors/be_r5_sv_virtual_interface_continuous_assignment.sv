// fsim-expect: FSIM-ELAB-SVIFACE-013 top=top
// fsim-expect-text: cannot be used in a continuous assignment (IEEE 1800-2023 25.9)
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 25.9: the components of the interface instance a virtual
// interface designates "can only be used in procedural statements; they
// cannot be used in continuous assignments". Each assignment below uses one:
// a member read and written through a handle, one through an element of an
// array of handles, one through a handle a class object holds, and a
// function called through a handle (gate BE R5; fsim ran the read, object
// and call forms before). Vivado xsim 2025.2.1 rejects all but the call
// (VRFC 10-10008, 10-9626, 10-3141); it runs `assign x5 = vif.f();`,
// recorded as X-BE-R5-VICONT.
interface bus_if;
  logic [3:0] d;
  function logic [3:0] f();
    return d;
  endfunction
endinterface
class holder;
  virtual bus_if vif;
endclass
module top;
  bus_if b0();
  virtual bus_if vif;
  virtual bus_if vifs[2];
  holder h;
  logic [3:0] x1, x3, x4, x5;
  logic [3:0] y = 3;
  assign x1 = vif.d;
  assign vif.d = y;
  assign x3 = vifs[0].d;
  assign x4 = h.vif.d;
  assign x5 = vif.f();
endmodule
