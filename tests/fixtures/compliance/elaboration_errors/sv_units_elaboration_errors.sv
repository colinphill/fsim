// fsim-expect: FSIM-ELAB-SVIFACE-014 top=top_c3
// fsim-expect-text: cannot be used in the sensitivity list of an always procedure
// fsim-expect: FSIM-ELAB-SVIFACE-013 top=top_c6
// fsim-expect-text: cannot be used in a continuous assignment (IEEE 1800-2023 25.9)
// fsim-expect: FSIM-ELAB-SVA-003 top=top_c8
// fsim-expect-text: non-static class property 'p'
// fsim-expect: FSIM-ELAB-SVA-003 top=top_c10
// fsim-expect-text: non-static class property 'p'
// fsim-expect: FSIM-ELAB-SVSYNC-005 top=top_c11
// fsim-expect-text: must have a type equivalent to the mailbox type
// fsim-expect: FSIM-ELAB-SVSYNC-005 top=top_c12
// fsim-expect-text: must be assignment compatible with the mailbox type
// fsim-expect: FSIM-ELAB-SVSELECT-002 top=top_c14
// fsim-expect-text: method 'get' cannot be called: class
// fsim-expect: FSIM-ELAB-SVSELECT-002 top=top_c15
// fsim-expect-text: the result of 'fu' has no member 'nosuch'
// fsim-expect: FSIM-ELAB-HIR-001 top=top_c16
// fsim-expect-text: 'u262_x'
// SPDX-License-Identifier: Apache-2.0
// Topic file: 9 elaboration error designs, each its own case (run_elaboration_error.cmake).

// ==== be_r5_sv_virtual_interface_always_event_control ====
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
interface bus_if_c1(input logic clk);
  logic d = 0;
  clocking cb @(posedge clk);
    input d;
  endclocking
endinterface
class holder_c2;
  virtual bus_if_c1 vif;
endclass
module top_c3;
  logic clk = 0;
  bus_if_c1 b0(clk);
  virtual bus_if_c1 vif = b0;
  virtual bus_if_c1 vifs[2];
  holder_c2 h;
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
`resetall

// ==== be_r5_sv_virtual_interface_continuous_assignment ====
// IEEE 1800-2023 25.9: the components of the interface instance a virtual
// interface designates "can only be used in procedural statements; they
// cannot be used in continuous assignments". Each assignment below uses one:
// a member read and written through a handle, one through an element of an
// array of handles, one through a handle a class object holds, and a
// function called through a handle (gate BE R5; fsim ran the read, object
// and call forms before). Vivado xsim 2025.2.1 rejects all but the call
// (VRFC 10-10008, 10-9626, 10-3141); it runs `assign x5 = vif.f();`,
// recorded as X-BE-R5-VICONT.
interface bus_if_c4;
  logic [3:0] d;
  function logic [3:0] f();
    return d;
  endfunction
endinterface
class holder_c5;
  virtual bus_if_c4 vif;
endclass
module top_c6;
  bus_if_c4 b0();
  virtual bus_if_c4 vif;
  virtual bus_if_c4 vifs[2];
  holder_c5 h;
  logic [3:0] x1, x3, x4, x5;
  logic [3:0] y = 3;
  assign x1 = vif.d;
  assign vif.d = y;
  assign x3 = vifs[0].d;
  assign x4 = h.vif.d;
  assign x5 = vif.f();
endmodule
`resetall

// ==== be_sv_assertion_class_property ====
// IEEE 1800-2023 16.6: "Expressions shall not reference non-static class
// properties or methods" in concurrent assertions; h.p is one even though
// the handle h is a static variable. The action block may read it.
// (Vivado xsim 2025.2.1 rejects it: VRFC 10-8421.)
class C_c7;
  int p;
endclass
module top_c8;
  bit clk;
  C_c7 h = new;
  always #5 clk = !clk;
  a1: assert property (@(posedge clk) h.p == 0)
    else $display("p=%0d", h.p);
endmodule
`resetall

// ==== be_sv_assertion_sampled_class_property ====
// IEEE 1800-2023 16.6: the argument of a sampled value function in a
// concurrent assertion is an assertion expression, so it shall not
// reference the non-static class property h.p either.
// (Vivado xsim 2025.2.1 rejects it: VRFC 10-8421.)
class C_c9;
  bit p;
endclass
module top_c10;
  bit clk;
  C_c9 h = new;
  always #5 clk = !clk;
  a1: assert property (@(posedge clk) !$rose(h.p));
endmodule
`resetall

// ==== be_sv_mailbox_get_not_equivalent ====
// IEEE 1800-2023 15.4.9, 6.22.2: get, try_get, peek and try_peek take a
// variable of a type equivalent to the mailbox type; a handle of a class
// derived from the mailbox's class is not (a base handle needs $cast to
// become one, 8.16). (Vivado xsim 2025.2.1 rejects it: VRFC 10-900.)
class Base; endclass
class Derived extends Base; endclass
module top_c11;
  mailbox #(Base) mb = new;
  Derived d;
  initial mb.get(d);
endmodule
`resetall

// ==== be_sv_mailbox_put_incompatible ====
// IEEE 1800-2023 15.4.9, 6.22.3, 6.19.3: put takes a value assignment
// compatible with the mailbox type; an int is not assignment compatible
// with an enumeration (it needs a cast). (Vivado xsim 2025.2.1 rejects it:
// VRFC 10-2649.)
typedef enum {R, G} c_t;
module top_c12;
  mailbox #(c_t) me = new;
  int i;
  initial me.put(i);
endmodule
`resetall

// ==== m45_sv_class_extends_type_parameter_no_method ====
// IEEE 1800-2023 8.25, 8.13: `C #(T)` extends its type parameter, so the
// method `get` its body and its handles call is the one the class each
// specialization binds T to declares. `C #(E)` binds E, which declares no
// `get`: elaboration reports the call. Vivado xsim 2025.2.1 rejects it at
// xelab too (VRFC 10-2991).
class B;
  function int get(); return 1; endfunction
endclass
class E;
  int v;
endclass
class C_c13 #(type T = B) extends T;
endclass
module top_c14;
  C_c13 #(E) c;
  int x;
  initial begin
    c = new;
    x = c.get();
  end
endmodule
`resetall

// ==== m45_sv_upward_function_result_no_member ====
// IEEE 1800-2023 23.8, 7.2: `fu` is declared in no scope of the child, so
// the upward hierarchical search finds the instantiating module's function,
// which only elaboration knows: its result (the structure fuw_u_t) has no
// member `nosuch`, which elaboration reports. Vivado xsim 2025.2.1 rejects
// it at xelab too (VRFC 10-2991).
typedef struct { int a; } fuw_u_t;
module fuw_child;
  int x;
  initial x = fu().nosuch;
endmodule
module top_c15;
  function fuw_u_t fu(); fu.a = 1; endfunction
  fuw_child c ();
endmodule
`resetall

// ==== sv_package_refers_to_compilation_unit_item ====
// IEEE 1800-2023 26.2: a package shall not refer to items defined in the
// compilation-unit scope (3.12.1). The package names u262_x, declared
// outside every design element; nothing visible in the package declares it.
int u262_x = 5;
package u262_p;
  localparam int y = u262_x;
endpackage
module top_c16;
  initial $display("%0d", u262_p::y);
endmodule
`resetall
