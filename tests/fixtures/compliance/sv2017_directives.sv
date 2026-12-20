// fsim: top=b57_celldefine_idempotent top=sv_class_global_void_function_in_class_batch58 top=sv_class_global_void_shadow_precedence_batch58 top=b57_directive_wrapped_arguments top=sv_escaped_macro_identity_batch56 top=sv_values_and_assertion_items std=2017
// SPDX-License-Identifier: Apache-2.0
// Topic file: 6 self-checking designs, each run as its own top (run_compliance.cmake).

// ==== sv_celldefine_idempotent_batch57 ====
`endcelldefine
`endcelldefine
`celldefine
`celldefine
module b57_celldefine_idempotent;
  initial $display("PASS");
endmodule
`endcelldefine
`endcelldefine
`resetall

// ==== sv_class_global_void_function_in_class_batch58 ====

package b58_void_shadow_pkg;
  integer imported_sum = 0;
  function void b58_global_add_c1(input integer amount);
    imported_sum += amount;
  endfunction
endpackage

// A local $unit declaration takes precedence over an imported same-name
// package function (IEEE 1800-2017 3.12.1, 26.3).
import b58_void_shadow_pkg::*;
integer b58_global_sum = 0;

function void b58_global_add_c1(input integer amount);
  b58_global_sum += amount;
endfunction

class b58_void_base;
  function void base_add(input integer amount);
    b58_global_sum += amount;
  endfunction
endclass

class b58_void_derived extends b58_void_base;
  function void derived_add(input integer amount);
    b58_global_sum += amount;
  endfunction

  task invoke_all;
    b58_global_add_c1(10);
    base_add(20);
    derived_add(30);
  endtask
endclass

module sv_class_global_void_function_in_class_batch58;
  b58_void_derived object_handle = new;

  initial begin
    object_handle.invoke_all();
    object_handle.base_add(40);
    object_handle.derived_add(50);
    if (b58_global_sum !== 150
        || b58_void_shadow_pkg::imported_sum !== 0) begin
      $fatal(1, "class call ignored the compilation-unit name shadow");
    end
    $display("PASS");
  end
endmodule
`resetall

// ==== sv_class_global_void_shadow_precedence_batch58 ====
package b58_void_shadow_precedence_pkg;
  integer imported_sum = 0;
  function void b58_global_add_c2(input integer amount);
    imported_sum += amount;
  endfunction
endpackage

// A compilation-unit declaration takes precedence over the wildcard import.
import b58_void_shadow_precedence_pkg::*;
integer local_sum = 0;
function void b58_global_add_c2(input integer amount);
  local_sum += amount;
endfunction

class b58_shadow_caller;
  task invoke;
    b58_global_add_c2(7);
  endtask
endclass

module b58_nearer_scope_control(
  output integer observed_sum,
  output logic done
);
  import b58_void_shadow_precedence_pkg::*;
  integer module_sum = 0;

  function void b58_global_add_c2(input integer amount);
    module_sum += amount;
  endfunction

  initial begin
    b58_global_add_c2(3);
    observed_sum = module_sum;
    done = 1'b1;
  end
endmodule

module sv_class_global_void_shadow_precedence_batch58;
  b58_shadow_caller caller = new;
  integer module_local_sum;
  logic scope_control_done;
  b58_nearer_scope_control scope_control(
    .observed_sum(module_local_sum),
    .done(scope_control_done)
  );

  initial begin
    caller.invoke();
    wait (scope_control_done);
    if (local_sum !== 7
        || module_local_sum !== 3
        || b58_void_shadow_precedence_pkg::imported_sum !== 0) begin
      $fatal(1, "a local function lost to an imported same-name function");
    end
    $display("PASS");
  end
endmodule
`resetall

// ==== sv_compiler_directive_wrapped_arguments_batch57 ====
`default_nettype
  /* comment before the operand */ wire
