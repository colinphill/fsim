// fsim-expect: FSIM-ELAB-SVIFACE-014 top=top
// fsim-expect-text: cannot be used in the sensitivity list of an always procedure
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 25.9: the components of the interface instance a virtual
// interface designates "can only be used in procedural statements; they
// cannot be used in continuous assignments or sensitivity lists". The event
// control of an always or always_ff procedure is its sensitivity list
// (9.2.2.1, 9.2.2.4): each procedure below names a component through a
// handle there (owner ruling 12-04, gate BE). The last procedure waits for
// the clocking event inside its body, a procedural statement, and is legal.
// Vivado xsim 2025.2.1 runs the edge, value and always_ff forms and rejects
// the clocking event in both positions (XSIM 43-3254, a support limit),
// recorded as X-BE-R5-VIALWAYS.
interface bus_if(input logic clk);
  logic d = 0;
  clocking cb @(posedge clk);
    input d;
  endclocking
endinterface
class holder;
  virtual bus_if vif;
endclass
module top;
  logic clk = 0;
  bus_if b0(clk);
  virtual bus_if vif = b0;
  virtual bus_if vifs[2];
  holder h;
  int n1, n2, n3, n4, n5, n6;
  always @(vif.cb) n1++;
  always @(posedge vif.clk) n2++;
  always_ff @(posedge vif.clk) n3 <= n3 + 1;
  always @(vifs[0].d) n4++;
  always @(h.vif.d) n5++;
  always begin
    @(vif.cb);
    n6++;
  end
endmodule
