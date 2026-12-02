// fsim: top=be_sv_wait_triggered_later
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 15.5.3: `wait (e.triggered)` blocks until the event is
// triggered; a trigger in a later time step changes the triggered state and
// resumes the waiting process (from an initial block, from a forked process,
// and through a class event property); `h.e.triggered` of a class event
// property also reads the state in an expression. (Vivado xsim 2025.2.1
// prints PASS.)
class be_wtl_box;
  event e;
endclass
module be_sv_wait_triggered_later;
  event a;
  int hits;
  be_wtl_box h = new;
  initial begin wait (a.triggered); hits += 1; end
  initial begin
    fork
      begin wait (a.triggered); hits += 10; end
    join_none
  end
  initial begin wait (h.e.triggered); hits += 100; end
  initial begin
    #1 ->a;
    #1 ->h.e;
    if (h.e.triggered) hits += 1000;
  end
  initial begin
    #5;
    if (hits == 1111)
      $display("PASS");
    else
      $display("FAIL hits=%0d", hits);
  end
endmodule
