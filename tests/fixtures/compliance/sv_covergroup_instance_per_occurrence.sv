// fsim: top=sv_covergroup_instance_per_occurrence
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 19.4, 19.8, 19.11.3: a covergroup variable a module declares
// is one covergroup instance in each occurrence of the module, so
// get_inst_coverage() is that occurrence's, sampled directly or through a
// function of the module. With type_option.merge_instances false (the
// default) the type's coverage is the average of the instances' coverage.
//   a (through the function) covers lo only: 50; b (directly) lo only: 50;
//   g[0].c (in a generate block, through the function) lo and hi: 100.
//   Type coverage (50 + 50 + 100) / 3 = 66.67. Each instance has its own
//   name (19.7 option.name: a unique name per instance when unspecified).
// Vivado xsim 2025.2.1 gives the type coverage 66.67 but 100 from every
// instance's get_inst_coverage() (50 each once g[0].c covers only hi), and
// names every instance "cg": the instance values here are 19.8's.
module sv_covergroup_instance_per_occurrence_leaf (
    input logic [7:0] v, input logic via_function, input logic both);
  logic [7:0] x;
  covergroup cg;
    coverpoint x { bins lo = {[0:127]}; bins hi = {[128:255]}; }
  endgroup
  cg cg_i = new;
  real inst, type_coverage;
  string name;
  function automatic void sample_value(input logic [7:0] value);
    x = value;
    cg_i.sample();
  endfunction
  initial begin
    #1;
    if (via_function) sample_value(v);
    else begin
      x = v;
      cg_i.sample();
    end
    if (both) sample_value(v ^ 8'h80);
    #1;
    inst = cg_i.get_inst_coverage();
    type_coverage = cg::get_coverage();
    name = cg_i.option.name;
  end
endmodule

module sv_covergroup_instance_per_occurrence;
  sv_covergroup_instance_per_occurrence_leaf a (
      .v(8'h12), .via_function(1'b1), .both(1'b0));
  sv_covergroup_instance_per_occurrence_leaf b (
      .v(8'h34), .via_function(1'b0), .both(1'b0));
  for (genvar i = 0; i < 1; i++) begin : g
    sv_covergroup_instance_per_occurrence_leaf c (
        .v(8'h90), .via_function(1'b1), .both(1'b1));
  end
  initial begin
    #3;
    if (a.inst == 50.0 && b.inst == 50.0 && g[0].c.inst == 100.0
        && a.type_coverage > 66.66 && a.type_coverage < 66.67
        && b.type_coverage == a.type_coverage
        && g[0].c.type_coverage == a.type_coverage
        && a.name != b.name && a.name != g[0].c.name
        && b.name != g[0].c.name)
      $display("PASS");
    else
      $display("FAIL a=%f b=%f c=%f type=%f/%f/%f names=%s,%s,%s",
        a.inst, b.inst, g[0].c.inst, a.type_coverage, b.type_coverage,
        g[0].c.type_coverage, a.name, b.name, g[0].c.name);
  end
endmodule
