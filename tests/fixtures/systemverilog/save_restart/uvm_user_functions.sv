// SPDX-License-Identifier: Apache-2.0
// Functions of classes deriving from the UVM library, called from code of the
// design (IEEE 1800-2023 8.20, 13.4; IEEE 1800.2-2020 5.3, 13.1): a run of the
// compiled design enters no class executor for them. An object class has a
// virtual function describe() that its derived class overrides, called through
// a base handle, and a plain function twice() the override calls; the
// component counter has functions that read and write its properties, call
// one another and return a string.
//
// Hand-derived output: total starts at 0. add(2, 3) makes it 5 and returns 5,
// add(10, 20) makes it 35 and returns 35. The object a holds v = 7 as a
// base_item: "base v=7" and twice() is 14. The object b holds v = 21 as a
// derived_item: describe() through a base handle runs the override, "derived
// v=21 twice=42". summary() joins the instance name and the total: "t t=35".
// The component also has a function that takes nothing and returns a library
// handle, written by the user (not a registry utility): get_cfg() returns the
// object stored by set_cfg, here the derived_item d, whose v is 21: "cfg v=21".
// A macro of the testbench's own, FSIM_ACCESSOR, declares answer() in the
// component: the macro is defined in user source, so its method is ordinary
// code and runs compiled too; answer() is total + 100, here 135. A static
// function of the object class, scale(4), is 4 * 3 = 12, and get_type_name(),
// which the library's type macro declares (it returns the class's type_name),
// names the object's class through a virtual call: "base_item" for a,
// "derived_item" for b; both run compiled too. The registry's get answers
// the class's one registry object, the wrapper get_type() returns (IEEE
// 1800.2-2020 8.2.4.2.1, B.2.1), however the call names the registry:
// type_id::get() in a static function of the class, derived_item's
// type_id::get(), and the registry specialization itself, which is not
// base_item's: "registry=111".
// library_checks() prints only what is wrong: the library's own methods that
// read state the simulation's UVM services hold (report counts and settings,
// the quit limit; IEEE 1800.2-2020 6.3, 6.5.1) or the command line
// (+FSIM_CHECK=7, G.1), copies of its containers
// (5.3.8), a sprint() of an item with field macros that no report shows (a
// library body without generated code is an error only when it runs), and
// virtual methods called through handles of library classes, where every
// override of the library is a candidate (IEEE 1800-2023 8.20).
`timescale 1ns/1ns
import uvm_pkg::*;
`include "uvm_macros.svh"

class base_item extends uvm_object;
  int v;
  `uvm_object_utils(base_item)
  function new(string name = "base_item");
    super.new(name);
  endfunction
  virtual function string describe();
    return $sformatf("base v=%0d", v);
  endfunction
  function int twice();
    return v * 2;
  endfunction
  static function int scale(int k);
    int s;
    s = k * 3;
    return s;
  endfunction
  static function bit registered();
    return type_id::get() == get_type();
  endfunction
endclass

class derived_item extends base_item;
  `uvm_object_utils(derived_item)
  function new(string name = "derived_item");
    super.new(name);
  endfunction
  virtual function string describe();
    return $sformatf("derived v=%0d twice=%0d", v, twice());
  endfunction
endclass

// Its field-macro method and the printer it would use are never run, and its
// do_copy asks for the copy in progress again (IEEE 1800.2-2020 5.3.8.1).
class field_item extends uvm_sequence_item;
  int a, extra;
  `uvm_object_utils_begin(field_item)
    `uvm_field_int(a, UVM_ALL_ON)
  `uvm_object_utils_end
  function new(string name = "field_item");
    super.new(name);
  endfunction
  virtual function void do_copy(uvm_object rhs);
    field_item other;
    super.copy(rhs);
    if ($cast(other, rhs)) extra = other.extra + 1;
  endfunction
endclass

`define FSIM_ACCESSOR(NAME, VALUE) \
  function int NAME(); \
    return VALUE; \
  endfunction

class counter extends uvm_component;
  `uvm_component_utils(counter)
  int total;
  function new(string name, uvm_component parent);
    super.new(name, parent);
  endfunction
  `FSIM_ACCESSOR(answer, total + 100)
  function int add(int a, int b);
    total += a + b;
    return total;
  endfunction
  uvm_object m_cfg;
  function void set_cfg(uvm_object o);
    m_cfg = o;
  endfunction
  function uvm_object get_cfg();
    return m_cfg;
  endfunction
  function string label();
    return get_name();
  endfunction
  function string summary();
    return $sformatf("%s t=%0d", label(), total);
  endfunction
endclass