`begin_keywords
  // the quoted version is on a later line
  "1364-2005"
module logic_c3;
endmodule
`end_keywords
`unconnected_drive
  /* a comment may separate directive and argument */
  pull0 module b57_directive_wrapped_arguments;
  initial $display("PASS");
endmodule
`nounconnected_drive
`resetall

// ==== sv_escaped_macro_identity_batch56 ====
// IEEE 1800-2017 5.6.1, 22.5.1: escaped and simple macro identities agree.
`define ordinary 7
`define \escaped  11
`define \quoted (x) `"`\`"x`\`"`"
`define \punctuation+  13
`ifdef \ordinary
`define selected 1
`else
`define selected 0
`endif
`undef \ordinary
`ifndef ordinary
`define removed 1
`else
`define removed 0
`endif
`define ordinary 17
module sv_escaped_macro_identity_batch56;
  initial begin
    if (`\ordinary != 17 || `escaped != 11 || `\escaped != 11)
      $fatal(1, "escaped macro lookup differs");
    if (`\punctuation+ != 13 || `selected != 1 || `removed != 1)
      $fatal(1, "escaped macro conditional or undef differs");
    if (`quoted(text) != "\"text\"" || `\quoted (value) != "\"value\"")
      $fatal(1, "escaped function-like macro differs");
    $display("PASS");
  end
endmodule
`undef ordinary
`undef removed
`undef selected
`resetall

// ==== sv_values_and_assertion_items ====
// IEEE 1800-2017 11.4.5: a known differing bit decides == and != even when
// other bits are unknown; 21.2.1.4: %d of partly unknown values; 7.4.5: a
// variable index under a constant one in a multidimensional packed array;
// 13.3 and 6.24.1: a 2-state formal receives X and Z bits as 0; 10.3.3: a
// delayed continuous assignment drives X until its first value matures;
// 10.10.1: replication in assignment patterns; 12.4.2: unique and priority
// if; 16.3 and 16.4: immediate assume and cover, and a deferred assertion
// as a module item; 14.14: a global clocking block; 18.5.1: out-of-block
// constraints; 22.5.1: a conditional directive whose name pastes a macro
// argument.
`timescale 1ns / 1ps
`define READY_YES
`define pick(tag) `ifdef READY_``tag 1 `else 0 `endif

module sv_values_and_assertion_items;
  class item;
    rand bit [3:0] value;
    constraint fixed;
    extern constraint bounded;
  endclass

  constraint item::fixed { value > 2; }
  constraint item::bounded { value < 4; }

  function bit [11:0] widen(input bit [11:0] value);
    return value;
  endfunction

  logic clk = 0;
  global clocking @(posedge clk); endclocking

  logic [7:0] a = 8'b1101x001, b = 8'b1101x000, c = 8'b1101x001;
  logic [1:0][3:0][7:0] packed_word;
  logic [3:0] index;
  logic outer;
  wire [2:0] delayed;
  assign #1 delayed = 3'd5;
  int grid[1:2][1:6] = '{2{'{3{4, 5}}}};
  int covered;
  int failures;
  item draw;

  assert #0 (grid[2][6] == 5);

  initial begin
    if ((a == b) !== 1'b0 || (a != b) !== 1'b1 || (a == c) !== 1'bx)
      failures++;
    if ($sformatf("%0d|%0d|%0d", 4'bzzxx, 4'bzzzz, 4'b00zz) != "X|z|Z")
      failures++;

    packed_word = '0;
    index = 2;
    outer = 1;
    packed_word[1][index] = 8'hab;
    packed_word[outer][index - 1] = 8'hcd;
    packed_word[0][index] = 8'h12;
    if (packed_word !== 64'h00abcd0000120000) failures++;

    if (widen(12'b0000x0z00111) !== 12'b000000000111) failures++;

    #0.5;
    if (delayed !== 3'bx) failures++;
    #1;
    if (delayed !== 3'd5) failures++;

    if (grid[1][1] != 4 || grid[1][2] != 5 || grid[2][5] != 4) failures++;

    unique if (index == 2) covered += 1;
    else if (index == 3) failures++;
    priority if (index == 7) failures++;
    else covered += 10;

    assume (covered == 11);
    cover (covered == 11) covered += 100;
    if (covered != 111) failures++;

    draw = new;
    if (!draw.randomize() || draw.value != 3) failures++;

    if (`pick(YES) != 1 || `pick(NO) != 0) failures++;

    if (failures == 0) $display("PASS");
    else $display("FAIL %0d", failures);
  end
endmodule
`undef READY_YES
`undef pick
`resetall
