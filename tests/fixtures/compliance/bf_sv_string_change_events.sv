// fsim: top=bf_sv_string_change_events std=2023
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 9.4.2: any change of a string variable is an event, however
// it is written: blocking, nonblocking, by a method, by $sscanf or $sformat,
// through an output port, or through an output or ref argument. A write of the
// same value is none. 9.2.2.2.1, 10.3.2: always_comb and a continuous
// assignment run again when a string they read changes, also one that a
// function they call reads.
module bf_sv_string_change_events_writer(output string o);
  initial begin
    #20 o = "port";
    #1 o = "port";
    #1 o = "again";
  end
endmodule

module bf_sv_string_change_events;
  string s, o, unused;
  int events = 0, port_events = 0, combs = 0;
  int n, length, code;
  wire [31:0] w = s.len();
  bf_sv_string_change_events_writer u(.o(o));

  function automatic int text_length();
    return s.len();
  endfunction
  task automatic put(output string t, input string v);
    t = v;
  endtask
  task automatic by_ref(ref string t, input string v);
    t = v;
  endtask

  always @(s) events++;
  always @(o) port_events++;
  always_comb begin n = s.len(); combs++; end
  always_comb length = text_length();

  task automatic check(int expected, string what);
    #1;
    if (events != expected) $fatal(1, "%s: %0d events, not %0d", what, events, expected);
    if (n != s.len() || length != s.len() || w != s.len())
      $fatal(1, "%s: lengths %0d %0d %0d of [%s]", what, n, length, w, s);
  endtask

  initial begin
    #1;
    s = "a"; check(1, "blocking");
    s = "a"; check(1, "same value");
    s <= "bcd"; check(2, "nonblocking");
    s <= "bcd"; check(2, "nonblocking same value");
    code = $sscanf("word 7", "%s", s); check(3, "$sscanf");
    $sformat(s, "%0d", 12345); check(4, "$sformat");
    s.putc(0, "x"); check(5, "putc");
    s.itoa(77); check(6, "itoa");
    put(s, "output"); check(7, "output argument");
    by_ref(s, "reference"); check(8, "ref argument");
    unused = "other"; check(8, "another string");
    #20;
    if (port_events != 2) $fatal(1, "port: %0d events", port_events);
    $display("PASS");
    $finish;
  end
endmodule
