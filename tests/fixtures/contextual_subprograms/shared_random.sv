// SPDX-License-Identifier: Apache-2.0
//
// A shared function program drawing $urandom from two processes: each
// call advances the invoking thread's random stream (IEEE 1800-2023 18.13,
// 18.14), whichever process ran the program first. Values: fsim with
// shared programs off (stream values are simulator-specific).
module top;
  function automatic int draw(int k);
    return int'($urandom % 1000) + k;
  endfunction
  initial begin : a
    static int s = 0;
    for (int i = 0; i < 4; i++) s = s * 7 + draw(i);
    $display("ctx a=%0d", s);
  end
  initial begin : b
    static int s = 0;
    #1;
    for (int i = 0; i < 4; i++) s = s * 7 + draw(i);
    $display("ctx b=%0d", s);
  end
endmodule