class mytest extends uvm_test;
  `uvm_component_utils(mytest)
  counter t;
  function new(string name, uvm_component parent);
    super.new(name, parent);
  endfunction
  function void build_phase(uvm_phase phase);
    super.build_phase(phase);
    t = counter::type_id::create("t", this);
  endfunction
  function void expect_int(string what, int got, int want);
    if (got != want) $display("FAIL %s: %0d, not %0d", what, got, want);
  endfunction
  function void expect_text(string what, string got, string want);
    if (got != want) $display("FAIL %s: '%s', not '%s'", what, got, want);
  endfunction
  function void library_checks();
    uvm_report_server server = uvm_report_server::get_server();
    uvm_pool #(string, int) pool = new("pool"), pool_copy = new("pool_copy");
    uvm_queue #(int) queue = new("queue"), queue_copy = new("queue_copy");
    base_item item = new("item");
    field_item fields = new("fields"), fields_copy = new("fields_copy");
    uvm_component component = this;
    uvm_object object = item;
    string value;
    expect_int("get_arg_value", uvm_cmdline_processor::get_inst()
      .get_arg_value("+FSIM_CHECK=", value), 1);
    expect_text("the argument's value", value, "7");
    set_report_max_quit_count(9);
    expect_int("set_report_max_quit_count", server.get_max_quit_count(), 9);
    set_report_severity_id_action(UVM_ERROR, "COUNTED", UVM_COUNT);
    `uvm_error("COUNTED", "one")
    `uvm_error("COUNTED", "two")
    expect_int("get_severity_count", server.get_severity_count(UVM_ERROR), 2);
    expect_int("get_id_count", server.get_id_count("COUNTED"), 2);
    expect_int("get_quit_count", server.get_quit_count(), 2);
    server.set_severity_count(UVM_ERROR, 5);
    expect_int("set_severity_count", server.get_severity_count(UVM_ERROR), 5);
    server.set_severity_count(UVM_ERROR, 0);
    server.set_quit_count(0);
    server.set_max_quit_count(0);
    set_report_severity_action(UVM_INFO, UVM_NO_ACTION);
    expect_int("set_report_severity_action", get_report_action(UVM_INFO, "x"),
      UVM_NO_ACTION);
    `uvm_info("HIDDEN", "FAIL an info without an action is shown", UVM_NONE)
    set_report_severity_action(UVM_INFO, UVM_DISPLAY);
    t.set_report_verbosity_level(UVM_LOW);
    set_report_verbosity_level_hier(UVM_DEBUG);
    expect_int("set_report_verbosity_level_hier",
      t.get_report_verbosity_level(), UVM_DEBUG);
    pool.add("a", 3);
    pool_copy.copy(pool);
    expect_int("uvm_pool::copy", pool_copy.num(), 1);
    if (pool_copy.exists("a")) expect_int("its value", pool_copy.get("a"), 3);
    queue.push_back(4);
    queue_copy.copy(queue);
    expect_int("uvm_queue::copy", queue_copy.size(), 1);
    fields.a = 5;
    fields.extra = 6;
    `uvm_info("FIELDS", fields.sprint(), UVM_DEBUG + 1)
    fields_copy.copy(fields);
    expect_int("copy of a field", fields_copy.a, 5);
    expect_int("a do_copy that calls super.copy", fields_copy.extra, 7);
    if ($cast(fields_copy, fields.clone()))
      expect_int("the same do_copy in clone", fields_copy.extra, 7);
    expect_text("get_type_name of a uvm_object", object.get_type_name(),
      "base_item");
    expect_text("get_type_name of a uvm_component", component.get_type_name(),
      "mytest");
    expect_text("get_type_name of a uvm_pool", pool.get_type_name(),
      "uvm_pool");
    expect_text("convert2string of a uvm_object", object.convert2string(), "");
    object = object.create("made");
    expect_text("create through a uvm_object", object.get_name(), "made");
  endfunction
  function void report_phase(uvm_phase phase);
    base_item a = new("a");
    base_item b;
    derived_item d = new("d");
    int r1, r2;
    r1 = t.add(2, 3);
    r2 = t.add(10, 20);
    $display("add=%0d,%0d", r1, r2);
    a.v = 7;
    d.v = 21;
    b = d;
    $display("a: %s twice=%0d", a.describe(), a.twice());
    $display("b: %s", b.describe());
    $display("%s", t.summary());
    $display("answer=%0d", t.answer());
    $display("scale=%0d type=%s/%s", base_item::scale(4), a.get_type_name(),
      b.get_type_name());
    $display("registry=%0d%0d%0d", base_item::registered(),
      derived_item::type_id::get() == derived_item::get_type(),
      uvm_object_registry#(derived_item, "derived_item")::get()
        != base_item::get_type());
    t.set_cfg(d);
    if ($cast(b, t.get_cfg()))
      $display("cfg v=%0d", b.v);
    library_checks();
  endfunction
endclass

module top;
  initial run_test("mytest");
endmodule
