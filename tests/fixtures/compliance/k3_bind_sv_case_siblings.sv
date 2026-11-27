// fsim: top=K3BindSvCaseSiblings bind=K3BindSvCaseSiblings.U1=sv:work.K3BindSvLeafThree bind=K3BindSvCaseSiblings.u1=sv:work.K3BindSvLeafTwo
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 5.6: SystemVerilog identifiers are case sensitive, so the
// instances U1 and u1 are distinct. The configuration keys a project binding
// by its path exactly as written, so `fsim::bind add K3BindSvCaseSiblings.U1
// -target sv:work.K3BindSvLeafThree` and `fsim::bind add
// K3BindSvCaseSiblings.u1 -target sv:work.K3BindSvLeafTwo` are two bindings
// of one configuration. Elaboration compares each SystemVerilog part of a
// path exactly: the first binding names U1 alone and the second u1 alone, so
// U1 is retargeted to K3BindSvLeafThree and u1 to K3BindSvLeafTwo, and
// neither is a duplicate (FSIM-ELAB-BIND-010) or names no instance
// (FSIM-ELAB-BIND-011).
module K3BindSvLeafOne(output int o);
  assign o = 1;
endmodule

module K3BindSvLeafTwo(output int o);
  assign o = 2;
endmodule

module K3BindSvLeafThree(output int o);
  assign o = 3;
endmodule

module K3BindSvCaseSiblings;
  int upper, lower;
  K3BindSvLeafOne U1(.o(upper));
  K3BindSvLeafOne u1(.o(lower));
  initial begin
    #1;
    if (upper == 3 && lower == 2) $display("PASS");
    else $error("U1=%0d u1=%0d", upper, lower);
  end
endmodule
